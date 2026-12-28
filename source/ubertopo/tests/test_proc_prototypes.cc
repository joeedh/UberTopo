/* Prototypes in the evaluator (docs/plans/2026-12-24-placement-record/prototypes.md): the ops, groups, columns of them,
 * and what the cache and the limits count.
 *
 *   test_proc_prototypes            the tests
 *   test_proc_prototypes --measure  times with 10,000 different prototypes */

#include "support/proc_prototypes.h"
#include "support/proc_sizes.h"

#include <algorithm>
#include <chrono>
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

/** The bodies of @p cells, by the number of their first element. */
std::string bodies_text(const Cells &cells)
{
  std::string out;
  for (int row = 0; row < cells.size(); row++) {
    const Elements &body = static_cast<const Elements &>(*prototype_in(cells, row).content().object());
    out += (row > 0 ? " " : "") + std::to_string(body.items[0].geo);
  }
  return out;
}

/* ---- proto.make ---- */

const char *const kMake = R"(def d1 root
  out 901 proto "prototype"
  node 1 t.box
    a = value
  node 2 connector.add
    before = none
    name = value
    kind = value
    at = value
    x = value
    z = value
  node 3 proto.make.body
    content = 1 out
    before = 2 items
  result 901 = 3 prototype
)";

/** The connector of node 2, and those that node 3 has itself. */
void set_connectors(ProtoBench &b, const ConnectorEntry &linked, const std::vector<ConnectorEntry> &own)
{
  const auto vector = [](const double *from) {
    Value v;
    v.type = kVec3;
    std::copy_n(from, 3, v.f);
    return v;
  };
  b.set("d1", 2, text_value(linked.name), Kind::Input, 1);
  b.set("d1", 2, text_value(linked.kind), Kind::Input, 2);
  b.set("d1", 2, vector(linked.at), Kind::Input, 3);
  b.set("d1", 2, vector(linked.x), Kind::Input, 4);
  b.set("d1", 2, vector(linked.z), Kind::Input, 5);
  b.set("d1", 3, connector_list(own));
}

void test_make()
{
  ProtoBench b(kMake);
  b.options.tier = RunTier::Fast; /* the ops t.* aren't exact */
  const ConnectorEntry base{"base"}, side{"side", "arm", {1, 2, 3}, {0, 5, 0}, {0.1, 0, 0}}, top{"Top", "", {0, 0, 9}};
  set_connectors(b, base, {side, top});
  b.run_ok();
  const Prototype &p = b.proto(0);
  UT_CHECK(view(p.type_name()) == "body" && p.connectors().size() == 3);
  /* by bytes, so upper case comes first */
  UT_CHECK(view(p.connectors()[0].name) == "Top" && view(p.connectors()[1].name) == "base");
  const Connector *found = p.find("side");
  UT_CHECK(found == &p.connectors()[2] && view(found->kind) == "arm" && found->frame.at[2] == 3);
  const FrameMatrix m = matrix_of(found->frame);
  UT_CHECK(m.m[1][0] == 1 && m.m[0][2] == 1 && !p.find("") && !p.find("a") && !p.find("z") && !p.find("bas"));

  /* the order in which connectors are given isn't in the value */
  const Hash128 hash = b.r.outputs[0].hash();
  set_connectors(b, top, {base, side});
  b.run_ok();
  UT_CHECK(b.runs("proto.make.body") == 1 && b.r.outputs[0].hash() == hash);
  const auto differs = [&](const ConnectorEntry &other) {
    set_connectors(b, top, {base, other});
    b.run_ok();
    return b.r.outputs[0].hash() != hash;
  };
  UT_CHECK(differs({"side", "arm", {1, 2, 3.5}, {0, 5, 0}, {0.1, 0, 0}}));
  UT_CHECK(differs({"side", "arm", {1, 2, 3}, {0, -5, 0}, {0.1, 0, 0}}));
  UT_CHECK(differs({"side", "leg", {1, 2, 3}, {0, 5, 0}, {0.1, 0, 0}}));
  UT_CHECK(differs({"sides", "arm", {1, 2, 3}, {0, 5, 0}, {0.1, 0, 0}}));
  UT_CHECK(!differs(side));
  b.set("d1", 1, whole(3));
  b.run_ok();
  UT_CHECK(b.r.outputs[0].hash() != hash);

  /* names that aren't there or are there twice */
  set_connectors(b, base, {side, side});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "\"side\""));
  set_connectors(b, base, {side, base});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "(the first 1 are those of before)"));
  set_connectors(b, base, {side, {""}});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "proto.make.body: connector 2 has no name"));
  set_connectors(b, {""}, {side});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "proto.make.body: connector 0 has no name"));
  set_connectors(b, base, {{"flat", "", {0, 0, 0}, {0, 0, 2}, {0, 0, 1}}});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "proto.make.body: connector \"flat\": "));
  set_connectors(b, {"none", "", {0, 0, 0}, {0, 0, 0}, {0, 0, 1}}, {});
  UT_CHECK(b.fails(ErrorCode::OpFailed, "proto.make.body: connector \"none\": "));

  /* what the list has if an author gives nothing */
  const OpDef &add = *table().op(table().find_op("connector.add"));
  UT_CHECK(add.inputs[4].default_value.f[0] == 1 && add.inputs[5].default_value.f[2] == 1);
}

