/* proc/nodes: the ops on collections and random.pick (docs/plans/2026-12-23-evaluator-core/collections.md; tests.md, T5
 * and T8). column.* is in test_proc_columns.cc, and the two value types are in test_proc_coll_types.cc. */

#include "support/proc_collections.h"

#include <algorithm>
#include <cstring>
#include <limits>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

constexpr int64_t kLeast = std::numeric_limits<int64_t>::min(), kMost = std::numeric_limits<int64_t>::max();

Value text(const char *s)
{
  Value v;
  v.type = kString;
  v.s = s;
  return v;
}

/** The values of a column of @p items, with refs as places in @p rows. */
std::string cells_of(const Collection &items, const char *name, const Collection *rows = nullptr)
{
  const Cells *cells = items.find(name);
  return cells ? cells_text(*cells, rows ? rows->ids().get() : nullptr) : "none";
}

std::map<PersistentId, std::string> by_id(const ColumnValues &v)
{
  std::map<PersistentId, std::string> out;
  for (int row = 0; row < v.rows()->size(); row++) {
    out[(*v.rows())[row]] = std::string(v.cells().text(row));
  }
  return out;
}

bool same_ids(const IdArray &a, const IdArray &b)
{
  return a.hash() == b.hash() && a.size() == b.size();
}

/* ---- Ops that make rows ---- */

void test_series()
{
  CollBench b(R"(def d1 root
  out 901 coll "items"
  out 902 coll "others"
  node 1 series
    first = value
    count = value
  node 2 series
    first = value
    count = value
  result 901 = 1 items
  result 902 = 2 items
)");
  const auto give = [&](int64_t node, int64_t first, int64_t count) {
    b.set("d1", node, whole(first), Kind::Input, 0);
    b.set("d1", node, whole(count), Kind::Input, 1);
  };
  give(1, 3, 4);
  give(2, 5, 4);
  b.run_ok();
  UT_CHECK(is_text(names_text(b.coll(0)), "number") && is_text(cells_of(b.coll(0), "number"), "int 3 4 5 6"));
  UT_CHECK(is_text(cells_of(b.coll(1), "number"), "int 5 6 7 8"));
  /* a row is its number: 5 and 6 of both have one draw key each, but the ids are their nodes' own */
  for (int row = 0; row < 2; row++) {
    UT_CHECK((*b.coll(0).draw_keys())[row + 2] == (*b.coll(1).draw_keys())[row]);
    UT_CHECK((*b.coll(0).ids())[row + 2] != (*b.coll(1).ids())[row]);
    UT_CHECK((*b.coll(0).draw_keys())[row] != (*b.coll(0).draw_keys())[row + 1]);
  }
  const IdArrayPtr ids = b.coll(0).ids();
  give(1, 4, 9);
  b.run_ok();
  UT_CHECK((*b.coll(0).ids())[0] == (*ids)[1] && (*b.coll(0).ids())[2] == (*ids)[3]);

  give(1, 3, 0);
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 0 && is_text(cells_of(b.coll(0), "number"), "int"));
  give(1, kMost, 1);
  give(2, kLeast, 2);
  b.run_ok();
  UT_CHECK(is_text(cells_of(b.coll(0), "number"), "int 9223372036854775807"));
  UT_CHECK(is_text(cells_of(b.coll(1), "number"), "int -9223372036854775808 -9223372036854775807"));
  give(1, kMost, 0);
  b.run_ok();

  give(1, 3, -1);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series: the count is -1; input count isn't linked"));
  give(1, kMost, 2);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series: the last number is beyond 64 bits; input first isn't linked"));
  give(1, 0, kMost);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series: more than 16777216 rows"));
  b.options.limits.max_ids = 10;
  give(1, 0, 11);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series: more than 10 rows"));
  give(1, 0, 10);
  b.run_ok();
}

const char *const kEach = R"(def d1 root
  out 901 coll "items"
  out 902 coll "parents"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 x.turn
    items = 2 values
  node 4 series.each
    parents = 1 items
    first = value
    counts = 3 items
  result 901 = 4 items
  result 902 = 1 items
)";

