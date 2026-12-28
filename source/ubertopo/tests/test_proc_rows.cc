/* A group with an input of the type `row`, which runs once for each row of the table that it gets
 * (docs/plans/2026-12-28-small-site/ops.md): what it gives, what it keeps in the cache, errors, limits, and what is
 * refused before a run. The ops that read a row are in test_proc_row_ops.cc. */

#include "support/row_bench.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr const char *kAllTypes[] = {"float", "int", "bool", "string", "vec3", "frame", "proto", "string"};
constexpr const char *kAllCells[] = {"float", "int", "bool", "string", "vec3", "frame", "prototype", "string"};
constexpr int kAll = int(std::size(kAllTypes));

/* d1: gives a value of each type that a column can hold, the last one from outside. */
DefMaker all_types()
{
  DefMaker d(row_table(), "d1");
  const std::string row = d.in("row"), text = d.in("string");
  const std::string f = d.add("row.number", {{"row", row}, {"name", "f"}});
  const std::string facts = d.add("x.facts", {{"row", row}});
  const std::string at = other_output(facts, "at");
  const std::string from[] = {f,
                              other_output(facts, "whole"),
                              other_output(facts, "flag"),
                              facts,
                              at,
                              d.add("frame.make", {{"at", at}}),
                              d.add("proto.make.body", {{"content", d.add("t.box", {{"a", f}})}}),
                              text};
  for (int i = 0; i < kAll; i++) {
    d.out(kAllTypes[i], from[i]);
  }
  return d;
}

/* ---- What comes out ---- */

/* The outputs 0 to 7 are the columns, 8 is the table, and 9 the table with the first column in it. */
void add_outputs(DefMaker &root, const std::vector<RowEntry> &rows)
{
  const std::string items = add_rows(root, rows);
  const std::vector<std::string> columns = root.group("d1", kAll, {items, text_value("same")});
  for (const std::string &c : columns) {
    root.out("column", c);
  }
  root.out("coll", items);
  root.out("coll", set_column(root, items, "number", columns[0]));
}

void test_outputs()
{
  const DefMaker d1 = all_types();
  DefMaker root(row_table(), "d2");
  add_outputs(root, {{1, 1.5, "a"}, {2, 2.5, "b"}, {3, -3, "c d"}});
  RowBench b({&d1, &root});
  b.run_ok();
  UT_CHECK(is_text(b.cells(0), "float 1.5 2.5 -3"));
  UT_CHECK(is_text(b.cells(1), "int 1 2 -3"));
  UT_CHECK(is_text(b.cells(2), "bool false true false"));
  UT_CHECK(is_text(b.cells(3), "string a b c d"));
  UT_CHECK(is_text(b.cells(4), "vec3 1.5,3,4.5 2.5,5,7.5 -3,-6,-9"));
  UT_CHECK(is_text(b.cells(5), "frame 1.5,3,4.5,1,0,0,0 2.5,5,7.5,1,0,0,0 -3,-6,-9,1,0,0,0"));
  UT_CHECK(is_text(b.cells(6), "prototype 0 1 2"));
  UT_CHECK(is_text(b.cells(7), "string same same same"));
  for (int i = 0; i < kAll; i++) {
    UT_CHECK(b.has_ids_of(i, 8));
  }
  UT_CHECK(is_text(cells_text(*b.coll(9).find("number")), "float 1.5 2.5 -3"));
  /* each row ran once for all outputs */
  UT_CHECK(b.runs("row.number") == 3 && b.runs("x.facts") == 3 && b.runs("t.box") == 3);
}

void test_no_rows()
{
  const DefMaker d1 = all_types();
  DefMaker root(row_table(), "d2");
  add_outputs(root, {});
  RowBench b({&d1, &root});
  b.run_ok();
  for (int i = 0; i < kAll; i++) {
    UT_CHECK(is_text(b.cells(i), kAllCells[i]) && b.has_ids_of(i, 8));
  }
  UT_CHECK(b.coll(9).size() == 0 && b.coll(9).find("number"));
  UT_CHECK(b.runs("row.number") == 0 && b.runs("x.facts") == 0);

  /* An op after the group fails. The message has to name the group's node, with rows and without. */
  const std::vector<RowEntry> tables[] = {{}, {{1, 1}, {2, 2}, {3, 3}}};
  for (const std::vector<RowEntry> &rows : tables) {
    DefMaker wrong(row_table(), "d2");
    const std::string other = add_rows(wrong, {{7, 1}, {8, 1}});
    const std::string column = wrong.group("d1", kAll, {add_rows(wrong, rows), text_value("")})[0];
    wrong.out("coll", set_column(wrong, other, "number", column));
    RowBench w({&d1, &wrong});
    const std::string node = column.substr(0, column.find(' '));
    UT_CHECK(w.fails(ErrorCode::OpFailed, ("is from d2/" + node + " (instance " + node + ")").c_str()));
    UT_CHECK(w.r.error.row.size() == 0);
  }
}