/* ---- Which types can be a content ---- */

void test_refused_types()
{
  OpTable t = table();
  string why;
  const auto refused = [&](TypeId type, const char *says) {
    const int ops = int(t.op_count());
    why = "";
    return add_prototypes(t, type, why) == -1 && is_text(why.c_str(), says) && int(t.op_count()) == ops;
  };
  for (const char *name : {"coll", "column", "proto"}) {
    const std::string value = std::string("a value of the type ") + name;
    UT_CHECK(refused(t.find_type(name), (value + " can't be in a prototype: it can hold prototypes itself").c_str()));
  }
  for (const char *name : {"connector", "cell", "ref", "float", "rows", "color"}) {
    const std::string says = std::string("a value of the type ") + name + " can't be in a prototype: it isn't opaque";
    UT_CHECK(refused(t.find_type(name), says.c_str()));
  }
  TypeDef bare;
  bare.name = "bare";
  const TypeId without = t.add_type(bare, why);
  UT_CHECK(without >= 0 && refused(without, "a value of the type bare can't be in a prototype: it has no functions"));
  UT_CHECK(refused(kNoType, "there is no such type") && refused(TypeId(9999), "there is no such type"));
  UT_CHECK(add_prototypes(t, t.find_type("body"), why) == -1);                /* twice */
  UT_CHECK(add_prototypes(t, t.find_type(kFrameType), why) >= 0);             /* any other opaque type */
  OpTable early = collection_table();
  UT_CHECK(add_prototypes(early, early.find_type("body"), why) == -1 && !add_prototype_ops(t, why));
  OpTable bodies = element_table().table;
  UT_CHECK(!add_prototype_ops(bodies, why));
  UT_CHECK(is_text(why.c_str(), "prototypes need the types coll and column in the table first"));
}

/* ---- Groups ---- */

