/* proc/nodes: logic, select and column.text (docs/plans/2026-12-24-simple-building/ops.md, "Small ops on tables"). */

#include "support/proc_building.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* Four rows with flags for every case of two operands: b is 1 1 0 0, and i is 1 0 1 0. */
const std::vector<Cell> kCells = {{1, 1, 10, 0.5, 5, "a", true, 0},
                                  {2, 0, 20, 1.5, 6, "b", true, 1},
                                  {3, 1, 30, 2.5, 7, "c", false, 2},
                                  {4, 0, 40, 3.5, 8, "d", false, 0}};

/* A root in which node names are short. */
struct Maker : DefMaker {
  std::string rows;
  explicit Maker(const std::vector<Cell> &cells = kCells) : DefMaker(building_table(), "d1")
  {
    rows = add("cell.rows", {{"items", cell_list(cells)}});
  }
  std::string get(const char *name)
  {
    return add("attr.get", {{"items", rows}, {"name", name}});
  }
  /* The column with its rows in reverse: they have to be matched by id. */
  std::string turned(const char *name)
  {
    return add("x.turn", {{"items", get(name)}});
  }
  std::string equals(const char *name, double v)
  {
    return add("column.compare", {{"a", get(name)}, {"op", "equal"}, {"number", number(v)}});
  }
};

/* ---- logic ---- */

std::string logic(const char *kind, bool with_b, bool turned = false)
{
  Maker d;
  std::map<std::string, From> given = {{"a", d.get("b")}, {"kind", kind}};
  if (with_b) {
    const std::string one = d.equals("i", 1);
    given.insert({"b", turned ? d.add("x.turn", {{"items", one}}) : one});
  }
  d.out("column", d.add("logic", given));
  BuildBench b(d);
  if (!b.attempt()) {
    return b.r.error.describe().c_str();
  }
  return cells_text(b.column(0).cells());
}

bool has(const std::string &text, const char *part)
{
  if (text.find(part) == std::string::npos) {
    fprintf(stderr, "  got:    %s\n  wanted: %s\n", text.c_str(), part);
    return false;
  }
  return true;
}

void test_logic()
{
  for (const bool turned : {false, true}) {
    UT_CHECK(is_text(logic("and", true, turned), "bool true false false false"));
    UT_CHECK(is_text(logic("or", true, turned), "bool true true true false"));
  }
  UT_CHECK(is_text(logic("not", false), "bool false false true true"));
  UT_CHECK(has(logic("and", false), "logic: and needs the operand b"));
  UT_CHECK(has(logic("or", false), "logic: or needs the operand b"));
  UT_CHECK(has(logic("not", true), "logic: not has only the operand a, but b is given"));

  Maker wrong;
  wrong.out("column", wrong.add("logic", {{"a", wrong.get("i")}, {"kind", "not"}}));
  UT_CHECK(BuildBench(wrong).fails(ErrorCode::OpFailed, "logic: a is a column of int, not of bool"));
  Maker wrong_b;
  wrong_b.out("column", wrong_b.add("logic", {{"a", wrong_b.get("b")}, {"b", wrong_b.get("s")}, {"kind", "or"}}));
  UT_CHECK(BuildBench(wrong_b).fails(ErrorCode::OpFailed, "logic: b is a column of string, not of bool"));

  /* a row that only one of them has */
  for (const bool fewer : {false, true}) {
    Maker d;
    const std::string some = d.add("filter", {{"items", d.rows}, {"flags", d.get("b")}});
    const std::string part = d.add("attr.get", {{"items", some}, {"name", "b"}}), all = d.get("b");
    d.out("column", d.add("logic", {{"a", fewer ? all : part}, {"b", fewer ? part : all}, {"kind", "and"}}));
    UT_CHECK(BuildBench(d).fails(ErrorCode::OpFailed, fewer ? "of a has no value in b" : "of b isn't in a"));
  }
  Maker none({});
  none.out("column", none.add("logic", {{"a", none.get("b")}, {"kind", "not"}}));
  BuildBench b(none);
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "bool"));
}

/* ---- select ---- */

using Given = std::map<std::string, From>;

