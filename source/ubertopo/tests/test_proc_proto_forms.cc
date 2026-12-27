/* The saved form of a prototype and of a column of them (docs/plans/2026-12-24-placement-record/prototypes.md, "Saved
 * states"): what is written is read back as an equal value, and bytes from anywhere are either refused or already
 * in the one form that their value has. */

#include "support/proc_prototypes.h"

#include "ubertopo/proc/run/state.h"

#include <cmath>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

const OpTable &table()
{
  return prototype_table();
}
const TypeFns &fns_of(const char *type)
{
  return table().type(table().find_type(type))->fns;
}

std::string bytes_of(const char *type, const Object &v)
{
  string out;
  fns_of(type).write(v, out);
  return std::string(out.c_str(), out.size());
}
Hash128 hash_of(const char *type, const Object &v)
{
  Hasher128 h(ident::tag::TestOnly);
  fns_of(type).hash(v, h);
  return h.finish();
}

/** Every value that was read, by its hash: two forms of one value would be found here. */
std::map<Hash128, std::string> g_forms;

/** Reads bytes that anyone may have written. What is accepted is written as the same bytes, and no other bytes gave a
 * value with its hash. */
ObjectPtr read_bytes(const char *type, const std::string &bytes, std::string *says = nullptr, int max_depth = 64)
{
  string why;
  const std::string_view all(bytes.data(), bytes.size());
  const ObjectPtr v = fns_of(type).read(ReadContext{table(), max_depth}, all, why);
  UT_CHECK(bool(v) == (why.size() == 0));
  if (v) {
    UT_CHECK(bytes_of(type, *v) == bytes);
    const Hash128 hash = ident::derive(ident::tag::TestOnly, type, hash_of(type, *v));
    UT_CHECK(g_forms.emplace(hash, bytes).first->second == bytes);
  }
  if (says) {
    *says = why.c_str();
  }
  return v;
}
bool reads(const char *type, const std::string &bytes, int max_depth = 64)
{
  return bool(read_bytes(type, bytes, nullptr, max_depth));
}
bool refused(const char *type, const std::string &bytes, const char *says, int max_depth = 64)
{
  std::string why;
  return !read_bytes(type, bytes, &why, max_depth) && is_text(why, says);
}

/* ---- Forms that are written by hand ---- */

std::string number_bytes(int64_t v)
{
  return std::string(reinterpret_cast<const char *>(&v), 8);
}
std::string id_bytes(PersistentId id)
{
  return std::string(reinterpret_cast<const char *>(&id), 16);
}
std::string text_bytes(const std::string &s)
{
  return number_bytes(int64_t(s.size())) + s;
}

/** What the bytes of a prototype say, right or wrong. */
struct Form {
  struct Level {
    PersistentId id;
    int64_t level;
  };
  struct Pair {
    PersistentId id;
    int64_t node;
    PersistentId inner;
  };
  struct Place {
    std::string name, kind;
    double at[3], turn[4];
  };
  std::string type = "body";
  std::string content;
  int64_t depth = 0;
  std::vector<Level> levels;
  std::vector<Pair> pairs;
  std::vector<Place> connectors;

  void add_element(PersistentId id, uint64_t geo)
  {
    content += id_bytes(id) + id_bytes({}) + number_bytes(int64_t(geo)) + number_bytes(0);
  }
  std::string bytes() const
  {
    std::string out = text_bytes(type) + text_bytes(content) + number_bytes(depth);
    out += number_bytes(int64_t(levels.size()));
    for (const Level &l : levels) {
      out += id_bytes(l.id) + number_bytes(l.level);
    }
    out += number_bytes(int64_t(pairs.size()));
    for (const Pair &p : pairs) {
      out += id_bytes(p.id) + number_bytes(p.node) + id_bytes(p.inner);
    }
    out += number_bytes(int64_t(connectors.size()));
    for (const Place &c : connectors) {
      out += text_bytes(c.name) + text_bytes(c.kind);
      out.append(reinterpret_cast<const char *>(c.at), sizeof(c.at));
      out.append(reinterpret_cast<const char *>(c.turn), sizeof(c.turn));
    }
    return out;
  }
};