/* tests.md, P1: out of two groups and into another. */
void test_sealed()
{
  ProtoBench b(R"(def d1 group
  out 901 proto "prototype"
  out 902 coll "a collection with it"
  out 903 body "the content"
  node 1 t.box
    a = value
  node 2 proto.make.body
    content = 1 out
    before = none
  node 3 proto.entry
    before = none
    name = value
    prototype = 2 prototype
  result 901 = 2 prototype
  result 902 = 3 items
  result 903 = 1 out
def d2 group
  out 901 proto "prototype"
  out 902 coll "a collection with it"
  out 903 body "the content"
  node 10 group d1
  result 901 = 10 901
  result 902 = 10 902
  result 903 = 10 903
def d3 group
  in 801 proto "prototype"
  out 901 proto "the same"
  out 902 coll "a collection with it"
  node 20 proto.entry
    before = none
    name = value
    prototype = in 801
  result 901 = in 801
  result 902 = 20 items
def d4 root
  out 901 proto "outside"
  out 902 coll "made inside"
  out 903 body "the content"
  out 904 proto "from the other group"
  out 905 coll "made there"
  node 30 group d2
  node 31 group d3
    801 = 30 901
  result 901 = 30 901
  result 902 = 30 902
  result 903 = 30 903
  result 904 = 31 901
  result 905 = 31 902
)");
  b.set("d1", 3, text_value("a"), Kind::Input, 1);
  b.set("d3", 20, text_value("a"), Kind::Input, 1);
  b.run_ok();
  const Prototype *p = &b.proto(0);
  UT_CHECK(b.runs("proto.make.body") == 1 && &b.proto(3) == p);
  UT_CHECK(&prototype_in(*b.coll(1).find("prototype"), 0) == p && &prototype_in(*b.coll(4).find("prototype"), 0) == p);
  /* the two collections and the body on their ways, and never the prototype */
  UT_CHECK(b.r.stats.renames.values == 2 * 2 + 1);

  /* The content has its ids as in the group where it was made, and the body that left has others. */
  const Datum &inside = p->content();
  UT_CHECK(inside.book().depth == 2 && inside.book().others.size() == 0 && inside.book().pairs.size() == 0);
  const Elements &body = static_cast<const Elements &>(*inside.object());
  const Val outside = b.out(2);
  UT_CHECK(body.items.size() == 2 && outside.items.size() == 2);
  for (size_t i = 0; i < outside.items.size(); i++) {
    const Element &a = body.items[i], &c = outside.items[i];
    UT_CHECK(a.geo == c.geo && c.id == complete_id(30, complete_id(10, a.id)));
  }
}

void test_shared_between_groups()
{
  ProtoBench b(R"(def d1 group
  out 901 proto "prototype"
  node 1 t.box
    a = value
  node 2 proto.make.body
    content = 1 out
    before = none
  result 901 = 2 prototype
def d2 group
  out 901 proto "prototype"
  node 10 group d1
  result 901 = 10 901
def d3 root
  in 801 bool "which"
  out 901 proto "depth 1"
  out 902 proto "depth 1 again"
  out 903 proto "depth 2"
  out 904 proto "chosen"
  node 20 group d1
  node 21 group d1
  node 22 group d2
  node 23 switch.proto
    choice = in 801
    no = 20 901
    yes = 22 901
  result 901 = 20 901
  result 902 = 21 901
  result 903 = 22 901
  result 904 = 23 value
)");
  for (const bool which : {false, true}) {
    b.values.inputs[0].b = which;
    b.run_ok();
    UT_CHECK(&b.proto(0) == &b.proto(1) && &b.proto(0) != &b.proto(2));
    UT_CHECK(b.r.outputs[0].hash() != b.r.outputs[2].hash());
    UT_CHECK(&b.proto(3) == &b.proto(which ? 2 : 0));
    UT_CHECK(b.r.stats.renames.values == 0);
  }
}

/* ---- Columns of prototypes ---- */

CellsPtr cells_of(std::initializer_list<int> bodies)
{
  CellsBuilder b(CellType::Prototype, int(bodies.size()));
  for (const int i : bodies) {
    b.add_prototype(test_prototype(table(), i));
  }
  string why;
  return b.finish(why);
}
CellsPtr rows_of(const CellsPtr &cells, std::initializer_list<int> rows)
{
  RowMap map;
  for (const int row : rows) {
    map.at.append(row);
  }
  string why;
  return take_rows(cells, map, why);
}