void test_series_each()
{
  CollBench b(kEach);
  b.set("d1", 4, whole(1), Kind::Input, 1);
  b.set("d1", 1, cell_list({{7, 2}, {5, 0}, {6, 3}}));
  b.run_ok();
  UT_CHECK(is_text(names_text(b.coll(0)), "number parent"));
  UT_CHECK(is_text(cells_of(b.coll(0), "parent", &b.coll(1)), "ref 0 0 2 2 2"));
  UT_CHECK(is_text(cells_of(b.coll(0), "number"), "int 1 2 1 2 3"));

  /* A row is its parent and its number, wherever the parent is and whatever comes before it. */
  std::map<std::pair<PersistentId, int64_t>, std::pair<PersistentId, Hash128>> before;
  const auto each = [&](auto &&use) {
    const Collection &c = b.coll(0);
    for (int row = 0; row < c.size(); row++) {
      use(std::pair((*c.find("parent")->refs())[row], c.find("number")->whole(row)),
          std::pair((*c.ids())[row], (*c.draw_keys())[row]));
    }
  };
  each([&](const auto &row, const auto &names) { before[row] = names; });
  UT_CHECK(before.size() == 5);
  b.set("d1", 1, cell_list({{6, 1}, {1, 1}, {7, 4}}));
  b.run_ok();
  int known = 0;
  each([&](const auto &row, const auto &names) {
    const auto old = before.find(row);
    known += old != before.end();
    UT_CHECK(old == before.end() || old->second == names);
  });
  UT_CHECK(known == 3 && b.coll(0).size() == 6);

  /* a wall without bays, and no walls */
  b.set("d1", 1, cell_list({{1, 0}, {2, 0}}));
  b.run_ok();
  UT_CHECK(is_text(cells_of(b.coll(0), "parent"), "ref") && is_text(cells_of(b.coll(0), "number"), "int"));
  b.set("d1", 1, cell_list({}));
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 0 && b.coll(0).columns().size() == 2);

  b.set("d1", 1, cell_list({{1, 2}, {2, -3}}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series.each: row 1 (id ") &&
           b.fails(ErrorCode::OpFailed, ") has the count -3; input counts is from d1/3"));
  b.set("d1", 1, cell_list({{1, kMost}, {2, kMost}}));
  b.set("d1", 4, whole(0), Kind::Input, 1);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series.each: more than 16777216 rows"));
  b.set("d1", 4, whole(kMost - 1), Kind::Input, 1);
  b.set("d1", 1, cell_list({{1, 2}, {2, 3}}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "series.each: row 1 (id ") &&
           b.fails(ErrorCode::OpFailed, ") gets a number beyond 64 bits; input first isn't linked"));

  CollBench other(replaced(kEach, "param name \"i\"", "param name \"f\""));
  UT_CHECK(other.fails(ErrorCode::OpFailed, "series.each: counts is a column of float, not of int; input counts is"));
}

void test_rows()
{
  CollBench b(R"(def d1 root
  out 901 coll "items"
  out 902 cell "list"
  node 1 cell.rows
    before = 2 items
  node 2 cell.add
    before = none
    key = value
    i = value
    j = value
    f = value
    g = value
    s = value
    b = value
    v2 = value
    v3 = value
    v4 = value
  result 901 = 1 items
  result 902 = 2 items
)");
  Value yes;
  yes.b = true;
  const Value entry[] = {whole(4), whole(1), whole(2), number(0.5), number(6), text("x y"), yes};
  for (int i = 0; i < 7; i++) {
    b.set("d1", 2, entry[i], Kind::Input, 1 + i);
  }
  b.set("d1", 2, whole(2)); /* the color */
  b.set("d1", 1, cell_list({{9, -1, 0, 1.5, 2, "", false, 1}, {2}}));
  b.run_ok();
  const Collection &c = b.coll(0);
  UT_CHECK(is_text(names_text(c), "b color f g i j key s v2 v3 v4"));
  UT_CHECK(is_text(cells_of(c, "key"), "int 4 9 2") && is_text(cells_of(c, "i"), "int 1 -1 0"));
  UT_CHECK(is_text(cells_of(c, "color"), "string blue green red") && is_text(cells_of(c, "s"), "string x y  "));
  UT_CHECK(is_text(cells_of(c, "b"), "bool true false false") && is_text(cells_of(c, "f"), "float 0.5 1.5 0"));
  UT_CHECK(is_text(cells_of(c, "v2"), "vec2 0,0 1.5,2.5 0,1"));
  UT_CHECK(is_text(cells_of(c, "v3"), "vec3 0,0,0 2,1,0 0,-1,-2"));
  UT_CHECK(is_text(cells_of(c, "v4"), "vec4 0,0,0,0 1.5,0.5,-0.5,-1.5 0,-1,-2,-3"));

  /* the key names the row: another place and other values keep its id and its draw key */
  const IdArrayPtr ids = c.ids(), draw_keys = c.draw_keys();
  b.set("d1", 1, cell_list({{2, 5}, {3}, {9}}));
  b.run_ok();
  const int from[] = {0, 2, -1, 1};
  for (int row = 0; row < 4; row++) {
    UT_CHECK(from[row] < 0 || ((*b.coll(0).ids())[row] == (*ids)[from[row]] &&
                               (*b.coll(0).draw_keys())[row] == (*draw_keys)[from[row]]));
  }
  b.set("d1", 1, cell_list({{2}, {4}}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "d1/1"));
  CollBench empty("def d1 root\n  out 901 coll \"items\"\n  node 1 cell.rows\n    before = none\n  result 901 = 1 items\n");
  empty.run_ok();
  UT_CHECK(empty.coll(0).size() == 0 && empty.coll(0).columns().size() == 11);
  UT_CHECK(is_text(cells_of(empty.coll(0), "v3"), "vec3"));

  OpTable bare;
  string why;
  UT_CHECK(add_list_rows(bare, kInt, why) < 0 && view(why) == "NAME.rows needs the type coll in the table first");
  UT_CHECK(!add_collection_ops(bare, why) &&
           view(why) == "column.compare needs math.compare and its enum in the table first");
  OpTable full = collection_table();
  UT_CHECK(add_list_rows(full, kInt, why) < 0 && view(why) == "only a list type has an op NAME.rows");
  UT_CHECK(add_list_rows(full, full.find_type("cell"), why) < 0);
}

/* ---- Columns of a collection ---- */

const char *const kAttributes = R"(def d1 root
  out 901 coll "set"
  out 902 column "got"
  out 903 coll "match"
  out 904 coll "rest"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "s"
    items = 1 items
  node 3 x.turn
    items = 2 values
  node 4 attr.set
    param name "new name"
    items = 1 items
    values = 3 items
  node 5 attr.get
    param name "b"
    items = 1 items
  node 6 x.turn
    items = 5 values
  node 7 filter
    items = 4 items
    flags = 6 items
  result 901 = 4 items
  result 902 = 2 values
  result 903 = 7 match
  result 904 = 7 rest
)";