/** At depth 1: an element of the document, one from the root, one made there, and one that left a group there. */
Form sample()
{
  Form f;
  const PersistentId inner = document_id(100), left = complete_id(7, inner);
  f.add_element(document_id(1), 11);
  f.add_element(document_id(2), 12);
  f.add_element(document_id(3), 13);
  f.add_element(left, 14);
  f.depth = 1;
  f.levels = {{document_id(1), -1}, {document_id(2), 0}};
  if (f.levels[1].id < f.levels[0].id) {
    std::swap(f.levels[0], f.levels[1]);
  }
  f.pairs = {{left, 7, inner}};
  f.connectors = {{"base", "", {0, 0, 0}, {1, 0, 0, 0}}, {"side", "arm", {1, -2.5, 3}, {1, 0, 1, 0}}};
  return f;
}
/** What test_prototype() makes. */
Form small(int i, bool levels = false)
{
  Form f;
  f.add_element(document_id(i), uint64_t(i) + 1);
  if (levels) {
    f.levels = {{document_id(i), -1}};
  }
  return f;
}

/** Bytes of the type column. */
std::string column_form(const std::vector<Form> &prototypes, const std::vector<uint32_t> &places)
{
  std::string out = number_bytes(int64_t(places.size()));
  for (size_t i = 0; i < places.size(); i++) {
    out += id_bytes(document_id(int(i)));
  }
  out += '\x9' + number_bytes(int64_t(prototypes.size()));
  for (const Form &f : prototypes) {
    out += text_bytes(f.bytes());
  }
  for (const uint32_t place : places) {
    out.append(reinterpret_cast<const char *>(&place), 4);
  }
  return out;
}

void test_forms()
{
  const ObjectPtr v = read_bytes(kProtoType, sample().bytes());
  UT_CHECK(v);
  const Prototype &p = as_prototype(*v);
  const IdBook &book = p.content().book();
  UT_CHECK(book.depth == 1 && book.others.size() == 2 && book.pairs.size() == 1 && p.content().has_ids());
  UT_CHECK(book.level(document_id(1)) == -1 && book.level(document_id(2)) == 0 && book.level(document_id(3)) == 1);
  UT_CHECK(p.connectors().size() == 2 && p.find("side")->frame.at[1] == -2.5 && view(p.find("side")->kind) == "arm");

  /* the depth and the levels are in the hash */
  Form deeper = sample(), other = sample();
  deeper.depth = 2;
  other.levels[0].level = other.levels[0].level == 0 ? -1 : 0;
  const Hash128 hash = p.hash();
  UT_CHECK(as_prototype(*read_bytes(kProtoType, deeper.bytes())).hash() != hash);
  UT_CHECK(as_prototype(*read_bytes(kProtoType, other.bytes())).hash() != hash);

  /* what an op makes has the same form */
  for (const bool levels : {false, true}) {
    const ObjectPtr made = test_prototype(table(), 5, levels);
    UT_CHECK(as_prototype(*made).has_book() == levels && bytes_of(kProtoType, *made) == small(5, levels).bytes());
    UT_CHECK(as_prototype(*read_bytes(kProtoType, small(5, levels).bytes())).hash() == as_prototype(*made).hash());
  }

  /* Without ids the depth isn't in the hash, so only 0 is right. */
  Form bare;
  UT_CHECK(reads(kProtoType, bare.bytes()));
  bare.depth = 1;
  UT_CHECK(refused(kProtoType, bare.bytes(), "a content without ids has a depth"));
  IdBook deep;
  deep.depth = 3;
  const Datum empty(table(), table().find_type("body"), make_object(Elements()), std::move(deep), false);
  const Prototype at_root(table(), empty, {});
  bare.depth = 0;
  UT_CHECK(at_root.content().book().depth == 0 && bytes_of(kProtoType, at_root) == bare.bytes());

  const ObjectPtr cells = read_bytes(kColumnType, column_form({small(1), sample(), small(2)}, {0, 1, 0, 2, 1}));
  UT_CHECK(is_text(cells_text(static_cast<const ColumnValues &>(*cells).cells()), "prototype 0 1 0 2 1"));
  UT_CHECK(reads(kColumnType, column_form({}, {})));
}

/* ---- What is refused ---- */

template <typename Change> std::string changed(const Change &change)
{
  Form f = sample();
  change(f);
  return f.bytes();
}