void test_cells()
{
  /* equal ones that were made apart are one, and the first use decides the order */
  const CellsPtr cells = cells_of({4, 7, 4, 2, 7});
  UT_CHECK(is_text(cells_text(*cells), "prototype 0 1 0 2 1") && is_text(bodies_text(*cells), "5 8 5 3 8"));
  UT_CHECK(cells->size() == 5 && cells->prototypes().size() == 3);

  const CellsPtr back = rows_of(cells, {4, 3, 2, 1, 0});
  UT_CHECK(is_text(cells_text(*back), "prototype 0 1 2 0 2") && is_text(bodies_text(*back), "8 3 5 8 5"));
  UT_CHECK(back->hash() != cells->hash() && back->hash() == cells_of({7, 2, 4, 7, 4})->hash());
  const CellsPtr again = rows_of(back, {4, 3, 2, 1, 0});
  UT_CHECK(again->hash() == cells->hash() && is_text(cells_text(*again), "prototype 0 1 0 2 1"));
  for (int i = 0; i < 3; i++) {
    UT_CHECK(again->prototypes()[i].get() == cells->prototypes()[i].get());
  }

  /* rows from two columns that met their prototypes in different orders */
  CellsBuilder both(CellType::Prototype, 5);
  const CellsPtr other = cells_of({9, 7, 2, 4});
  both.add_rows(*cells, {0, 1, 0});
  both.add_rows(*other, {2, 1});
  string why;
  const CellsPtr joined = both.finish(why);
  UT_CHECK(joined->hash() == cells->hash() && is_text(cells_text(*joined), "prototype 0 1 0 2 1"));

  const CellsPtr none = rows_of(cells, {}), one = rows_of(cells, {3, 3});
  UT_CHECK(none->size() == 0 && none->prototypes().size() == 0 && none->hash() == cells_of({})->hash());
  UT_CHECK(one->size() == 2 && one->prototypes().size() == 1 && one->hash() == cells_of({2, 2})->hash());
  UT_CHECK(one->hash() != cells_of({2})->hash() && none->hash() != one->hash());
}

void test_filter_and_join()
{
  ProtoBench b(R"(def d1 group
  in 801 string "name"
  out 901 coll "match"
  out 902 coll "rest"
  out 903 coll "joined"
  node 1 test.prototypes
    count = value
  node 2 attr.get
    param name "name"
    items = 1 items
  node 3 column.is
    a = 2 values
    text = in 801
  node 4 filter
    items = 1 items
    flags = 3 flags
  node 5 x.self
    items = 1 items
  node 6 x.reverse
    items = 1 items
  node 7 attr.join
    param by "self"
    param prefix "own_"
    items = 5 items
    from = 6 items
  result 901 = 4 match
  result 902 = 4 rest
  result 903 = 7 items
def d2 root
  in 801 string "name"
  out 901 coll "match"
  out 902 coll "rest"
  out 903 coll "joined"
  node 10 group d1
    801 = in 801
  result 901 = 10 901
  result 902 = 10 902
  result 903 = 10 903
)");
  b.options.tier = RunTier::Strict;
  b.set("d1", 1, whole(4), Kind::Input, 0);
  const auto text = [&](int output) { return bodies_text(*b.coll(output).find("prototype")); };
  const auto size = [&](int output) { return b.coll(output).find("prototype")->prototypes().size(); };
  b.values.inputs[0].s = "2";
  b.run_ok();
  UT_CHECK(is_text(text(0), "3") && is_text(text(1), "1 2 4") && size(0) == 1 && size(1) == 3);
  const Collection &joined = b.coll(2);
  UT_CHECK(is_text(bodies_text(*joined.find("own_prototype")), "1 2 3 4"));
  UT_CHECK(joined.find("own_prototype")->hash() == joined.find("prototype")->hash());
  b.values.inputs[0].s = "none";
  b.run_ok();
  UT_CHECK(is_text(text(0), "") && is_text(text(1), "1 2 3 4") && size(0) == 0);
  UT_CHECK(b.coll(1).find("prototype")->hash() == b.coll(2).find("prototype")->hash());
  b.set("d1", 1, whole(1), Kind::Input, 0);
  b.values.inputs[0].s = "0";
  b.run_ok();
  UT_CHECK(is_text(text(0), "1") && is_text(text(1), "") && size(1) == 0);
}