void test_attributes()
{
  CollBench b(kAttributes);
  b.set("d1", 1, cell_list({{1, 0, 0, 0, 0, "a", true}, {2, 0, 0, 0, 0, "b"}, {3, 0, 0, 0, 0, "c", true}, {4, 0, 0, 0, 0, "d"}}));
  b.run_ok();
  UT_CHECK(is_text(names_text(b.coll(0)), "b color f g i j key new name s v2 v3 v4"));
  UT_CHECK(is_text(cells_of(b.coll(0), "new name"), "string a b c d")); /* by id, not by place */
  UT_CHECK(is_text(cells_text(b.column(1).cells()), "string a b c d"));
  UT_CHECK(is_text(cells_of(b.coll(2), "new name"), "string a c") && is_text(cells_of(b.coll(2), "key"), "int 1 3"));
  UT_CHECK(is_text(cells_of(b.coll(3), "new name"), "string b d") && is_text(cells_of(b.coll(3), "v2"), "vec2 0,1 0,1"));
  const Collection &all = b.coll(0);
  for (int row = 0; row < 4; row++) {
    const Collection &side = b.coll(2 + row % 2);
    UT_CHECK((*side.ids())[row / 2] == (*all.ids())[row] && (*side.draw_keys())[row / 2] == (*all.draw_keys())[row]);
  }
  UT_CHECK(same_ids(*b.column(1).rows(), *all.ids()));

  /* no rows on one side, or on both */
  b.set("d1", 1, cell_list({{1}}));
  b.run_ok();
  UT_CHECK(b.coll(2).size() == 0 && b.coll(2).columns().size() == 12 && b.coll(3).size() == 1);
  b.set("d1", 1, cell_list({}));
  b.run_ok();
  UT_CHECK(b.coll(2).size() == 0 && b.coll(3).size() == 0 && b.coll(3).columns().size() == 12);

  /* a column with that name goes, also if it has another type */
  CollBench again(replaced(kAttributes, "\"new name\"", "\"f\""));
  again.set("d1", 1, cell_list({{1, 0, 0, 2, 0, "a"}}));
  again.run_ok();
  UT_CHECK(is_text(names_text(again.coll(0)), "b color f g i j key s v2 v3 v4"));
  UT_CHECK(is_text(cells_of(again.coll(0), "f"), "string a"));

  /* a name that isn't there */
  CollBench wrong(replaced(kAttributes, "param name \"s\"", "param name \"no such\\n\""));
  UT_CHECK(wrong.fails(ErrorCode::OpFailed, "attr.get: items has no column "));
  UT_CHECK(wrong.fails(ErrorCode::OpFailed, "; it has \"b\", \"color\", \"f\", \"g\", \"i\", \"j\", \"key\", \"s\", "
                                            "\"v2\", \"v3\", \"v4\"; input items is from d1/1"));
  CollBench flags(replaced(kAttributes, "flags = 6 items", "flags = 2 values"));
  UT_CHECK(flags.fails(ErrorCode::OpFailed, "filter: flags is a column of string, not of bool; input flags is from d1/2"));
}