void test_wrong_prototypes()
{
  const auto wrong = [](const char *says, const auto &change) { return refused(kProtoType, changed(change), says); };
  const struct {
    const char *type, *why;
  } types[] = {{"nothing", "isn't there"},     {"", "isn't there"},
               {"coll", "can hold prototypes itself"}, {"column", "can hold prototypes itself"},
               {"proto", "can hold prototypes itself"}, {"connector", "isn't opaque"},
               {"ref", "isn't opaque"},         {"float", "isn't opaque"},
               {"frame", "has no op proto.make"}};
  for (const auto &t : types) {
    const std::string says = std::string("the content of a prototype has the type \"") + t.type + "\", which " + t.why;
    UT_CHECK(wrong(says.c_str(), [&](Form &f) { f.type = t.type; }));
  }
  UT_CHECK(reads(kProtoType, changed([](Form &f) { f.type = "points"; })));
  UT_CHECK(wrong("the content of a prototype: not a whole number of elements", [](Form &f) { f.content += "x"; }));

  const char *const depth = "the depth of the content isn't from 0 to the greatest one";
  for (const int64_t d : {int64_t(-1), int64_t(65), INT64_MIN, INT64_MAX, int64_t(1) << 32}) {
    UT_CHECK(wrong(depth, [&](Form &f) { f.depth = d; }));
  }
  UT_CHECK(reads(kProtoType, changed([](Form &f) { f.depth = 64; })));
  UT_CHECK(reads(kProtoType, sample().bytes(), 1) && refused(kProtoType, sample().bytes(), depth, 0));

  const char *const levels = "the levels aren't below the depth, or their ids aren't in order";
  for (const int64_t level : {int64_t(1), int64_t(2), int64_t(-2), (int64_t(1) << 32) - 1, INT64_MIN}) {
    UT_CHECK(wrong(levels, [&](Form &f) { f.levels[0].level = level; }));
  }
  UT_CHECK(wrong(levels, [](Form &f) { std::swap(f.levels[0], f.levels[1]); }));
  UT_CHECK(wrong(levels, [](Form &f) { f.levels.push_back(f.levels[1]); }));
  std::string says;
  const auto starts = [&](const char *start, const auto &change) {
    return !read_bytes(kProtoType, changed(change), &says) && says.compare(0, strlen(start), start) == 0;
  };
  UT_CHECK(starts("a level that doesn't fit the value", [](Form &f) { f.levels = {{document_id(50), 0}}; }));

  const char *const pairs = "a pair has no group node, or the ids of the pairs aren't in order";
  for (const int64_t node : {int64_t(0), int64_t(-7), kMaxId + 1, INT64_MIN}) {
    UT_CHECK(wrong(pairs, [&](Form &f) { f.pairs[0].node = node; }));
  }
  UT_CHECK(wrong(pairs, [](Form &f) { f.pairs.push_back(f.pairs[0]); }));
  const char *const unfit = "a pair that doesn't fit the value or its id";
  UT_CHECK(wrong(unfit, [](Form &f) { f.pairs[0].node = 8; }));
  UT_CHECK(wrong(unfit, [](Form &f) { f.pairs[0].inner = document_id(101); }));
  UT_CHECK(wrong(unfit, [](Form &f) { f.pairs[0] = {complete_id(7, document_id(9)), 7, document_id(9)}; }));

  const char *const names = "a connector has no name, or the connectors aren't sorted by name";
  UT_CHECK(wrong(names, [](Form &f) { f.connectors[0].name = ""; }));
  UT_CHECK(wrong(names, [](Form &f) { std::swap(f.connectors[0], f.connectors[1]); }));
  UT_CHECK(wrong(names, [](Form &f) { f.connectors[1].name = "base"; }));
  UT_CHECK(wrong("the frame of a connector isn't in its one form", [](Form &f) { f.connectors[1].turn[0] = 2; }));
  UT_CHECK(wrong("the frame of a connector isn't in its one form", [](Form &f) { f.connectors[0].at[2] = -0.0; }));
  UT_CHECK(wrong("the frame of a connector isn't in its one form", [](Form &f) { f.connectors[0].at[2] = HUGE_VAL; }));
  UT_CHECK(refused(kProtoType, sample().bytes() + "x", "bytes are left over after a prototype"));

  /* counts that nothing backs */
  Form bare;
  const std::string start = text_bytes("body") + text_bytes("") + number_bytes(0);
  UT_CHECK(bare.bytes() == start + number_bytes(0) + number_bytes(0) + number_bytes(0));
  for (const int64_t count : {int64_t(1), int64_t(1) << 40, INT64_MAX, int64_t(-1)}) {
    const std::string many = number_bytes(count);
    UT_CHECK(refused(kProtoType, start + many, "it has fewer bytes than its levels need"));
    UT_CHECK(refused(kProtoType, start + number_bytes(0) + many, "it has fewer bytes than its pairs need"));
    UT_CHECK(refused(kProtoType, start + number_bytes(0) + number_bytes(0) + many,
                     "it has fewer bytes than its connectors need, or too many connectors"));
    UT_CHECK(refused(kProtoType, text_bytes("body") + many, "the content of a prototype goes beyond the end"));
  }
}