/* ---- proto.entry and column.lookup ---- */

const char *const kEntries = R"(def d1 root
  out 901 coll "items"
  node 1 test.prototypes
    count = value
  node 2 t.box
    a = value
  node 3 proto.make.body
    content = 2 out
    before = none
  node 4 proto.entry
    before = none
    name = value
    prototype = 3 prototype
  node 5 proto.entry
    before = 4 items
    name = value
    prototype = 3 prototype
  result 901 = 5 items
)";

void test_entries()
{
  ProtoBench b(kEntries);
  const auto name = [&](int node, const char *s) { b.set("d1", node, text_value(s), Kind::Input, 1); };
  name(4, "pole");
  name(5, "lamp");
  b.run_ok();
  const Collection first = b.coll(0);
  UT_CHECK(is_text(names_text(first), "name prototype"));
  UT_CHECK(is_text(cells_text(*first.find("name")), "string pole lamp"));
  UT_CHECK(is_text(cells_text(*first.find("prototype")), "prototype 0 0"));
  /* the ids and the draw keys come from the names */
  name(4, "mast");
  b.run_ok();
  const IdArray &ids = *b.coll(0).ids(), &keys = *b.coll(0).draw_keys();
  UT_CHECK(ids[1] == (*first.ids())[1] && ids[0] != (*first.ids())[0]);
  UT_CHECK(keys[1] == (*first.draw_keys())[1] && keys[0] != (*first.draw_keys())[0]);

  name(4, "lamp");
  UT_CHECK(b.fails(ErrorCode::OpFailed, "proto.entry: row 0"));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "has the name \"lamp\" already"));
  name(4, "");
  UT_CHECK(b.fails(ErrorCode::OpFailed, "proto.entry: the name is empty"));
  name(4, "pole");
  b.options.limits.max_ids = 2;
  b.cache.clear();
  b.run_ok();
  b.options.limits.max_ids = RunLimits().max_ids;

  /* another collection as `before` */
  std::string text = kEntries;
  text.replace(text.find("before = 4 items"), 16, "before = 1 items");
  ProtoBench c(text);
  c.set("d1", 1, whole(3), Kind::Input, 0);
  c.set("d1", 5, text_value("x"), Kind::Input, 1);
  c.run_ok();
  UT_CHECK(is_text(cells_text(*c.coll(0).find("name")), "string 0 1 2 x"));
  UT_CHECK(c.coll(0).find("prototype")->prototypes().size() == 4);
  c.options.limits.max_ids = 3;
  c.cache.clear();
  UT_CHECK(c.fails(ErrorCode::OpFailed, "proto.entry: more than 3 rows"));
  c.options.limits.max_ids = RunLimits().max_ids;
  text.insert(text.find("  result 901 "), "  node 6 x.self\n    items = 1 items\n");
  text.replace(text.find("before = 1 items"), 16, "before = 6 items");
  c.use(graph_text(text));
  c.set("d1", 5, text_value("x"), Kind::Input, 1);
  UT_CHECK(c.fails(ErrorCode::OpFailed, "before has to have a column \"name\" of string, a column \"prototype\" of "
                                        "prototype, and no others; it has \"name\", \"prototype\", \"self\""));
}

std::string lookup_text(const char *key, const char *value)
{
  return std::string(R"(def d1 root
  out 901 column "found"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "s"
    items = 1 items
  node 3 cell.rows
    before = none
  node 4 column.lookup
    param key ")") + key + "\"\n    param value \"" + value + R"("
    keys = 2 values
    from = 3 items
  result 901 = 4 values
)";
}