/* With the flags of the column b as the choice: the rows 1 and 2 take yes. */
std::string choose(Maker &d, Given given)
{
  given.insert({"choice", d.get("b")});
  d.out("column", d.add("select", given));
  BuildBench b(d);
  if (!b.attempt()) {
    return b.r.error.describe().c_str();
  }
  return cells_text(b.column(0).cells());
}

void test_select()
{
  const struct {
    const char *no, *yes, *want;
  } columns[] = {{"i", "j", "int 10 20 1 0"},
                 {"f", "g", "float 5 6 2.5 3.5"},
                 {"i", "f", "float 0.5 1.5 1 0"},
                 {"f", "i", "float 1 0 2.5 3.5"},
                 {"s", "color", "string red green c d"},
                 {"v2", "v2", "vec2 0.5,1.5 1.5,2.5 2.5,3.5 3.5,4.5"},
                 {"v3", "v3", "vec3 5,4,3 6,5,4 7,6,5 8,7,6"}};
  for (const auto &c : columns) {
    Maker plain, turned;
    UT_CHECK(is_text(choose(plain, {{"no", plain.get(c.no)}, {"yes", plain.get(c.yes)}}), c.want));
    UT_CHECK(is_text(choose(turned, {{"no", turned.turned(c.no)}, {"yes", turned.turned(c.yes)}}), c.want));
  }
  Maker flags;
  UT_CHECK(is_text(choose(flags, {{"no", flags.get("b")}, {"yes", flags.equals("i", 1)}}),
                   "bool true false false false"));

  /* numbers and texts for all rows */
  Maker a, b, c, e, f;
  UT_CHECK(is_text(choose(a, {{"no_text", text_value("window")}, {"yes_text", text_value("door")}}),
                   "string door door window window"));
  UT_CHECK(is_text(choose(b, {{"no", b.get("s")}, {"yes_text", text_value("")}}), "string   c d"));
  UT_CHECK(is_text(choose(c, {{"no_number", number(0)}, {"yes", c.get("i")}}), "float 1 0 0 0"));
  UT_CHECK(is_text(choose(e, {{"no_number", number(2)}, {"yes_number", number(-1)}}), "float -1 -1 2 2"));
  Maker none({});
  UT_CHECK(is_text(choose(none, {{"no_number", number(2)}, {"yes_number", number(1)}}), "float"));

  /* refs, frames and prototypes */
  Maker r;
  const std::string next = r.add("x.next", {{"items", r.rows}}), self = r.add("x.self", {{"items", r.rows}});
  const std::string to_next = r.add("attr.get", {{"items", next}, {"name", "next"}});
  const std::string to_self = r.add("attr.get", {{"items", self}, {"name", "self"}});
  const std::string frames = r.add("column.frame", {{"at", r.get("v3")}});
  const std::string flat = r.add("column.frame", {{"at", r.get("v3")}, {"z_axis", [] {
                                                    Value v;
                                                    v.type = kVec3;
                                                    v.f[1] = 1;
                                                    return v;
                                                  }()}});
  r.out("column", r.add("select", {{"choice", r.get("b")}, {"no", to_next}, {"yes", to_self}}));
  r.out("column", r.add("select", {{"choice", r.get("b")}, {"no", frames}, {"yes", flat}}));
  const std::string protos = r.add("test.prototypes", {{"count", whole(3)}});
  const std::string name = r.add("attr.get", {{"items", protos}, {"name", "name"}});
  const std::string proto = r.add("attr.get", {{"items", protos}, {"name", "prototype"}});
  const std::string middle = r.add("column.is", {{"a", name}, {"text", text_value("1")}});
  r.out("column", r.add("select", {{"choice", middle}, {"no", proto}, {"yes", proto}}));
  r.out("column", proto);
  r.out("coll", r.rows);
  BuildBench bench(r);
  bench.run_ok();
  UT_CHECK(is_text(cells_text(bench.column(0).cells(), bench.coll(4).ids().get()), "ref 0 1 3 -"));
  UT_CHECK(is_text(cells_text(bench.column(1).cells()),
                   "frame 5,4,3,1,-1,0,0 6,5,4,1,-1,0,0 7,6,5,1,0,0,0 8,7,6,1,0,0,0"));
  UT_CHECK(is_text(cells_text(bench.column(2).cells()), "prototype 0 1 2"));
  UT_CHECK(bench.r.outputs[2].content_hash() == bench.r.outputs[3].content_hash());

  /* what it refuses */
  Maker g, h, i, j, k;
  UT_CHECK(has(choose(g, {{"yes_number", number(1)}}), "select: one of no, no_number and no_text has to be given"));
  UT_CHECK(has(choose(h, {{"no", h.get("s")}, {"yes", h.get("s")}, {"yes_text", text_value("x")}}),
               "select: only one of yes, yes_number and yes_text can be given"));
  UT_CHECK(has(choose(i, {{"no", i.get("s")}, {"yes_number", number(1)}}),
               "select: no has values of the type string, and yes of the type float"));
  UT_CHECK(has(choose(j, {{"no", j.get("v2")}, {"yes", j.get("v3")}}),
               "select: no has values of the type vec2, and yes of the type vec3"));
  k.out("column", k.add("select", {{"choice", k.get("i")}, {"no_number", number(1)}, {"yes_number", number(2)}}));
  UT_CHECK(BuildBench(k).fails(ErrorCode::OpFailed, "select: choice is a column of int, not of bool"));
  const std::string some = f.add("filter", {{"items", f.rows}, {"flags", f.get("b")}});
  const std::string part = f.add("attr.get", {{"items", some}, {"name", "s"}});
  UT_CHECK(has(choose(f, {{"no", part}, {"yes_text", text_value("x")}}), "of choice has no value in no"));
}