/* ---- Inside other groups ---- */

/* The group itself, a group that passes its row on, and a group that has the table: the ops see the same row. */
void test_depth()
{
  DefMaker d1(row_table(), "d1");
  const std::string row = d1.in("row");
  d1.out("int", d1.add("row.seed", {{"row", row}, {"seed", whole(5)}, {"name", "s"}}));
  d1.out("float", d1.add("row.number", {{"row", row}, {"name", "f"}}));
  DefMaker d2(row_table(), "d2");
  const std::vector<std::string> passed = d2.group("d1", 2, {d2.in("row")});
  d2.out("int", passed[0]);
  d2.out("float", passed[1]);
  DefMaker d3(row_table(), "d3");
  const std::string items = d3.in("coll");
  d3.out("column", d3.group("d2", 2, {items})[0]);
  d3.out("coll", set_column(d3, items, "number", d3.group("d1", 2, {items})[1]));
  DefMaker root(row_table(), "d4");
  const std::string table = add_rows(root, {{1, 0.5}, {2, 7}, {3, 0.5}});
  const std::vector<std::string> inner = root.group("d3", 2, {table});
  root.out("column", root.group("d1", 2, {table})[0]);
  root.out("column", root.group("d2", 2, {table})[0]);
  root.out("column", inner[0]);
  root.out("coll", inner[1]);
  root.out("coll", table);
  root.out("coll", set_column(root, table, "s", inner[0])); /* so the ids are the table's again */
  RowBench b({&d1, &d2, &d3, &root});
  b.run_ok();
  UT_CHECK(b.cells(0) == b.cells(1) && b.cells(1) == b.cells(2));
  UT_CHECK(b.runs("row.seed") == 9 && b.runs("row.number") == 3); /* the depth is part of what the cache looks up */
  for (int i = 0; i < 3; i++) {
    UT_CHECK(b.has_ids_of(i, 4));
  }
  UT_CHECK(is_text(cells_text(*b.coll(3).find("number")), "float 0.5 7 0.5"));
  UT_CHECK(b.coll(3).ids()->hash() == b.coll(4).ids()->hash());
}

/* d1 runs for each row of a table that d2 has, and d2 for each row of another one: @p f of both tables, joined by
 * @p op. The output of the root is a column with the sums. */
std::vector<DefMaker> rows_in_rows(const char *op, const std::vector<RowEntry> &outer, const std::vector<RowEntry> &inner)
{
  std::vector<DefMaker> out;
  DefMaker d1(row_table(), "d1");
  const std::string row = d1.in("row"), more = d1.in("float");
  d1.out("float", d1.add(op, {{"a", d1.add("row.number", {{"row", row}, {"name", "f"}})}, {"b", more}}));
  DefMaker d2(row_table(), "d2");
  const std::string outer_row = d2.in("row"), table = d2.in("coll");
  const std::string f = d2.add("row.number", {{"row", outer_row}, {"name", "f"}});
  d2.out("float", d2.add("x.sum", {{"values", d2.group("d1", 1, {table, f})[0]}}));
  DefMaker root(row_table(), "d3");
  const std::string rows = add_rows(root, outer);
  root.out("column", root.group("d2", 1, {rows, add_rows(root, inner)})[0]);
  root.out("coll", rows);
  out.push_back(d1);
  out.push_back(d2);
  out.push_back(root);
  return out;
}
RowBench bench_of(const std::vector<DefMaker> &defs)
{
  std::vector<const DefMaker *> all;
  for (const DefMaker &d : defs) {
    all.push_back(&d);
  }
  return RowBench(all);
}