void test_lookup()
{
  ProtoBench p(R"(def d1 root
  out 901 column "found"
  out 902 coll "keys"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "s"
    items = 1 items
  node 3 test.prototypes
    count = value
  node 4 column.lookup
    param key "name"
    param value "prototype"
    keys = 2 values
    from = 3 items
  result 901 = 4 values
  result 902 = 1 items
)");
  p.options.tier = RunTier::Strict;
  const Value keys = cell_list({{1, 0, 0, 0, 0, "3"}, {2, 0, 0, 0, 0, "0"}, {3, 0, 0, 0, 0, "3"}});
  p.set("d1", 1, keys);
  p.set("d1", 3, whole(5), Kind::Input, 0);
  p.run_ok();
  UT_CHECK(is_text(bodies_text(p.column(0).cells()), "4 1 4") && p.column(0).cells().prototypes().size() == 2);
  UT_CHECK(p.column(0).rows()->hash() == p.coll(1).ids()->hash());
  p.set("d1", 3, whole(3), Kind::Input, 0);
  UT_CHECK(p.fails(ErrorCode::OpFailed, "of keys has \"3\", which from doesn't have in \"name\""));
  UT_CHECK(p.fails(ErrorCode::OpFailed, "column.lookup: row 0"));

  /* values of another type */
  ProtoBench b(lookup_text("s", "i"));
  b.set("d1", 1, keys);
  b.set("d1", 3, cell_list({{1, 10, 0, 0, 0, "0"}, {2, 20, 0, 0, 0, "3"}, {3, 30, 0, 0, 0, ""}}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "int 20 10 20"));
  b.set("d1", 1, cell_list({}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "int"));
  /* two equal keys are an error also if nobody asks for them */
  b.set("d1", 3, cell_list({{1, 10, 0, 0, 0, "x"}, {2, 20, 0, 0, 0, "y"}, {3, 30, 0, 0, 0, "x"}}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "column.lookup: row 2"));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "has the same \"s\" as row 0: \"x\""));

  b.use(graph_text(lookup_text("i", "s")));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "the column \"i\" has values of the type int, not string"));
  b.use(graph_text(lookup_text("t", "s")));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "from has no column \"t\"; it has "));
  b.use(graph_text(lookup_text("s", "t")));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "from has no column \"t\"; it has "));
  std::string numbers = lookup_text("s", "i");
  numbers.replace(numbers.find("param name \"s\""), 14, "param name \"i\"");
  b.use(graph_text(numbers));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "keys"));
}

/* ---- What the cache and the limits count ---- */

using Values = Vector<Datum, 1>;

Hash128 key(int i)
{
  return ident::derive(ident::tag::TestOnly, "entry", i);
}
int64_t bytes_with(const std::vector<Values> &entries, const std::vector<int> &which)
{
  Cache cache;
  for (const int i : which) {
    cache.insert(table(), key(i), entries[size_t(i)]);
  }
  return cache.bytes();
}

/** A body, a prototype with it, one that has it too and a connector, and a collection and a column with both. */
std::vector<Values> with_one_body()
{
  Elements body;
  for (int i = 0; i < 100; i++) {
    body.items.push_back(Element{document_id(i), {}, uint64_t(i)});
  }
  IdBook book;
  for (int i = 0; i < 100; i++) {
    book.others.append(IdBook::Level{document_id(i), -1});
  }
  book.others.sort([](const IdBook::Level &a, const IdBook::Level &b) { return a.id < b.id ? -1 : b.id < a.id; });
  const Datum content(table(), table().find_type("body"), make_object(std::move(body)), std::move(book), true);
  Vector<Connector, 1> connectors;
  connectors.append(Connector{"a name that needs room of its own", "", Frame()});
  const Datum bare = prototype_datum(kProtoType, Prototype(table(), content, {}));
  const Datum other = prototype_datum(kProtoType, Prototype(table(), content, std::move(connectors)));
  CellsBuilder cells(CellType::Prototype, 3);
  for (const Datum *v : {&bare, &other, &bare}) {
    cells.add_prototype(v->shared_object());
  }
  string why;
  const CellsPtr column = cells.finish(why);
  Rows rows;
  for (int i = 0; i < 3; i++) {
    rows.add(document_id(i), key(i));
  }
  Collection items(std::move(rows));
  items.set("prototype", column);
  const Datum values = prototype_datum(kColumnType, ColumnValues(items.ids(), column));
  std::vector<Values> out(5);
  int i = 0;
  for (const Datum &v : {content, bare, other, prototype_datum(kCollType, std::move(items)), values}) {
    out[size_t(i++)].append(v);
  }
  return out;
}