void test_wrong_columns()
{
  const Form a = small(1), b = small(2);
  const char *const place = "a row has a prototype that isn't there, or they aren't in the order of their first use";
  UT_CHECK(reads(kColumnType, column_form({a, b}, {0, 1, 1})) && reads(kColumnType, column_form({b, a}, {0, 1, 1})));
  UT_CHECK(refused(kColumnType, column_form({a, b}, {0, 1, 2}), place));
  UT_CHECK(refused(kColumnType, column_form({a, b}, {0, 1, UINT32_MAX}), place));
  UT_CHECK(refused(kColumnType, column_form({a, b}, {1, 0, 0}), place));
  UT_CHECK(refused(kColumnType, column_form({}, {0}), place));
  UT_CHECK(refused(kColumnType, column_form({a, b}, {0, 0, 0}), "a column has a prototype that no row uses"));
  UT_CHECK(refused(kColumnType, column_form({a, a}, {0, 1, 0}), "two prototypes of a column are equal"));
  const char *const more = "a column has more prototypes than rows, or fewer bytes than they need";
  UT_CHECK(refused(kColumnType, column_form({a, b}, {0}), more) && refused(kColumnType, column_form({a}, {}), more));
  const std::string good = column_form({a, b}, {0, 1, 1});
  UT_CHECK(refused(kColumnType, good.substr(0, good.size() - 1), "a column has fewer bytes than its rows need"));
  UT_CHECK(refused(kColumnType, good + "x", "bytes are left over"));
  Form inner = a;
  inner.depth = -1;
  const char *const depth = "the depth of the content isn't from 0 to the greatest one";
  UT_CHECK(refused(kColumnType, column_form({inner}, {0}), depth));
  UT_CHECK(refused(kColumnType, column_form({sample()}, {0}), depth, 0));
}

/** Cuts, changed bits and other changes of good bytes: nothing crashes, and what is accepted is in its one form. */
void test_changed_bytes()
{
  Random rng(41);
  const ObjectPtr column = read_bytes(kColumnType, column_form({small(1), sample()}, {0, 1, 0}));
  Rows rows;
  for (int i = 0; i < 3; i++) {
    rows.add(document_id(i), document_id(i + 10));
  }
  Collection items(std::move(rows));
  items.set("prototype", static_cast<const ColumnValues &>(*column).shared_cells());
  const struct {
    const char *type;
    std::string bytes;
  } cases[] = {{kProtoType, sample().bytes()},
               {kColumnType, bytes_of(kColumnType, *column)},
               {kCollType, bytes_of(kCollType, items)}};
  for (const auto &c : cases) {
    UT_CHECK(reads(c.type, c.bytes) && !reads(c.type, c.bytes + '\0'));
    for (size_t size = 0; size < c.bytes.size(); size++) {
      UT_CHECK(!reads(c.type, c.bytes.substr(0, size)));
    }
    for (size_t at = 0; at < c.bytes.size(); at++) {
      for (const int bit : {0, 6, 7}) {
        std::string other = c.bytes;
        other[at] = char(other[at] ^ (1 << bit));
        reads(c.type, other);
      }
    }
    for (int i = 0; i < 3000; i++) {
      std::string other = c.bytes;
      for (int n = 1 + rng.below(3); n > 0 && !other.empty(); n--) {
        const size_t at = size_t(rng.below(int(other.size())));
        switch (rng.below(4)) {
        case 0:
          other[at] = char(rng.next());
          break;
        case 1:
          other.erase(at, size_t(1 + rng.below(16)));
          break;
        case 2:
          other.insert(at, other.substr(size_t(rng.below(int(other.size()))), size_t(rng.below(24))));
          break;
        default:
          other.replace(at, 8, number_bytes(rng.below(2) ? int64_t(rng.next()) : int64_t(rng.below(9))));
        }
      }
      reads(c.type, other);
    }
  }
}

