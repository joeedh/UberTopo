#pragma once

/* The lines that data/proc/all_ops.txt ever had, for the tests that stop a developer who changes an op without a
 * migration (docs/design/procedural-migrations.md): reading them, what `test_shape_all_ops --write` refuses, and a table
 * made of such lines, for tests that need an old or a wrong one.
 *
 * old_ops.txt has a block for each time that all_ops.txt was written, with an empty line before it: the lines that were
 * replaced or removed then, and `new op NAME` or `new type NAME` for what came. So it says which ops and which layouts
 * of lists were there at the same time. */

#include "op_lines.h"

#include "../ut_test.h"

#include <algorithm>
#include <cstdlib>
#include <map>

namespace ubertopo::test {

/** The parts of a text between separators. One at the end adds no empty part. (A stream would bring symbols that
 * check_dcc_shared_symbols refuses.) */
inline std::vector<std::string> parts_of(const std::string &text, char separator)
{
  std::vector<std::string> out;
  for (size_t at = 0; at < text.size();) {
    const size_t end = std::min(text.find(separator, at), text.size());
    out.push_back(text.substr(at, end - at));
    at = end + 1;
  }
  return out;
}

/** `name:type=value`. */
struct SocketLine {
  std::string name, type, value;
  bool has_value = false;
  /** Of an input or a parameter. */
  bool optional = false, structural = false;
  /** Of a list's field. */
  bool key = false;
  bool operator==(const SocketLine &) const = default;
};

struct OpLine {
  std::string text, name, tier, role;
  uint32_t version = 0;
  std::vector<SocketLine> inputs, params, outputs;
};

struct TypeLine {
  std::string text, name, kind;
  std::vector<std::string> items;
  std::vector<SocketLine> fields;
};

/** At spaces, except in quotes. */
inline std::vector<std::string> words(const std::string &line)
{
  std::vector<std::string> out(1);
  bool quoted = false;
  for (size_t i = 0; i < line.size(); i++) {
    const char c = line[i];
    if (c == ' ' && !quoted) {
      out.emplace_back();
      continue;
    }
    quoted = c == '"' ? !quoted : quoted;
    out.back() += c;
    if (c == '\\' && quoted && i + 1 < line.size()) {
      out.back() += line[++i];
    }
  }
  std::erase(out, "");
  return out;
}

inline SocketLine read_socket(const std::string &word)
{
  SocketLine s;
  const size_t colon = word.find(':'), equal = word.find('=', colon);
  UT_CHECK(colon != std::string::npos);
  s.name = word.substr(0, colon);
  s.type = word.substr(colon + 1, equal == std::string::npos ? equal : equal - colon - 1);
  s.has_value = equal != std::string::npos;
  s.value = s.has_value ? word.substr(equal + 1) : "";
  return s;
}

inline OpLine read_op_line(const std::string &text)
{
  const std::vector<std::string> w = words(text);
  OpLine out;
  out.text = text;
  UT_CHECK(w.size() >= 4 && w[0] == "op");
  out.name = w[1];
  out.version = uint32_t(atoi(w[2].c_str()));
  out.tier = w[3];
  size_t i = 4;
  if (i < w.size() && (w[i] == "switch" || w[i] == "feedback")) {
    out.role = w[i++];
  }
  for (; i + 1 < w.size(); i += 2) {
    SocketLine s = read_socket(w[i + 1]);
    s.optional = w[i] == "optional";
    s.structural = w[i] == "structural";
    auto &list = w[i] == "out" ? out.outputs : w[i] == "param" || s.structural ? out.params : out.inputs;
    UT_CHECK(w[i] == "out" || w[i] == "param" || w[i] == "in" || s.optional || s.structural);
    list.push_back(s);
    i += i + 2 < w.size() && w[i + 2] == "entries"; /* a list's default is `=0 entries` */
  }
  return out;
}

inline TypeLine read_type_line(const std::string &text)
{
  const std::vector<std::string> w = words(text);
  TypeLine out;
  out.text = text;
  UT_CHECK(w.size() >= 3 && w[0] == "type");
  out.name = w[1];
  out.kind = w[2];
  for (size_t i = 3; i < w.size(); i++) {
    if (out.kind == "enum") {
      out.items.push_back(w[i]);
    }
    else if (w[i] == "(key)") {
      out.fields.back().key = true;
    }
    else {
      out.fields.push_back(read_socket(w[i]));
    }
  }
  return out;
}

/* ---- a table made of lines ---- */

inline Value read_value(const OpTable &t, TypeId type, const SocketLine &s)
{
  Value v;
  const TypeDef &def = *t.type(type);
  if (!s.has_value || def.kind == TypeKind::List) {
    return v;
  }
  v.type = type;
  if (def.kind == TypeKind::Bool) {
    v.b = s.value == "true";
  }
  else if (def.kind == TypeKind::Int) {
    v.i = atoll(s.value.c_str());
  }
  else if (def.kind == TypeKind::String) {
    v.s = s.value.substr(1, s.value.size() - 2).c_str();
  }
  else if (def.kind == TypeKind::Enum) {
    v.i = -1;
    for (size_t i = 0; i < def.items.size(); i++) {
      v.i = view(def.items[i]) == s.value ? int64_t(i) : v.i;
    }
  }
  else {
    const std::vector<std::string> parts = parts_of(s.value, ',');
    for (size_t c = 0; c < 4 && c < parts.size(); c++) {
      v.f[c] = atof(parts[c].c_str());
    }
  }
  return v;
}

/** Adds what @p lines describe: enums, lists, opaque types and plain ops. A line `former TYPE OLD NOW` gives an item or
 * a field a former name. The ops have no functions. False if the table refuses something, and @p why. */
inline bool add_lines(OpTable &t, const std::string &lines, string &why)
{
  std::map<std::string, Vector<FormerName>> former;
  std::map<std::string, uint32_t> versions;
  std::vector<std::string> all;
  for (const std::string &line : parts_of(lines, '\n')) {
    const std::vector<std::string> w = words(line);
    if (!w.empty() && w[0] == "former") {
      former[w[1]].append(FormerName{w[2].c_str(), w[3].c_str()});
    }
    else if (!w.empty()) {
      all.push_back(line);
      if (w[0] == "op") {
        versions[w[1]] = uint32_t(atoi(w[2].c_str()));
      }
    }
  }
  const auto type_of = [&](const std::string &name) { return t.find_type(name); };
  for (const std::string &line : all) {
    if (line.starts_with("type ")) {
      const TypeLine l = read_type_line(line);
      if (t.find_type(l.name) >= 0) {
        continue; /* one that every table has */
      }
      if (l.kind == "list") {
        ListDef def{l.name.c_str(), {}, ""};
        for (const SocketLine &f : l.fields) {
          const TypeId type = type_of(f.type);
          def.fields.append(FieldDef{f.name.c_str(), type, read_value(t, type, f)});
          if (f.key) {
            def.key = f.name.c_str();
          }
        }
        def.version = versions.contains(l.name + ".add") ? versions[l.name + ".add"] : 1;
        def.former = former[l.name];
        if (t.add_list(def, why) < 0) {
          return false;
        }
        continue;
      }
      TypeDef def;
      def.name = l.name.c_str();
      UT_CHECK(l.kind == "enum" || l.kind == "opaque");
      def.kind = l.kind == "enum" ? TypeKind::Enum : TypeKind::Opaque;
      for (const std::string &item : l.items) {
        def.items.append(item.c_str());
      }
      def.former = former[l.name];
      if (t.add_type(def, why) < 0) {
        return false;
      }
      continue;
    }
    const OpLine l = read_op_line(line);
    if (t.find_op(l.name) >= 0) {
      continue; /* the op of a list type */
    }
    OpDef op;
    op.name = l.name.c_str();
    op.version = l.version;
    op.tier = l.tier == "exact" ? OpTier::Exact : OpTier::FastOnly;
    for (const SocketLine &s : l.inputs) {
      const TypeId type = type_of(s.type);
      op.inputs.append(InputDef{s.name.c_str(), type, s.optional, type >= 0 ? read_value(t, type, s) : Value()});
    }
    for (const SocketLine &s : l.params) {
      const TypeId type = type_of(s.type);
      op.params.append(ParamDef{s.name.c_str(), type, s.structural, type >= 0 ? read_value(t, type, s) : Value()});
    }
    for (const SocketLine &s : l.outputs) {
      op.outputs.append(OutputDef{s.name.c_str(), type_of(s.type)});
    }
    if (t.add_op(op, why) < 0) {
      return false;
    }
  }
  return true;
}

inline OpTable table_of(const std::string &lines)
{
  OpTable t;
  string why;
  const bool good = add_lines(t, lines, why);
  if (!good) {
    fprintf(stderr, "a table for a test: %s\n", why.c_str());
  }
  UT_CHECK(good);
  return t;
}

/* ---- all lines that there ever were ---- */

/** A line, and between which writes it was the one in all_ops.txt: from the write `from`, until the write `to`. */
template <typename Line> struct Lived {
  Line line;
  int from = 0, to = 0;
  bool overlaps(int other_from, int other_to) const
  {
    return from < other_to && other_from < to;
  }
};

struct OpHistory {
  /** By name, the oldest line first. The last one is of today if `to` is `today`. */
  std::map<std::string, std::vector<Lived<OpLine>>> ops;
  std::map<std::string, std::vector<Lived<TypeLine>>> types;
  int today = 0;