void test_cache()
{
  std::vector<Values> entries = with_one_body();
  /* the body is in the cache's sum once: with its content alone, with a prototype, and with both */
  const TypeFns &fns = table().type(table().find_type("body"))->fns;
  const int64_t body = fns.bytes(*entries[0][0].object());
  const int64_t twice = bytes_with(entries, {0}) + bytes_with(entries, {1}) - bytes_with(entries, {0, 1});
  UT_CHECK(body > 4000 && twice > body && twice < body + 100);
  /* the collection holds both prototypes, and the column those and the collection's cells */
  UT_CHECK(bytes_with(entries, {3}) + bytes_with(entries, {1}) - bytes_with(entries, {1, 3}) > body);

  /* every way out, one after the other */
  std::vector<int> order = {0, 1, 2, 3, 4};
  do {
    Cache cache;
    for (int i = 0; i < 5; i++) {
      cache.insert(table(), key(i), entries[size_t(i)]);
    }
    for (size_t gone = 0; gone < order.size(); gone++) {
      UT_CHECK(cache.remove(table(), key(order[gone])));
      const std::vector<int> left(order.begin() + int(gone) + 1, order.end());
      UT_CHECK(cache.bytes() == bytes_with(entries, left));
    }
    UT_CHECK(cache.bytes() == 0);
  } while (std::next_permutation(order.begin(), order.end()));

  /* The levels of the body's ids take 2400 bytes. Two prototypes with it have them once, and its own entry again. */
  const int64_t levels = entries[0][0].own_bytes(), both = bytes_with(entries, {1}) + bytes_with(entries, {2});
  UT_CHECK(levels > 2400 && both - bytes_with(entries, {1, 2}) > body + levels);

  /* what litestl gets back, without the body's own entry */
  Cache cache;
  for (int i = 1; i < 5; i++) {
    cache.insert(table(), key(i), entries[size_t(i)]);
  }
  /* the elements are in a std::vector, which litestl doesn't count */
  const int64_t elements = body - int64_t(sizeof(Elements));
  entries.clear();
  Size s;
  s.counted = cache.bytes();
  s.counted -= elements;
  const int64_t before = allocated_bytes();
  cache.clear();
  s.real = before - allocated_bytes();
  UT_CHECK(good_size("prototypes with one body", s));
}

/** One content of @p rows elements in @p count collections. */
ProtoBench one_content(int rows, int count)
{
  std::string outs, nodes, results;
  for (int i = 0; i < count; i++) {
    const std::string out = std::to_string(901 + i), node = std::to_string(11 + i);
    outs += "  out " + out + " coll \"c\"\n";
    nodes += "  node " + node + " proto.entry\n    before = none\n    name = value\n    prototype = 2 prototype\n";
    results += "  result " + out + " = " + node + " items\n";
  }
  ProtoBench b("def d1 root\n" + outs + "  node 1 t.document\n  node 2 proto.make.points\n    content = 1 out\n" +
               "    before = none\n" + nodes + results);
  Value points;
  for (int i = 0; i < rows; i++) {
    points.rows.append(SnapshotRow{document_id(i), {double(i), 0, 0, 0}});
  }
  b.set("d1", 1, points);
  for (int i = 0; i < count; i++) {
    b.set("d1", 11 + i, text_value(std::to_string(i).c_str()), Kind::Input, 1);
  }
  return b;
}