void test_rows_in_rows()
{
  RowBench b = bench_of(rows_in_rows("math.add", {{1, 10}, {2, 20}}, {{1, 1}, {2, 2}, {3, 3}}));
  b.run_ok();
  UT_CHECK(is_text(b.cells(0), "float 36 66") && b.has_ids_of(0, 1));
  UT_CHECK(b.runs("math.add") == 6 && b.runs("row.number") == 5);

  RowBench none = bench_of(rows_in_rows("math.add", {{1, 10}, {2, 20}}, {}));
  none.run_ok();
  UT_CHECK(is_text(none.cells(0), "float 0 0"));
}

/* ---- Errors ---- */

void test_errors()
{
  /* the third inner row is divided by the second outer one */
  RowBench b = bench_of(rows_in_rows("math.div", {{1, 4, "store"}, {2, 0, "gate \"n\""}}, {{1, 1}, {2, 2, "x"}}));
  UT_CHECK(b.fails(ErrorCode::NotFinite, "for row 0 (key \"\"), for row 1 (key \"gate \\\"n\\\"\")): output value"));
  UT_CHECK(b.r.error.def == 0 && b.r.error.node == 2);
  const std::string instance = b.r.error.instance.c_str();
  UT_CHECK(instance.find("row") == std::string::npos && instance.substr(instance.size() - 2) == "/2");
  printf("%s\n", b.r.error.describe().c_str());

  /* a table without a column key */
  DefMaker d1(row_table(), "d1");
  const std::string f = d1.add("row.number", {{"row", d1.in("row")}, {"name", "f"}});
  d1.out("float", d1.add("math.div", {{"a", number(1)}, {"b", f}}));
  DefMaker root(row_table(), "d2");
  const std::string rows = remove_column(root, add_rows(root, {{1, 1}, {2, 2}, {3, 0}}), "key");
  root.out("column", root.group("d1", 1, {rows})[0]);
  RowBench plain({&d1, &root});
  UT_CHECK(plain.fails(ErrorCode::NotFinite, ", for row 2): output value"));

  /* the row is right and the op after it says which value was wrong: the message leads into the row's run */
  DefMaker shift(row_table(), "d1");
  const std::string row = shift.in("row"), items = shift.in("coll"), other = shift.in("column");
  const std::string wrong = shift.add("column.math", {{"a", other}, {"number", number(1)}, {"op", "add"}});
  shift.out("float", shift.add("x.sum", {{"values", get_column(shift, set_column(shift, items, "n", wrong), "n")}}));
  shift.out("float", shift.add("row.number", {{"row", row}, {"name", "f"}}));
  DefMaker top(row_table(), "d2");
  const std::string table = add_rows(top, {{1, 1, "a"}, {2, 2, "b"}});
  const std::string more = get_column(top, add_rows(top, {{1, 1}}), "f");
  top.out("column", top.group("d1", 2, {table, table, more})[0]);
  RowBench inside({&shift, &top});
  UT_CHECK(inside.fails(ErrorCode::OpFailed, "for row 0 (key \"a\")): "));
  printf("%s\n", inside.r.error.describe().c_str());
}

/* ---- What runs again ---- */

/* The table goes through x.next, so that each row has a ref to the one after it, and maybe through x.reverse. */
DefMaker changing_root(const std::vector<RowEntry> &rows, bool reversed)
{
  DefMaker root(row_table(), "d2");
  std::string items = root.add("x.next", {{"items", add_rows(root, rows)}});
  if (reversed) {
    items = root.add("x.reverse", {{"items", items}});
  }
  const std::vector<std::string> out = root.group("d1", kAll, {items, text_value("t")});
  root.out("coll", set_column(root, items, "prototype", out[6]));
  root.out("column", out[0]);
  return root;
}
std::map<std::string, Hash128> prototypes_of(const RowBench &b)
{
  std::map<std::string, Hash128> out;
  const Collection &items = b.coll(0);
  for (int i = 0; i < items.size(); i++) {
    out[std::string(items.find("key")->text(i))] = prototype_in(*items.find("prototype"), i).hash();
  }
  return out;
}