/* Columns that know more rows than the collection, or fewer. */
void test_missing_rows()
{
  const std::string graph = R"(def d1 root
  out 901 coll "out"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "b"
    items = 1 items
  node 3 filter
    items = 1 items
    flags = 2 values
  node 4 attr.get
    param name "b"
    items = 3 match
  node 5 attr.set
    param name "x"
    items = 1 items
    values = 4 values
  result 901 = 5 items
)";
  const Value cells = cell_list({{1, 5, 0, 0, 0, "", true}, {2, 6}, {3, 7, 0, 0, 0, "", true}});
  CollBench b(graph);
  b.set("d1", 1, cells);
  UT_CHECK(b.fails(ErrorCode::OpFailed, "attr.set: row 1 (id ") &&
           b.fails(ErrorCode::OpFailed, ") of items has no value in values; input values is from d1/4"));
  /* the other way round, the values of rows that aren't there are ignored */
  CollBench fewer(replaced(graph, "    items = 1 items\n    values = 4 values",
                           "    items = 3 match\n    values = 2 values"));
  fewer.set("d1", 1, cells);
  fewer.run_ok();
  UT_CHECK(is_text(cells_of(fewer.coll(0), "x"), "bool true true") && is_text(cells_of(fewer.coll(0), "i"), "int 5 7"));
  CollBench filtered(replaced(replaced(graph, "node 5 attr.set\n    param name \"x\"", "node 5 filter"),
                              "values = 4 values\n  result 901 = 5 items", "flags = 4 values\n  result 901 = 5 match"));
  filtered.set("d1", 1, cells);
  UT_CHECK(filtered.fails(ErrorCode::OpFailed, "filter: row 1 (id ") &&
           filtered.fails(ErrorCode::OpFailed, ") of items has no value in flags; input flags is from d1/4"));
}

const char *const kJoin = R"(def d1 root
  out 901 coll "joined"
  out 902 coll "from"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 4 x.next
    items = 3 items
  node 5 x.reverse
    items = 1 items
  node 6 attr.join
    param by "parent"
    param prefix "p_"
    items = 4 items
    from = 5 items
  result 901 = 6 items
  result 902 = 5 items
)";

void test_join()
{
  const Value cells = cell_list({{1, 2, 0, 0, 0, "a"}, {2, 0, 0, 0, 0, "b"}, {3, 1, 0, 0, 0, "c"}});
  CollBench b(kJoin);
  b.set("d1", 1, cells);
  b.run_ok();
  UT_CHECK(is_text(names_text(b.coll(0)), "next number p_b p_color p_f p_g p_i p_j p_key p_s p_v2 p_v3 p_v4 parent"));
  UT_CHECK(is_text(cells_of(b.coll(0), "p_s"), "string a a c") && is_text(cells_of(b.coll(0), "p_key"), "int 1 1 3"));
  UT_CHECK(is_text(cells_of(b.coll(0), "parent", &b.coll(1)), "ref 2 2 0"));

  /* only with the walls that have the flag b, which are none */
  const std::string filtered = replaced(replaced(kJoin, "from = 5 items", "from = 7 match"), "  result 901", R"(  node 7 filter
    items = 1 items
    flags = 8 values
  node 8 attr.get
    param name "b"
    items = 1 items
  result 901)");
  const struct {
    std::string graph;
    const char *says;
  } cases[] = {
      {replaced(kJoin, "param by \"parent\"", "param by \"next\""),
       ") names a row that from doesn't have, in \"next\"; input items is from d1/4"},
      {replaced(kJoin, "param by \"parent\"", "param by \"number\""),
       "attr.join: the column \"number\" has values of the type int, not ref; input items is from d1/4"},
      {replaced(kJoin, "param by \"parent\"", "param by \"owner\""),
       "attr.join: items has no column \"owner\"; it has \"next\", \"number\", \"parent\"; input items is from d1/4"},
      {filtered, "attr.join: row 0 (id "},
      {filtered, ") names a row that from doesn't have, in \"parent\"; input items is from d1/4"},
      {replaced(replaced(kJoin, "from = 5 items", "from = 4 items"), "param prefix \"p_\"", "param prefix \"\""),
       "attr.join: items has a column \"next\" already; input items is from d1/4"},
      /* to itself: the last row has no next one */
      {replaced(replaced(kJoin, "from = 5 items", "from = 4 items"), "param by \"parent\"", "param by \"next\""),
       ") has no ref in \"next\"; input items is from d1/4"},
      {replaced(replaced(kJoin, "from = 5 items", "from = 4 items"), "param by \"parent\"", "param by \"next\""),
       "attr.join: row 2 (id "},
  };
  for (const auto &c : cases) {
    CollBench w(c.graph);
    w.set("d1", 1, cells);
    UT_CHECK(w.fails(ErrorCode::OpFailed, c.says));
  }

  /* no rows need no partners */
  b.set("d1", 1, cell_list({{1}, {2}}));
  b.run_ok();
  UT_CHECK(b.coll(0).size() == 0 && is_text(cells_of(b.coll(0), "p_s"), "string"));
}

/* ---- attr.remove ---- */

/* Node 3 removes the names of its parameter, after those that column_name.add gives. */
const char *const kRemove = R"(def d1 root
  out 901 coll "before"
  out 902 coll "after"
  node 1 cell.rows
    before = none
  node 2 column_name.add
    before = none
    name = value
  node 3 attr.remove
    items = 1 items
    before = none
  result 901 = 1 items
  result 902 = 3 items
)";