void test_max_bytes()
{
  constexpr int kRows = 5000, kCount = 20;
  ProtoBench b = one_content(kRows, kCount);
  b.run_ok();
  const Prototype &p = prototype_in(*b.coll(0).find("prototype"), 0);
  UT_CHECK(&prototype_in(*b.coll(kCount - 1).find("prototype"), 0) == &p);
  /* the rows of the literal; the points; and the levels of their ids, which the prototype shares with the points */
  const RunStats &stats = b.r.stats;
  const int64_t content = p.content_fns().bytes(*p.content().object()), levels = p.content().own_bytes();
  const int64_t all = stats.given_bytes + stats.result_bytes + stats.renamed_bytes;
  const int64_t large = stats.given_bytes + content + levels;
  /* the rest is the collections with one row each, of about 2,000 bytes */
  UT_CHECK(content > kRows * 40 && all > large && all < large + kCount * 2100);
  for (const bool cached : {true, false}) {
    for (const bool enough : {true, false}) {
      if (!cached) {
        b.cache.clear();
      }
      b.options.limits.max_bytes = enough ? all : all - 1;
      if (enough) {
        b.run_ok();
        UT_CHECK((b.r.stats.op_runs == 0) == cached);
      }
      else {
        UT_CHECK(b.fails(ErrorCode::TooLarge, "the values of the run take too many bytes"));
      }
    }
  }
}

/* ---- Times ---- */

/** The rows of test.prototypes, and @p tables collections with a column more, which share all their other parts. */
ProtoBench tables_of(int count, int tables, bool levels)
{
  std::string outs = "  out 900 coll \"c\"\n", nodes, results = "  result 900 = 1 items\n";
  for (int i = 0; i < tables; i++) {
    const std::string out = std::to_string(901 + i), node = std::to_string(11 + i);
    outs += "  out " + out + " coll \"c\"\n";
    nodes += "  node " + node + " attr.set\n    param name \"n" + node + "\"\n";
    nodes += "    items = 1 items\n    values = 2 values\n";
    results += "  result " + out + " = " + node + " items\n";
  }
  ProtoBench b("def d1 root\n" + outs + "  node 1 test.prototypes\n    count = value\n"
               "  node 2 attr.get\n    param name \"name\"\n    items = 1 items\n" + nodes + results);
  b.set("d1", 1, whole(count), Kind::Input, 0);
  Value with;
  with.type = kBool;
  with.b = levels;
  b.set("d1", 1, with);
  return b;
}

double median(std::vector<double> ms)
{
  std::sort(ms.begin(), ms.end());
  return ms[ms.size() / 2];
}

void print_times()
{
  for (const int count : {100, 1000, 10000}) {
    for (const int kind : {0, 1, 2, 3}) {
      const int tables = kind & 1 ? 10 : 0;
      const bool levels = kind & 2;
      ProtoBench b = tables_of(count, tables, levels);
      std::vector<double> first, again;
      const auto time = [&](std::vector<double> &out) {
        const auto start = std::chrono::steady_clock::now();
        b.run_ok();
        out.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
      };
      for (int round = 0; round < 11; round++) {
        b.cache.clear();
        time(first);
        UT_CHECK(b.r.stats.op_runs > 0);
      }
      for (int round = 0; round < 101; round++) {
        time(again);
        UT_CHECK(b.r.stats.op_runs == 0);
      }
      printf("%5d prototypes%s, %2d more tables: the first run %.3f ms, an unchanged one %.3f ms\n", count,
             levels ? " with levels" : "", tables, median(first), median(again));
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--measure")) {
    print_times();
    return ut_test_end();
  }
  test_make();
  test_refused_types();
  test_sealed();
  test_shared_between_groups();
  test_cells();
  test_filter_and_join();
  test_entries();
  test_lookup();
  test_cache();
  test_max_bytes();
  return ut_test_end();
}