void test_changes()
{
  const DefMaker d1 = all_types();
  RowBench b;
  const auto run = [&](const std::vector<RowEntry> &rows, bool reversed = false) {
    const DefMaker root = changing_root(rows, reversed);
    use_defs(b, {&d1, &root});
    b.run_ok();
    return prototypes_of(b);
  };
  const std::vector<RowEntry> rows = {{1, 1, "a"}, {2, 2, "b"}, {3, 3, "c"}, {4, 4, "d"}};
  const std::map<std::string, Hash128> first = run(rows);
  UT_CHECK(b.runs("t.box") == 4 && first.size() == 4);
  run(rows);
  UT_CHECK(b.r.stats.op_runs == 0);

  /* another number in one row */
  std::vector<RowEntry> changed = rows;
  changed[1].f = 7;
  std::map<std::string, Hash128> now = run(changed);
  UT_CHECK(b.runs("t.box") == 1 && b.runs("row.number") == 1);
  UT_CHECK(now["a"] == first.at("a") && now["c"] == first.at("c") && now["d"] == first.at("d"));
  UT_CHECK(!(now["b"] == first.at("b")));

  /* the rows in another order, and one row less: the refs of a row aren't what it is */
  now = run(rows, true);
  UT_CHECK(b.runs("row.number") == 0 && b.runs("t.box") == 0 && now == first);
  UT_CHECK(is_text(b.cells(1), "float 4 3 2 1"));
  now = run({rows[0], rows[2], rows[3]});
  UT_CHECK(b.runs("row.number") == 0 && b.runs("t.box") == 0 && now.size() == 3 && now["c"] == first.at("c"));
  run({rows[0], rows[1], rows[2], rows[3], {5, 5, "e"}});
  UT_CHECK(b.runs("row.number") == 1 && b.runs("t.box") == 1);
}

/* Only what a row needs is worked out: one side of a switch, and none of the outputs that nothing uses. */
void test_only_what_is_needed()
{
  DefMaker d1(row_table(), "d1");
  const std::string row = d1.in("row");
  const std::string f = d1.add("row.number", {{"row", row}, {"name", "f"}});
  const std::string bad = d1.add("math.div", {{"a", number(1)}, {"b", number(0)}});
  const std::string big = other_output(d1.add("x.facts", {{"row", row}}), "flag");
  d1.out("float", d1.add("switch.float", {{"choice", big}, {"no", f}, {"yes", d1.add("math.mul", {{"a", f}, {"b", f}})}}));
  d1.out("float", bad);
  DefMaker root(row_table(), "d2");
  root.out("column", root.group("d1", 2, {add_rows(root, {{1, 1}, {2, 3}, {3, 2}})})[0]);
  RowBench b({&d1, &root});
  b.run_ok();
  UT_CHECK(is_text(b.cells(0), "float 1 9 2") && b.runs("math.mul") == 1 && b.runs("math.div") == 0);
}

void test_cache_sizes()
{
  const std::vector<RowEntry> rows = {{1, 1, "a"}, {2, 2, "b"}, {3, 3, "c"}, {4, 4, "d"}};
  const DefMaker d1 = all_types(), root = changing_root(rows, false);
  RowBench b({&d1, &root});
  b.run_ok();
  const Hash128 want = b.r.outputs[0].content_hash();
  const int64_t bytes = b.cache.bytes(), ops = b.r.stats.op_runs;
  UT_CHECK(ops > 0);
  for (const int64_t limit : {int64_t(0), bytes / 8, bytes / 2, bytes - 1}) {
    RowBench small({&d1, &root});
    small.cache.set_limit(limit);
    for (int i = 0; i < 3; i++) {
      small.run_ok();
      UT_CHECK(small.r.outputs[0].content_hash() == want && small.cache.bytes() <= limit);
      UT_CHECK(limit > 0 || small.r.stats.op_runs == ops);
    }
  }
}

/* The table comes out of the run before, so each run adds the rows' numbers once more. */
void test_feedback_outside()
{
  DefMaker d1(row_table(), "d1");
  const std::string f = d1.add("row.number", {{"row", d1.in("row")}, {"name", "f"}});
  d1.out("float", d1.add("math.add", {{"a", f}, {"b", f}}));
  DefMaker root(row_table(), "d2");
  const std::string read = root.add("feedback.read.coll", {{"initial", add_rows(root, {{1, 1}, {2, 3}})}});
  const std::string pair = other_output(read, "pair");
  const std::string next = set_column(root, read, "f", root.group("d1", 1, {read})[0]);
  root.add("feedback.write.coll", {{"pair", pair}, {"value", next}});
  root.out("coll", next);
  RowBench b({&d1, &root});
  for (const char *want : {"float 2 6", "float 4 12", "float 8 24"}) {
    b.run_ok();
    UT_CHECK(is_text(cells_text(*b.coll(0).find("f")), want));
  }
}