void test_remove()
{
  const Value cells = cell_list({{1, 2, 0, 0.5, 0, "a"}, {2, 0, 7, 0, 0, "b"}, {3, 1, 0, 0, 0, "c"}});
  const std::vector<const char *> all = {"b", "color", "f", "g", "i", "j", "key", "s", "v2", "v3", "v4"};
  CollBench b(kRemove);
  b.set("d1", 1, cells);
  /* the names in any order; the rows, their order and the other columns stay, and so does the input */
  const auto check = [&](CollBench &c, const std::vector<const char *> &names) {
    c.set("d1", 3, name_list(names), Kind::Param, 0);
    c.run_ok();
    const Collection &before = c.coll(0), &after = c.coll(1);
    UT_CHECK(same_ids(*before.ids(), *after.ids()) && same_ids(*before.draw_keys(), *after.draw_keys()));
    UT_CHECK(before.columns().size() == int(all.size()) && after.columns().size() == int(all.size() - names.size()));
    for (const char *name : all) {
      const bool gone = std::any_of(names.begin(), names.end(), [&](const char *n) { return !strcmp(n, name); });
      UT_CHECK(before.find(name) && after.find(name) == (gone ? nullptr : before.find(name)));
    }
  };
  check(b, {});
  UT_CHECK(b.r.outputs[1].hash() == b.r.outputs[0].hash());
  for (const char *name : all) {
    check(b, {name});
  }
  check(b, {"s", "b", "key"});
  check(b, {"v4", "b"});
  check(b, all);
  UT_CHECK(b.coll(1).size() == 3);

  const auto fails = [&](const std::vector<const char *> &names, const char *says) {
    b.set("d1", 3, name_list(names), Kind::Param, 0);
    UT_CHECK(b.fails(ErrorCode::OpFailed, says));
  };
  fails({"s", "colour"}, "attr.remove: items has no column \"colour\"; it has \"b\", \"color\", \"f\"");
  fails({"colour"}, "input items is from d1/1");
  fails({"s", "S"}, "attr.remove: items has no column \"S\"");
  fails({""}, "attr.remove: items has no column \"\"");
  fails({"s", "i", "s"}, "entries 0 and 2 have the key \"s\"");

  /* the names of the list that is linked come first */
  CollBench c(replaced(kRemove, "items = 1 items\n    before = none", "items = 1 items\n    before = 2 items"));
  c.set("d1", 1, cells);
  c.set("d1", 2, text("s"), Kind::Input, 1);
  c.set("d1", 3, name_list({"i"}), Kind::Param, 0);
  c.run_ok();
  UT_CHECK(is_text(names_text(c.coll(1)), "b color f g j key v2 v3 v4"));
  c.set("d1", 3, name_list({"i", "s"}), Kind::Param, 0);
  UT_CHECK(c.fails(ErrorCode::OpFailed, "entries 0 and 2 have the key \"s\" (the first 1 are those of before); input before is from d1/2"));

  /* set and removed: the same as before. A column can have the empty name, too */
  for (const char *name : {"zebra", "a", ""}) {
    CollBench d(replaced(replaced(kRemove, "items = 1 items\n    before = none", "items = 5 items\n    before = none"), "  result 901",
                         std::string("  node 4 attr.get\n    param name \"i\"\n    items = 1 items\n  node 5 attr.set\n    param name \"") +
                             name + "\"\n    items = 1 items\n    values = 4 values\n  result 901"));
    d.set("d1", 1, cells);
    d.set("d1", 3, name_list({name}), Kind::Param, 0);
    d.run_ok();
    UT_CHECK(d.r.outputs[1].hash() == d.r.outputs[0].hash());
    d.set("d1", 3, name_list({name, name}), Kind::Param, 0);
    UT_CHECK(d.fails(ErrorCode::OpFailed, *name ? "entries 0 and 1 have the key" : "attr.remove: the empty name is there twice"));
  }
}

/* Two series one after the other have the same column names, so the second can only take over the columns of the first
 * without a prefix once those are gone. The same inside a group and outside it. */