/* ---- column.text ---- */

void test_text()
{
  Maker d;
  d.out("column", d.add("column.text", {{"rows", d.rows}, {"text", text_value("brick")}}));
  d.out("coll", d.rows);
  BuildBench b(d);
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "string brick brick brick brick"));
  UT_CHECK(b.column(0).rows().get() == b.coll(1).ids().get());
  Maker none({});
  none.out("column", none.add("column.text", {{"rows", none.rows}, {"text", text_value("brick")}}));
  BuildBench e(none);
  e.run_ok();
  UT_CHECK(is_text(cells_text(e.column(0).cells()), "string"));

  /* more bytes than a column may have, which it says before it copies any */
  Maker many;
  const std::string rows = many.add("series", {{"first", whole(0)}, {"count", whole(300000)}});
  many.out("column", many.add("column.text", {{"rows", rows}, {"text", text_value(std::string(1000, 'x').c_str())}}));
  UT_CHECK(BuildBench(many).fails(ErrorCode::OpFailed, "column.text: the texts of all rows are too long together"));
}

/* ---- Two depths, and a table without the ops ---- */

void test_depths()
{
  Maker d;
  const std::string flags = d.add("logic", {{"a", d.get("b")}, {"b", d.equals("i", 1)}, {"kind", "or"}});
  const std::string kinds =
      d.add("select", {{"choice", flags}, {"no", d.get("s")}, {"yes_text", text_value("yes")}});
  d.out("coll", d.add("attr.set", {{"items", d.rows}, {"name", "kind"}, {"values", kinds}}));
  BuildBench b;
  use_two_depths(b, d, {"coll"});
  b.run_ok();
  UT_CHECK(is_text(cells_text(*b.coll(0).find("kind")), "string yes yes yes d"));
  UT_CHECK(same_but_ids(b.coll(0), b.coll(1)));
}

void test_table()
{
  OpTable bare;
  string why;
  UT_CHECK(!add_logic(bare, why) && view(why) == "logic needs the types coll and column in the table first");
  UT_CHECK(!add_select(bare, why) && view(why) == "select needs the types coll and column in the table first");
  UT_CHECK(!add_column_text(bare, why) &&
           view(why) == "column.text needs the types coll and column in the table first");
  UT_CHECK(!add_layout_grid(bare, why) && view(why) == "layout.grid needs the type coll in the table first");
  /* nothing else brings them in */
  for (const char *name : {"logic", "select", "column.text", "layout.grid"}) {
    UT_CHECK(prototype_table().find_op(name) < 0 && building_table().find_op(name) >= 0);
    UT_CHECK(building_table().op(building_table().find_op(name))->tier == OpTier::Exact);
  }
}

} // namespace

int main()
{
  test_logic();
  test_select();
  test_text();
  test_depths();
  test_table();
  return ut_test_end();
}