void test_limits()
{
  DefMaker d1(row_table(), "d1");
  d1.out("int", d1.add("row.seed", {{"row", d1.in("row")}, {"seed", whole(1)}, {"name", "s"}}));
  DefMaker root(row_table(), "d2");
  const std::string items = root.add("series", {{"first", whole(0)}, {"count", whole(3000)}});
  root.out("column", root.group("d1", 1, {items})[0]);
  RowBench b({&d1, &root});
  b.options.limits.max_steps = 2900;
  UT_CHECK(b.fails(ErrorCode::TooLarge, "d2/2 (instance 2): the run takes too many steps"));
  UT_CHECK(b.r.stats.op_runs == 1); /* before the rows get memory */
  b.options.limits.max_steps = 20'000;
  b.run_ok();
  std::set<int64_t> seeds;
  for (int i = 0; i < 3000; i++) {
    seeds.insert(b.column(0).shared_cells()->whole(i));
  }
  UT_CHECK(seeds.size() == 3000);
  b.options.limits.max_depth = 0;
  UT_CHECK(b.fails(ErrorCode::TooLarge, "d2/2 (instance 2): groups are nested too deeply"));
}

/* ---- What is refused before the run ---- */

bool refused(const std::string &defs, ErrorCode code, const char *message)
{
  Program program;
  Layout layout;
  Error error;
  const std::string text = graph_text(defs);
  if (read_graph(text, row_table(), Limits(), program, layout, error)) {
    fprintf(stderr, "accepted, but wanted: %s\n%s\n", message, text.c_str());
    return false;
  }
  return is_text(error.describe().c_str(), message) && error.code == code;
}

constexpr const char *kMapped = R"(def d2 root
  in 1 coll "items"
  out 2 column "out"
  node 3 group d1
    101 = in 1
  result 2 = 3 201
)";