/* ---- In a state ---- */

/** A prototype and a collection with it are fed back inside a group. Its body has parts from the group inside that one,
 * from outside and of its own. */
void test_state()
{
  ProtoBench b(R"(def d1 group
  out 901 body "from a group"
  node 1 t.box
    a = value
  result 901 = 1 out
def d2 group
  in 801 body "from outside"
  out 901 proto "prototype"
  out 902 coll "items"
  node 10 group d1
  node 11 t.join
    a = 10 901
    b = in 801
  node 12 t.box
    a = value
  node 13 t.join
    a = 11 out
    b = 12 out
  node 14 proto.make.body
    content = 13 out
    before = none
  node 15 proto.entry
    before = none
    name = value
    prototype = 14 prototype
  node 16 feedback.read.proto
    initial = 14 prototype
  node 17 feedback.write.proto
    pair = 16 pair
    value = 14 prototype
  node 18 feedback.read.coll
    initial = 15 items
  node 19 feedback.write.coll
    pair = 18 pair
    value = 15 items
  result 901 = 16 value
  result 902 = 18 value
def d3 root
  out 901 proto "prototype"
  out 902 coll "items"
  node 20 t.box
    a = value
  node 21 group d2
    801 = 20 out
  result 901 = 21 901
  result 902 = 21 902
)");
  b.set("d2", 15, text_value("pole"), Kind::Input, 1);
  b.set("d2", 14, connector_list({{"base"}, {"top", "end", {0, 0, 8}}}));
  b.run_ok();
  const Prototype before = b.proto(0);
  const Hash128 proto_hash = b.r.outputs[0].hash(), coll_hash = b.r.outputs[1].hash();
  const IdBook &book = before.content().book();
  UT_CHECK(book.depth == 1 && book.others.size() == 2 && book.pairs.size() == 2 && before.connectors().size() == 2);

  const string saved = write_state(*b.table, b.state);
  State state;
  Error error;
  UT_CHECK(b.state.entries.size() == 2 && read_state(view(saved), *b.table, b.limits, state, error));
  UT_CHECK(hash_state(state) == hash_state(b.state) && write_state(*b.table, state) == saved);

  /* the next run has the old values first, with the levels and pairs of the content */
  b.set("d2", 12, whole(3));
  b.state = state;
  b.cache.clear();
  b.run_ok();
  UT_CHECK(b.r.dropped.size() == 0 && b.r.outputs[0].hash() == proto_hash && b.r.outputs[1].hash() == coll_hash);
  const IdBook &after = b.proto(0).content().book();
  UT_CHECK(b.proto(0).hash() == before.hash() && after.depth == 1);
  UT_CHECK(after.others.size() == 2 && after.pairs.size() == 2);
  for (size_t i = 0; i < 2; i++) {
    UT_CHECK(after.others[i].id == book.others[i].id && after.others[i].level == book.others[i].level);
    UT_CHECK(after.pairs[i].id == book.pairs[i].id && after.pairs[i].node == 10);
    UT_CHECK(after.pairs[i].inner == book.pairs[i].inner);
  }
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() != proto_hash);

  /* a text that someone changed */
  Random rng(5);
  const std::string text(saved.c_str(), saved.size());
  for (int i = 0; i < 1000; i++) {
    std::string other = text;
    for (int n = 1 + rng.below(3); n > 0; n--) {
      const size_t at = size_t(rng.below(int(other.size())));
      if (rng.below(3)) {
        other[at] = "0123456789abcdef\\x\"\n "[rng.below(21)];
      }
      else {
        other.erase(at, 1 + rng.below(9));
      }
    }
    State read;
    if (read_state(other, *b.table, b.limits, read, error)) {
      UT_CHECK(view(write_state(*b.table, read)) == other);
    }
  }
}

} // namespace

int main()
{
  test_forms();
  test_wrong_prototypes();
  test_wrong_columns();
  test_changed_bytes();
  test_state();
  return ut_test_end();
}