void test_remove_and_join()
{
  const std::string graph = R"(def d1 group
  out 901 coll "joined"
  out 902 coll "windows"
  out 903 coll "storeys"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 4 attr.join
    param by "parent"
    param prefix "wall_"
    items = 3 items
    from = 1 items
  node 5 attr.get
    param name "wall_j"
    items = 4 items
  node 6 series.each
    parents = 4 items
    first = value
    counts = 5 values
  node 7 attr.remove
    items = 4 items
    before = none
  node 8 attr.join
    param by "parent"
    param prefix ""
    items = 6 items
    from = 7 items
  result 901 = 8 items
  result 902 = 6 items
  result 903 = 4 items
def d2 root
  out 901 coll "inside"
  out 902 coll "outside"
  out 903 coll "storeys"
  node 20 group d1
  node 21 attr.remove
    items = 20 903
    before = none
  node 22 attr.join
    param by "parent"
    param prefix ""
    items = 20 902
    from = 21 items
  result 901 = 20 901
  result 902 = 22 items
  result 903 = 20 903
)";
  const auto fill = [](CollBench &b) {
    b.set("d1", 1, cell_list({{1, 2, 1, 0, 0, "a"}, {2, 1, 3, 0, 0, "b"}}));
    b.set("d1", 7, name_list({"parent", "number"}), Kind::Param, 0);
    b.set("d2", 21, name_list({"number", "parent"}), Kind::Param, 0);
  };
  CollBench b(graph);
  b.options.tier = RunTier::Strict;
  fill(b);
  b.run_ok();
  UT_CHECK(is_text(cells_of(b.coll(0), "wall_s"), "string a a b b b") && is_text(cells_of(b.coll(0), "number"), "int 0 0 0 1 2"));
  UT_CHECK(is_text(cells_of(b.coll(0), "parent", &b.coll(2)), "ref 0 1 2 2 2"));
  UT_CHECK(b.r.outputs[1].hash() == b.r.outputs[0].hash() && b.r.outputs[1].content_hash() == b.r.outputs[0].content_hash());

  CollBench without(replaced(graph, "    from = 7 items", "    from = 4 items"));
  fill(without);
  UT_CHECK(without.fails(ErrorCode::OpFailed, "attr.join: items has a column \"number\" already"));
}

/* ---- random.pick ---- */

const char *const kPicks = R"(def d1 root
  out 901 column "values"
  out 902 column "other name"
  node 1 series
    first = value
    count = value
  node 2 random.pick
    param name "front"
    items = 1 items
    seed = value
    before = none
  node 3 random.pick
    param name "back"
    items = 1 items
    seed = value
    before = none
  result 901 = 2 values
  result 902 = 3 values
)";

void test_picks()
{
  CollBench b(kPicks);
  constexpr int kRows = 8000;
  const auto rows = [&](int64_t first, int64_t count) {
    b.set("d1", 1, whole(first), Kind::Input, 0);
    b.set("d1", 1, whole(count), Kind::Input, 1);
  };
  const auto seed = [&](int64_t node, int64_t v) { b.set("d1", node, whole(v), Kind::Input, 1); };
  const Value choices = choice_list({{"never", 0}, {"window", 1}, {"not this", 0}, {"door", 3}, {"nor this", 0}});
  rows(0, kRows);
  b.set("d1", 2, choices, Kind::Param, 1);
  b.set("d1", 3, choices, Kind::Param, 1);
  b.run_ok();
  /* every pick is one of two, a quarter of them window: the deviation is 39, and 200 is five times that */
  std::map<std::string, int> counts;
  int same = 0;
  for (int row = 0; row < kRows; row++) {
    const std::string one(b.column(0).cells().text(row));
    counts[one]++;
    same += one == b.column(1).cells().text(row);
  }
  UT_CHECK(counts.size() == 2 && abs(counts["window"] - kRows / 4) < 200 && counts["door"] == kRows - counts["window"]);
  /* another name draws independently: equal in 1/16 + 9/16 */
  UT_CHECK(abs(same - kRows * 10 / 16) < 220);
  const std::map<PersistentId, std::string> first = by_id(b.column(0));

  /* another seed too */
  seed(2, 1);
  b.run_ok();
  const std::map<PersistentId, std::string> seeded = by_id(b.column(0));
  same = 0;
  for (const auto &[id, one] : seeded) {
    same += first.at(id) == one;
  }
  UT_CHECK(seeded.size() == kRows && abs(same - kRows * 10 / 16) < 220);
  seed(2, 0);

  /* other rows leave a row's pick as it is */
  rows(-7, 100);
  b.run_ok();
  int known = 0;
  for (const auto &[id, one] : by_id(b.column(0))) {
    const auto old = first.find(id);
    known += old != first.end();
    UT_CHECK(old == first.end() || old->second == one);
  }
  UT_CHECK(known == 93);

  /* the choices of the list that is linked come first */
  std::string chained = replaced(kPicks, "before = none\n  node 3", "before = 4 items\n  node 3");
  chained = replaced(chained, "  result 901", "  node 4 choice.add\n    before = none\n    item = value\n    weight = value\n  result 901");
  CollBench c(chained);
  c.set("d1", 1, whole(50), Kind::Input, 1);
  c.set("d1", 3, choices, Kind::Param, 1);
  c.set("d1", 4, text("a"), Kind::Input, 1);
  c.set("d1", 4, number(2), Kind::Input, 2);
  c.run_ok();
  for (int row = 0; row < 50; row++) {
    UT_CHECK(c.column(0).cells().text(row) == "a");
  }
  c.set("d1", 2, choice_list({{"b", -1}}), Kind::Param, 1);
  UT_CHECK(c.fails(ErrorCode::OpFailed, "random.pick: choice 1, \"b\", has the negative weight -1; input before is from d1/4"));

  const struct {
    std::vector<std::pair<const char *, double>> choices;
    const char *says;
  } wrong[] = {{{}, "random.pick: there are no choices"},
               {{{"a", 0}, {"b", 0}}, "random.pick: the weights of the choices add up to 0"},
               {{{"a", 1}, {"b", -0.5}}, "random.pick: choice 1, \"b\", has the negative weight -0.5"},
               {{{"a", 1e308}, {"b", 1e308}}, "random.pick: the weights of the choices add up to a number that isn't finite"}};
  for (const auto &w : wrong) {
    b.set("d1", 2, choice_list(w.choices), Kind::Param, 1);
    UT_CHECK(b.fails(ErrorCode::OpFailed, w.says));
  }
  /* also without rows */
  rows(0, 0);
  UT_CHECK(b.fails(ErrorCode::OpFailed, wrong[3].says));
  /* the smallest sum there is: each product rounds to 0 or to the sum itself */
  rows(0, 200);
  b.set("d1", 2, choice_list({{"a", 0}, {"b", 5e-324}, {"c", 0}}), Kind::Param, 1);
  b.run_ok();
  for (int row = 0; row < 200; row++) {
    UT_CHECK(b.column(0).cells().text(row) == "b");
  }
}