void test_refused()
{
  const std::string number = "  node 1 row.number\n    param name \"f\"\n    row = in 101\n";
  UT_CHECK(refused("def d1 group\n  in 101 row \"a\"\n  in 102 row \"b\"\n  out 201 float \"out\"\n" + number +
                       "  result 201 = 1 value\ndef d2 root\n  in 1 coll \"items\"\n  out 2 column \"out\"\n  node 3 group "
                       "d1\n    101 = in 1\n    102 = in 1\n  result 2 = 3 201\n",
                   ErrorCode::WrongType, "d1: interface socket 102 is a second row: a definition can have one"));
  UT_CHECK(refused("def d1 root\n  in 101 row \"a\"\n  out 201 float \"out\"\n" + number + "  result 201 = 1 value\n",
                   ErrorCode::WrongType,
                   "d1: interface socket 101 is a row, which only a group can have as an input"));
  UT_CHECK(refused(std::string("def d1 group\n  in 101 row \"a\"\n  out 201 row \"out\"\n  result 201 = in 101\n") + kMapped,
                   ErrorCode::WrongType, "d1: interface socket 201 is a row, which can't be an output"));

  /* a type that no column can hold, but only if something is linked to it */
  const std::string body = "def d1 group\n  in 101 row \"a\"\n  out 201 body \"out\"\n  out 202 float \"f\"\n" + number +
                           "  node 2 t.box\n    a = 1 value\n  result 201 = 2 out\n  result 202 = 1 value\n";
  UT_CHECK(refused(body + kMapped, ErrorCode::NoConversion,
                   "d2/2: the result is linked to output 201 of node 3, a group that runs once for each row of a table: its "
                   "outputs are columns, and a column can't hold values of the type body"));
  const std::string other = std::string(body) + "def d2 root\n  in 1 coll \"items\"\n  out 2 column \"out\"\n  node 3 group "
                                                "d1\n    101 = in 1\n  result 2 = 3 202\n";
  Program program;
  Layout layout;
  Error error;
  UT_CHECK(read_graph(graph_text(other), row_table(), Limits(), program, layout, error));
  UT_CHECK(view(write_graph(program, row_table(), layout).text) == graph_text(other));

  /* wrong links: a column to a number, a table to an op's row, none, and a row where a table belongs */
  const std::string one = "def d1 group\n  in 101 row \"a\"\n  out 201 float \"out\"\n" + number + "  result 201 = 1 value\n";
  UT_CHECK(refused(one + replaced(kMapped, "column", "float"), ErrorCode::NoConversion,
                   "d2/2: the result is a float and is linked to a column"));
  UT_CHECK(refused("def d1 root\n  in 101 coll \"a\"\n  out 201 float \"out\"\n" + number + "  result 201 = 1 value\n",
                   ErrorCode::NoConversion, "d1/1: input row is a row and is linked to a coll"));
  UT_CHECK(refused(one + replaced(kMapped, "101 = in 1", "101 = none"), ErrorCode::NoneNotAllowed,
                   "d2/3: input 101 needs a value"));
  UT_CHECK(refused("def d1 group\n  in 101 row \"a\"\n  out 201 coll \"out\"\n  node 1 x.next\n    items = in 101\n  result "
                   "201 = 1 items\ndef d2 root\n  in 1 coll \"items\"\n  out 2 column \"out\"\n  node 3 group d1\n    101 = "
                   "in 1\n  result 2 = 3 201\n",
                   ErrorCode::NoConversion, "d1/1: input items is a coll and is linked to a row"));

  /* also a table that comes through another group, for a group that doesn't read its row */
  UT_CHECK(refused("def d1 group\n  in 101 row \"a\"\n  out 201 float \"out\"\n  result 201 = value\ndef d2 group\n  in 1 "
                   "coll \"items\"\n  out 2 column \"out\"\n  node 3 group d1\n    101 = in 1\n  result 2 = 3 201\ndef d3 "
                   "root\n  out 3 column \"out\"\n  node 4 group d2\n    1 = none\n  result 3 = 4 2\n",
                   ErrorCode::NoneNotAllowed, "d3/4: input 1 needs a value"));

  /* a table that depends on the column, though the column's values are all the same */
  UT_CHECK(refused("def d1 group\n  in 101 row \"a\"\n  in 102 float \"b\"\n  out 201 float \"out\"\n  result 201 = in "
                   "102\ndef d2 root\n  in 1 coll \"items\"\n  in 2 float \"b\"\n  out 9 column \"out\"\n  node 3 group "
                   "d1\n    101 = 4 items\n    102 = in 2\n  node 4 attr.set\n    param name \"n\"\n    items = in 1\n    "
                   "values = 3 201\n  result 9 = 3 201\n",
                   ErrorCode::Cycle, "d2/3: a cycle without feedback: 3 needs 4 needs 3"));

  /* feedback, in the group and in a group inside it. A group that isn't run for each row may have it */
  const std::string keeps = "def d1 group\n  in 101 float \"in\"\n  out 201 float \"out\"\n  node 1 feedback.read.float\n    "
                            "initial = in 101\n  node 2 feedback.write.float\n    pair = 1 pair\n    value = 1 value\n  "
                            "result 201 = 1 value\n";
  const std::string calls = "def d2 group\n  in 101 row \"a\"\n  out 201 float \"out\"\n" + number +
                            "  node 2 group d1\n    101 = 1 value\n  result 201 = 2 201\n";
  const std::string of_d2 = replaced(replaced(kMapped, "def d2", "def d3"), "group d1", "group d2");
  UT_CHECK(refused(keeps + calls + of_d2, ErrorCode::FeedbackPair,
                   "d3/3: the group runs once for each row of a table, so nothing in it can have feedback, as d1/1 has"));
  const std::string passes = "def d3 group\n  in 101 row \"a\"\n  out 201 float \"out\"\n  node 1 group d2\n    101 = in "
                             "101\n  result 201 = 1 201\n";
  UT_CHECK(refused(keeps + calls + passes + replaced(replaced(kMapped, "def d2", "def d4"), "group d1", "group d3"),
                   ErrorCode::FeedbackPair,
                   "d4/3: the group runs once for each row of a table, so nothing in it can have feedback, as d1/1 has"));
}

} // namespace

int main()
{
  test_outputs();
  test_no_rows();
  test_depth();
  test_rows_in_rows();
  test_errors();
  test_changes();
  test_only_what_is_needed();
  test_cache_sizes();
  test_feedback_outside();
  test_limits();
  test_refused();
  return ut_test_end();
}