  /** @p all is the text of all_ops.txt, and @p old that of old_ops.txt. */
  OpHistory(const std::string &all, const std::string &old)
  {
    std::map<std::string, int> since; /* when `op NAME` or `type NAME` got its present line */
    int block = 0;
    bool gap = true;
    const auto take = [&](const std::string &line, int to) {
      const std::vector<std::string> w = words(line);
      const std::string what = w[0] + " " + w[1];
      if (w[0] == "new") {
        since[w[1] + " " + w[2]] = to;
        return;
      }
      if (w[0] == "op") {
        ops[w[1]].push_back({read_op_line(line), since[what], to});
      }
      else {
        types[w[1]].push_back({read_type_line(line), since[what], to});
      }
      since[what] = to;
    };
    for (const std::string &line : parts_of(old, '\n')) {
      if (line.empty() || line[0] == '#') {
        gap = true;
        continue;
      }
      block += gap;
      gap = false;
      take(line, block);
    }
    today = block + 1;
    for (const std::string &line : parts_of(all, '\n')) {
      take(line, today);
    }
  }
  const OpLine *op(const std::string &name) const
  {
    const auto it = ops.find(name);
    return it != ops.end() && it->second.back().to == today ? &it->second.back().line : nullptr;
  }
  const TypeLine *type(const std::string &name) const
  {
    const auto it = types.find(name);
    return it != types.end() && it->second.back().to == today ? &it->second.back().line : nullptr;
  }
};

/** The name of today for an item of an enum or a field of a list. Empty if there is none. */
inline std::string name_today(const TypeDef &type, const std::string &name)
{
  for (const string &item : type.items) {
    if (view(item) == name) {
      return name;
    }
  }
  for (size_t i = 0; type.list && i < type.list->fields.size(); i++) {
    if (view(type.list->fields[i].name) == name) {
      return name;
    }
  }
  for (const FormerName &f : type.former) {
    if (view(f.old) == name) {
      return f.now.c_str();
    }
  }
  return "";
}

/** What is wrong with the lines, whoever wrote them: a version without a line, or an enum's item that leads nowhere. */
inline std::vector<std::string> check_history(const OpHistory &h, const OpTable &table)
{
  std::vector<std::string> wrong;
  for (const auto &[name, lines] : h.ops) {
    for (size_t i = 0; i < lines.size(); i++) {
      if (lines[i].line.version != i + 1) {
        wrong.push_back("the op " + name + " has no line for version " + std::to_string(i + 1) + ", or two");
        break;
      }
    }
  }
  for (const auto &[name, lines] : h.types) {
    const TypeDef *now = table.type(table.find_type(name));
    if (!now || now->kind != TypeKind::Enum) {
      continue;
    }
    for (const Lived<TypeLine> &l : lines) {
      for (const std::string &item : l.line.items) {
        const std::string to = name_today(*now, item);
        if (to.empty()) {
          wrong.push_back("the item " + item + " of the enum " + name +
                          " is gone; give it a former name that leads to the item that replaces it");
        }
        else if (item == l.line.items[0] && view(now->items[0]) != to) {
          wrong.push_back("the first item of the enum " + name + " was " + item +
                          "; a value that was never set means it, so it stays the first");
        }
      }
    }
  }
  return wrong;
}

/* Whether two lines of an op say the same. The default of an enum may have another name now. */
inline bool same_line(const OpLine &old, const OpLine &now, const OpTable &table)
{
  const auto today = [&](std::vector<SocketLine> list) {
    for (SocketLine &s : list) {
      const TypeDef *type = table.type(table.find_type(s.type));
      if (type && type->kind == TypeKind::Enum && s.has_value) {
        s.value = name_today(*type, s.value);
      }
    }
    return list;
  };
  return old.tier == now.tier && old.role == now.role && today(old.inputs) == now.inputs &&
         today(old.params) == now.params && old.outputs == now.outputs;
}

struct NewLines {
  std::string all, old;
  /** Why they can't be written. */
  std::vector<std::string> wrong;
};

/** What the files get if the table is now @p table. */
inline NewLines write_history(const std::string &all, const std::string &old, const OpTable &table)
{
  NewLines out;
  out.all = describe(table);
  const OpHistory before(all, old), now(out.all, "");
  std::string block;
  for (const auto &[name, lines] : before.types) {
    const TypeLine *was = before.type(name), *is = now.type(name);
    if (was && is && was->kind != is->kind) {
      out.wrong.push_back("the type " + name + " was of the kind " + was->kind + " and is now of the kind " + is->kind +
                          "; give the new one another name");
    }
    if (was && (!is || was->text != is->text)) {
      block += was->text + "\n";
    }
  }
  for (const auto &[name, lines] : before.ops) {
    const OpLine *was = before.op(name), *is = now.op(name);
    if (was && !is) {
      block += was->text + "\n";
    }
    if (!was || !is) {
      continue;
    }
    const std::string raise = " (it was " + std::to_string(was->version) + ")";
    if (was->version != is->version) {
      block += was->text + "\n";
      if (is->version != was->version + 1) {
        out.wrong.push_back("the version of the op " + name + " has to go up by one" + raise);
      }
    }
    else if (!same_line(*was, *is, table)) {
      out.wrong.push_back("the op " + name + " has changed, so its version has to go up by one" + raise);
    }
  }
  for (const auto &[name, lines] : now.types) {
    block += before.type(name) ? "" : "new type " + name + "\n";
  }
  for (const auto &[name, lines] : now.ops) {
    if (before.op(name)) {
      continue;
    }
    block += "new op " + name + "\n";
    const auto it = before.ops.find(name);
    const uint32_t first = it == before.ops.end() ? 1 : it->second.back().line.version + 1;
    if (lines.back().line.version != first) {
      out.wrong.push_back("the new op " + name + " has to start with version " + std::to_string(first) +
                          (first > 1 ? ", because there was one of that name" : ""));
    }
  }
  out.old = old + (block.empty() ? "" : "\n" + block);
  for (std::string &w : check_history(OpHistory(out.all, out.old), table)) {
    out.wrong.push_back(std::move(w));
  }
  return out;
}

} // namespace ubertopo::test