/* A group that makes rows of every kind and picks for them, at three depths, and a pick in the root for the same rows
 * after they left the group (tests.md, T8). */
void test_draw_keys()
{
  const std::string graph = R"(def d1 group
  in 801 int "seed"
  out 901 column "picks"
  out 902 coll "items"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 4 attr.join
    param by "parent"
    param prefix "p_"
    items = 3 items
    from = 1 items
  node 5 attr.get
    param name "p_b"
    items = 4 items
  node 6 filter
    items = 4 items
    flags = 5 values
  node 7 random.pick
    param name "kind"
    items = 6 match
    seed = in 801
    before = none
  result 901 = 7 values
  result 902 = 6 match
def d2 group
  in 801 int "seed"
  out 901 column "picks"
  out 902 coll "items"
  node 10 group d1
    801 = in 801
  result 901 = 10 901
  result 902 = 10 902
def d3 group
  in 801 int "seed"
  out 901 column "picks"
  out 902 coll "items"
  node 11 group d2
    801 = in 801
  result 901 = 11 901
  result 902 = 11 902
def d4 root
  in 801 int "seed"
  out 901 column "depth 1"
  out 902 column "depth 2"
  out 903 column "depth 3"
  out 904 column "a second instance"
  out 905 column "in the root"
  out 906 column "in the root, for the rows of depth 3"
  out 907 coll "items"
  node 20 group d1
    801 = in 801
  node 21 group d2
    801 = in 801
  node 22 group d3
    801 = in 801
  node 23 group d1
    801 = in 801
  node 24 random.pick
    param name "kind"
    items = 20 902
    seed = in 801
    before = none
  node 25 random.pick
    param name "kind"
    items = 22 902
    seed = in 801
    before = none
  result 901 = 20 901
  result 902 = 21 901
  result 903 = 22 901
  result 904 = 23 901
  result 905 = 24 values
  result 906 = 25 values
  result 907 = 20 902
)";
  const Value choices = choice_list({{"a", 1}, {"b", 1}, {"c", 1}});
  const Value cells = cell_list({{1, 9, 0, 0, 0, "", true}, {2, 5}, {3, 11, 0, 0, 0, "", true}});
  const auto fill = [&](CollBench &b, const char *root) {
    b.set("d1", 1, cells);
    b.set("d1", 7, choices, Kind::Param, 1);
    if (*root) {
      b.set(root, 24, choices, Kind::Param, 1);
      b.set(root, 25, choices, Kind::Param, 1);
    }
    b.values.inputs[0].i = 12;
  };
  CollBench b(graph);
  fill(b, "d4");
  b.run_ok();
  const std::string picks = cells_text(b.column(0).cells());
  UT_CHECK(b.coll(6).size() == 20 && picks.find('a') != std::string::npos && picks.find('b') != std::string::npos);
  std::set<PersistentId> ids;
  for (int i = 0; i < 6; i++) {
    UT_CHECK(is_text(cells_text(b.column(i).cells()), picks.c_str()));
    if (i < 4) {
      for (const PersistentId &id : b.column(i).rows()->all()) {
        ids.insert(id);
      }
    }
  }
  UT_CHECK(ids.size() == 80); /* but the rows differ */
  UT_CHECK(same_ids(*b.column(0).rows(), *b.coll(6).ids()) && same_ids(*b.column(4).rows(), *b.coll(6).ids()));

  /* the finished graph in one more group */
  std::string wrapped = replaced(graph, "def d4 root", "def d4 group");
  wrapped += R"(def d5 root
  in 801 int "seed"
  out 901 column "depth 1"
  out 902 column "in the group"
  node 30 group d4
    801 = in 801
  result 901 = 30 901
  result 902 = 30 905
)";
  CollBench w(wrapped);
  fill(w, "d4");
  w.run_ok();
  UT_CHECK(is_text(cells_text(w.column(0).cells()), picks.c_str()) && is_text(cells_text(w.column(1).cells()), picks.c_str()));
  UT_CHECK(!same_ids(*w.column(0).rows(), *b.column(0).rows()));
}

