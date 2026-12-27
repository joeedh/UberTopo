#include "ubertopo/proc/run/state.h"

#include <algorithm>

#include "ubertopo/proc/run/ids.h"
#include "ubertopo/proc/text/line_reader.h"

namespace ubertopo::proc {

using detail::LineReader;

int compare_paths(const NodePath &a, const NodePath &b)
{
  for (size_t i = 0; i < a.size() && i < b.size(); i++) {
    if (a[i] != b[i]) {
      return a[i] < b[i] ? -1 : 1;
    }
  }
  return a.size() < b.size() ? -1 : a.size() > b.size() ? 1 : 0;
}

string path_text(const NodePath &path)
{
  string out;
  for (size_t i = 0; i < path.size(); i++) {
    if (i > 0) {
      out += '/';
    }
    append_int(out, path[i]);
  }
  return out;
}

const Datum *State::find(const NodePath &path) const
{
  int lo = 0, hi = int(entries.size());
  while (lo < hi) {
    const int mid = lo + (hi - lo) / 2;
    if (compare_paths(entries[mid].path, path) < 0) {
      lo = mid + 1;
    }
    else {
      hi = mid;
    }
  }
  return lo < int(entries.size()) && compare_paths(entries[lo].path, path) == 0 ? &entries[lo].value : nullptr;
}

Hash128 hash_state(const State &state)
{
  Hasher128 h(ident::tag::ProcState);
  h.u64(state.entries.size());
  for (const StateEntry &e : state.entries) {
    h.u64(e.path.size());
    for (int64_t id : e.path) {
      h.i64(id);
    }
    h.h128(e.value.hash());
  }
  return h.finish();
}

string write_state(const OpTable &table, const State &state)
{
  string out = "ubertopo-state 1\n";
  for (const StateEntry &e : state.entries) {
    const TypeDef &type = *table.type(e.value.type());
    append(out, "state ");
    append(out, view(path_text(e.path)));
    out += ' ';
    append(out, view(type.name));
    out += ' ';
    if (!e.value.object()) {
      append_literal(out, table, e.value.value());
      out += '\n';
      continue;
    }
    string bytes;
    type.fns.write(*e.value.object(), bytes);
    append_quoted(out, view(bytes));
    out += '\n';
    for (const IdBook::Level &l : e.value.book().others) {
      append(out, "  level ");
      append_hash(out, l.id);
      out += ' ';
      append_int(out, l.level);
      out += '\n';
    }
    for (const IdBook::Pair &p : e.value.book().pairs) {
      append(out, "  pair ");
      append_hash(out, p.id);
      out += ' ';
      append_int(out, p.node);
      out += ' ';
      append_hash(out, p.inner);
      out += '\n';
    }
  }
  append(out, "end\n");
  return out;
}

static bool read_path(std::string_view token, const Limits &limits, NodePath &out)
{
  while (true) {
    const size_t slash = token.find('/');
    int64_t id = 0;
    if (!parse_int(token.substr(0, slash), id) || id < 1 || id > kMaxId ||
        out.size() > size_t(limits.max_depth)) {
      return false;
    }
    out.append(id);
    if (slash == std::string_view::npos) {
      return true;
    }
    token.remove_prefix(slash + 1);
  }
}

/* The lines after an object's first one, and the check of the whole. The current line afterwards is
 * the one after them. */
static bool read_object(LineReader &r, const OpTable &table, const Limits &limits, TypeId type, int depth, Datum &out)
{
  const TypeFns &fns = table.type(type)->fns;
  if (fns.empty()) {
    return r.fail(ErrorCode::NoFunction, string("the type ") + table.type(type)->name + " has no functions");
  }
  string bytes, why;
  if (r.tokens.size() != 4 || !parse_quoted(r.tokens[3], bytes)) {
    return r.malformed("the value's bytes in quotes");
  }
  ObjectPtr object = fns.read(ReadContext{table, limits.max_depth}, view(bytes), why);
  if (!object) {
    return r.fail(ErrorCode::WrongType, string("the bytes aren't a value of the type: ") + why);
  }
  IdBook book;
  book.depth = depth;
  const int line = r.line;
  while (r.next()) {
    if (r.is(2, "level", 3)) {
      IdBook::Level l;
      int64_t level = 0;
      if (!parse_hash(r.tokens[1], l.id) || !parse_int(r.tokens[2], level) || level < -1 || level >= depth) {
        return r.malformed("an id and its level, which is less than the path's depth");
      }
      if (book.others.size() > 0 && !(book.others.last().id < l.id)) {
        return r.malformed("the ids in order, each once");
      }
      l.level = int(level);
      book.others.append(l);
    }
    else if (r.is(2, "pair", 4)) {
      IdBook::Pair p;
      if (!parse_hash(r.tokens[1], p.id) || !parse_int(r.tokens[2], p.node) || p.node < 1 || p.node > kMaxId ||
          !parse_hash(r.tokens[3], p.inner)) {
        return r.malformed("a completed id, a group node and the inner id");
      }
      if (book.pairs.size() > 0 && !(book.pairs.last().id < p.id)) {
        return r.malformed("the ids in order, each once");
      }
      book.pairs.append(p);
    }
    else {
      bool has_ids = false;
      if (!check_book(table, type, *object, book, has_ids, why)) {
        r.line = line;
        return r.fail(ErrorCode::Ids, std::move(why));
      }
      out = Datum(table, type, std::move(object), std::move(book), has_ids);
      return true;
    }
  }
  return false;
}

bool read_state(std::string_view text, const OpTable &table, const Limits &limits, State &state, Error &error)
{
  state = State();
  error = Error();
  LineReader r(text, error);
  if (!r.check_size(limits) || !r.next()) {
    return false;
  }
  if (!r.is(0, "ubertopo-state", 2) || r.tokens[1] != "1") {
    return r.malformed("`ubertopo-state 1`");
  }
  if (!r.next()) {
    return false;
  }
  while (!(r.indent == 0 && r.tokens[0] == "end")) {
    StateEntry e;
    if (r.indent != 0 || r.tokens[0] != "state" || r.tokens.size() < 4) {
      return r.malformed("`state`, a path, a type and a value");
    }
    if (!read_path(r.tokens[1], limits, e.path)) {
      return r.malformed("a path of node ids that isn't too deep");
    }
    if (state.entries.size() > 0 && compare_paths(state.entries.last().path, e.path) >= 0) {
      return r.malformed("the paths in order, each once");
    }
    const TypeId type = table.find_type(r.tokens[2]);
    if (type == kNoType) {
      string message = "there is no type ";
      append_excerpt(message, r.tokens[2]);
      return r.fail(ErrorCode::UnknownType, std::move(message));
    }
    const TypeKind kind = table.type(type)->kind;
    if (kind == TypeKind::Opaque || kind == TypeKind::Ref) {
      if (!read_object(r, table, limits, type, int(e.path.size()) - 1, e.value)) {
        return false;
      }
    }
    else if (!table.has_literal(type)) {
      return r.fail(ErrorCode::WrongType, string("a state can't hold a value of type ") + table.type(type)->name);
    }
    else {
      Value v;
      if (!read_literal(r, table, type, 3, v)) {
        return false;
      }
      e.value = Datum(table, v);
      if (!r.next()) {
        return false;
      }
    }
    state.entries.append(std::move(e));
  }
  return r.finish() && detail::check_canonical(r, text, view(write_state(table, state)));
}

} // namespace ubertopo::proc