/* ---- Leaving a group and entering it again (tests.md, T5) ---- */

/* The group makes openings of walls. They are filtered and joined with the walls inside it; or in the root; or they
 * are filtered in the root and joined in the same instance after they entered it again. */
void test_leave_and_enter()
{
  const std::string graph = R"(def d1 group
  in 801 coll "walls again"
  in 802 coll "openings again"
  out 901 coll "walls"
  out 902 coll "openings"
  out 903 coll "done inside"
  out 904 coll "joined inside"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "i"
    items = 1 items
  node 3 series.each
    parents = 1 items
    first = value
    counts = 2 values
  node 4 attr.get
    param name "number"
    items = 3 items
  node 5 column.compare
    param op less
    a = 4 values
    b = none
    number = value
  node 6 filter
    items = 3 items
    flags = 5 flags
  node 7 attr.join
    param by "parent"
    param prefix "wall_"
    items = 6 match
    from = 1 items
  node 8 attr.join
    param by "parent"
    param prefix "wall_"
    items = in 802
    from = in 801
  result 901 = 1 items
  result 902 = 3 items
  result 903 = 7 items
  result 904 = 8 items
def d2 root
  out 901 coll "inside"
  out 902 coll "outside"
  out 903 coll "both"
  out 904 coll "openings"
  out 905 coll "in another group"
  node 20 group d1
    801 = 20 901
    802 = 23 match
  node 21 attr.get
    param name "number"
    items = 20 902
  node 22 column.compare
    param op less
    a = 21 values
    b = none
    number = value
  node 23 filter
    items = 20 902
    flags = 22 flags
  node 24 attr.join
    param by "parent"
    param prefix "wall_"
    items = 23 match
    from = 20 901
  node 25 group d1
    801 = 20 901
    802 = 23 match
  result 901 = 20 903
  result 902 = 24 items
  result 903 = 20 904
  result 904 = 20 902
  result 905 = 25 904
)";
  CollBench b(graph);
  b.set("d1", 1, cell_list({{1, 3, 0, 0, 0, "a"}, {2, 0, 0, 0, 0, "b"}, {3, 1, 0, 0, 0, "c"}, {4, 4, 0, 0, 0, "d"}}));
  b.set("d1", 5, number(2), Kind::Input, 2);
  b.set("d2", 22, number(2), Kind::Input, 2);
  const auto check = [](const CollBench &b) {
    UT_CHECK(b.coll(3).size() == 8 && is_text(cells_of(b.coll(0), "wall_s"), "string a a c d d"));
    for (int i : {1, 2, 4}) { /* the same levels, and not only the same ids */
      UT_CHECK(b.r.outputs[i].content_hash() == b.r.outputs[0].content_hash());
      UT_CHECK(b.r.outputs[i].hash() == b.r.outputs[0].hash());
    }
  };
  b.run_ok();
  check(b);
  const Hash128 before = b.r.outputs[0].content_hash();
  b.cache.clear();
  b.run_ok();
  check(b);
  UT_CHECK(b.r.outputs[0].content_hash() == before);

  /* and all of it one group deeper */
  CollBench w(replaced(graph, "def d2 root", "def d2 group") + R"(def d3 root
  out 901 coll "inside"
  out 902 coll "outside"
  out 903 coll "both"
  out 904 coll "openings"
  out 905 coll "in another group"
  node 30 group d2
  result 901 = 30 901
  result 902 = 30 902
  result 903 = 30 903
  result 904 = 30 904
  result 905 = 30 905
)");
  w.set("d1", 1, cell_list({{1, 3, 0, 0, 0, "a"}, {2, 0, 0, 0, 0, "b"}, {3, 1, 0, 0, 0, "c"}, {4, 4, 0, 0, 0, "d"}}));
  w.set("d1", 5, number(2), Kind::Input, 2);
  w.set("d2", 22, number(2), Kind::Input, 2);
  w.run_ok();
  check(w);
  UT_CHECK(w.r.outputs[0].content_hash() != before);
}

} // namespace

int main()
{
  test_series();
  test_series_each();
  test_rows();
  test_attributes();
  test_missing_rows();
  test_join();
  test_remove();
  test_remove_and_join();
  test_picks();
  test_draw_keys();
  test_leave_and_enter();
  return ut_test_end();
}
