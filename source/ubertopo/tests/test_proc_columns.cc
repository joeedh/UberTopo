/* proc/nodes: the types, results and errors of column.*, and vec.* (docs/plans/2026-12-23-evaluator-core/
 * collections.md, "Types, results and errors of column.*"). Collections are in test_proc_collections.cc. */

#include "support/proc_collections.h"

#include <limits>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Kind = ValueSlot::Kind;

constexpr int64_t kLeast = std::numeric_limits<int64_t>::min(), kMost = std::numeric_limits<int64_t>::max();

/* One op on columns of the list in node 1, which nodes 2 and 3 get from it. @p b is the column's name, or empty for
 * the number. With @p turned the rows of b come in reverse. */
struct Math : CollBench {
  Math(const char *op, const char *item, const char *a, const char *b, bool turned = false)
  {
    const auto get = [](const char *node, const char *name) {
      return std::string("  node ") + node + " attr.get\n    param name \"" + name + "\"\n    items = 1 items\n";
    };
    const std::string output = std::string(op) == "column.math" ? "values" : "flags";
    std::string text = "def d1 root\n  out 901 column \"out\"\n  node 1 cell.rows\n    before = none\n" + get("2", a);
    text += *b ? get("3", b) : "";
    text += turned ? "  node 4 x.turn\n    items = 3 values\n" : "";
    text += std::string("  node 5 ") + op + "\n    param op " + item + "\n    a = 2 values\n    b = " +
            (!*b ? "none" : turned ? "4 items" : "3 values") + "\n    number = value\n  result 901 = 5 " + output + "\n";
    use(graph_text(text));
  }
  void give(const std::vector<Cell> &cells, double x = 0)
  {
    set("d1", 1, cell_list(cells));
    set("d1", 5, number(x), Kind::Input, 2);
  }
  std::string of(const std::vector<Cell> &cells, double x = 0)
  {
    give(cells, x);
    run_ok();
    return cells_text(column(0).cells());
  }
  bool refuses(const std::vector<Cell> &cells, const char *part, double x = 0)
  {
    give(cells, x);
    return fails(ErrorCode::OpFailed, part);
  }
};

std::string math(const char *item, const char *a, const char *b, const std::vector<Cell> &cells, double x = 0)
{
  const std::string plain = Math("column.math", item, a, b).of(cells, x);
  if (*b) { /* rows are matched by id */
    UT_CHECK(Math("column.math", item, a, b, true).of(cells, x) == plain);
  }
  return plain;
}
std::string compare(const char *item, const char *a, const char *b, const std::vector<Cell> &cells, double x = 0)
{
  const std::string plain = Math("column.compare", item, a, b).of(cells, x);
  if (*b) {
    UT_CHECK(Math("column.compare", item, a, b, true).of(cells, x) == plain);
  }
  return plain;
}

/* i and j are 7 and 2, -7 and 2, 0 and -5; f and g are 0.5 and 4, -3 and 0.25, 8 and 8. */
const std::vector<Cell> kThree = {{1, 7, 2, 0.5, 4, "a"}, {2, -7, 2, -3, 0.25, "b"}, {3, 0, -5, 8, 8, "a"}};

void test_math()
{
  /* both int: int */
  UT_CHECK(is_text(math("add", "i", "j", kThree), "int 9 -5 -5"));
  UT_CHECK(is_text(math("sub", "i", "j", kThree), "int 5 -9 5"));
  UT_CHECK(is_text(math("mul", "i", "j", kThree), "int 14 -14 0"));
  UT_CHECK(is_text(math("min", "i", "j", kThree), "int 2 -7 -5"));
  UT_CHECK(is_text(math("max", "i", "j", kThree), "int 7 2 0"));
  /* but a quotient is always float */
  UT_CHECK(is_text(math("div", "i", "j", kThree), "float 3.5 -3.5 -0"));
  /* one float, or a number: float */
  UT_CHECK(is_text(math("add", "i", "f", kThree), "float 7.5 -10 8"));
  UT_CHECK(is_text(math("sub", "f", "i", kThree), "float -6.5 4 8"));
  UT_CHECK(is_text(math("mul", "f", "g", kThree), "float 2 -0.75 64"));
  UT_CHECK(is_text(math("div", "f", "g", kThree), "float 0.125 -12 1"));
  UT_CHECK(is_text(math("min", "f", "g", kThree), "float 0.5 -3 8"));
  UT_CHECK(is_text(math("max", "f", "g", kThree), "float 4 0.25 8"));
  UT_CHECK(is_text(math("add", "i", "", kThree, 0.25), "float 7.25 -6.75 0.25"));
  UT_CHECK(is_text(math("max", "i", "", kThree, 2), "float 7 2 2"));
  UT_CHECK(is_text(math("min", "i", "", kThree, 2), "float 2 -7 0"));
  UT_CHECK(is_text(math("div", "f", "", kThree, 2), "float 0.25 -1.5 4"));
  /* the number isn't used if b is linked */
  UT_CHECK(is_text(math("div", "f", "g", kThree, 0), "float 0.125 -12 1"));

  /* min and max keep a if both are equal */
  for (const char *item : {"min", "max"}) {
    UT_CHECK(is_text(math(item, "f", "g", {{1, 0, 0, -0.0, 0.0}, {2, 0, 0, 0.0, -0.0}}), "float -0 0"));
  }
  /* to the nearest double, as on a link; the even one of two */
  const int64_t big = (int64_t(1) << 53) + 1;
  UT_CHECK(is_text(math("add", "i", "", {{1, big}, {2, big + 2}}), "float 9007199254740992 9007199254740996"));
}

/* A result beyond 64 bits, against 128-bit arithmetic by hand: the operands are at the ends. */
void test_overflow()
{
  const struct {
    const char *op;
    int64_t a, b;
    const char *result; /* null if it is too large */
  } cases[] = {
      {"add", kMost, 0, "int 9223372036854775807"},
      {"add", kMost, 1, nullptr},
      {"add", kMost - 1, 1, "int 9223372036854775807"},
      {"add", kLeast, -1, nullptr},
      {"add", kLeast, kMost, "int -1"},
      {"sub", kLeast, 1, nullptr},
      {"sub", 0, kLeast, nullptr},
      {"sub", -1, kLeast, "int 9223372036854775807"},
      {"sub", kMost, -1, nullptr},
      {"sub", kLeast, kLeast, "int 0"},
      {"mul", kLeast, -1, nullptr},
      {"mul", -1, kLeast, nullptr},
      {"mul", kLeast, 1, "int -9223372036854775808"},
      {"mul", kMost, -1, "int -9223372036854775807"},
      {"mul", int64_t(1) << 32, int64_t(1) << 31, nullptr},
      {"mul", -(int64_t(1) << 32), int64_t(1) << 31, "int -9223372036854775808"},
      {"mul", int64_t(1) << 31, -(int64_t(1) << 32), "int -9223372036854775808"},
      {"mul", -(int64_t(1) << 32), -(int64_t(1) << 31), nullptr},
      {"mul", kLeast, 0, "int 0"},
      {"mul", 0, kLeast, "int 0"},
      {"mul", 3037000500, 3037000500, nullptr},
      {"mul", 3037000499, 3037000499, "int 9223372030926249001"},
      {"min", kLeast, kMost, "int -9223372036854775808"},
      {"max", kLeast, kMost, "int 9223372036854775807"},
  };
  for (const auto &c : cases) {
    Math m("column.math", c.op, "i", "j");
    const std::vector<Cell> cells = {{1}, {2, c.a, c.b}};
    if (c.result) {
      const std::string got = m.of(cells);
      UT_CHECK(is_text(got, (std::string("int 0") + (c.result + 3)).c_str()));
    }
    else {
      UT_CHECK(m.refuses(cells, "which is beyond 64 bits; input a is from d1/2"));
    }
  }
  Math m("column.math", "add", "i", "j");
  UT_CHECK(m.refuses({{1}, {2, kMost, 1}}, "column.math: row 1 (id "));
  UT_CHECK(m.refuses({{1}, {2, kMost, 1}}, ") is 9223372036854775807 + 1, which is beyond 64 bits"));
}

void test_math_errors()
{
  const char *const zero = ") is divided by 0; input b is from d1/3";
  UT_CHECK(Math("column.math", "div", "f", "g").refuses({{1, 0, 0, 1, 1}, {2, 0, 0, 1, 0}}, zero));
  UT_CHECK(Math("column.math", "div", "f", "g").refuses({{1, 0, 0, 1, 1}, {2, 0, 0, 0, -0.0}}, zero));
  UT_CHECK(Math("column.math", "div", "i", "j").refuses({{1, 1, 1}, {2, 1, 0}}, zero));
  UT_CHECK(Math("column.math", "div", "i", "").refuses({{1, 1}}, "is divided by 0; input number isn't linked", 0));
  UT_CHECK(is_text(math("div", "f", "", {}, 0), "float"));

  UT_CHECK(Math("column.math", "mul", "f", "g").refuses({{1, 0, 0, 1e200, 1e200}}, ") is 1e+200 * 1e+200, which isn't finite; input a is"));
  UT_CHECK(Math("column.math", "add", "f", "").refuses({{1, 0, 0, 1.7e308}}, "which isn't finite", 1.7e308));
  UT_CHECK(Math("column.math", "sub", "f", "g").refuses({{1, 0, 0, -1.7e308, 1.7e308}}, "which isn't finite"));
  UT_CHECK(Math("column.math", "div", "f", "").refuses({{1, 0, 0, 1e300}}, "which isn't finite", 1e-300));

  /* columns without numbers, on either side */
  const struct {
    const char *name, *type;
  } others[] = {{"b", "bool"}, {"s", "string"}, {"color", "string"}, {"v2", "vec2"}, {"v3", "vec3"}, {"v4", "vec4"}};
  for (const char *op : {"column.math", "column.compare"}) {
    const char *item = std::string(op) == "column.math" ? "add" : "less";
    for (const auto &o : others) {
      const std::string wrong = std::string(" is a column of ") + o.type + ", not of int or float; input ";
      UT_CHECK(Math(op, item, o.name, "").refuses(kThree, (std::string(op) + ": a" + wrong + "a is from d1/2").c_str()));
      UT_CHECK(Math(op, item, "i", o.name).refuses(kThree, (std::string(op) + ": b" + wrong + "b is from d1/3").c_str()));
      /* also if there are no rows */
      UT_CHECK(Math(op, item, o.name, "").refuses({}, wrong.c_str()));
    }
  }
}

void test_compare()
{
  UT_CHECK(is_text(compare("less", "i", "j", kThree), "bool false true false"));
  UT_CHECK(is_text(compare("greater", "i", "j", kThree), "bool true false true"));
  UT_CHECK(is_text(compare("equal", "f", "g", kThree), "bool false false true"));
  UT_CHECK(is_text(compare("less", "i", "f", kThree), "bool false true true"));
  UT_CHECK(is_text(compare("less", "i", "", kThree, 0.5), "bool false true true"));
  UT_CHECK(is_text(compare("equal", "f", "g", {{1, 0, 0, -0.0, 0.0}}), "bool true"));
  /* as ints these differ, and as floats they are equal */
  const int64_t big = (int64_t(1) << 53) + 1;
  const std::vector<Cell> close = {{1, big, big - 1, double(big - 1)}};
  UT_CHECK(is_text(compare("equal", "i", "j", close), "bool false"));
  UT_CHECK(is_text(compare("greater", "i", "j", close), "bool true"));
  UT_CHECK(is_text(compare("equal", "i", "f", close), "bool true"));
  UT_CHECK(is_text(compare("equal", "i", "", close, double(big - 1)), "bool true"));
}

/* An op with one input that has values from node 2: column.floor, column.is and column.vec3. */
const char *const kSingles = R"(def d1 root
  out 901 column "floor"
  out 902 column "is"
  out 903 column "vec3"
  node 1 cell.rows
    before = none
  node 2 attr.get
    param name "f"
    items = 1 items
  node 3 attr.get
    param name "i"
    items = 1 items
  node 4 attr.get
    param name "s"
    items = 1 items
  node 5 x.turn
    items = 3 values
  node 6 column.floor
    a = 2 values
  node 7 column.is
    a = 4 values
    text = value
  node 8 column.vec3
    x = 2 values
    y = 5 items
    z = 2 values
  result 901 = 6 values
  result 902 = 7 flags
  result 903 = 8 values
)";

void test_singles()
{
  CollBench b(kSingles);
  Value text;
  text.s = "ab";
  b.set("d1", 7, text, Kind::Input, 1);
  b.set("d1", 1, cell_list({{1, 5, 0, 2.75, 0, "ab"}, {2, 6, 0, -0.25, 0, "abc"}, {3, 7, 0, -3, 0, ""}, {4, 8, 0, 1.2 / 0.4, 0, "AB"}}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "int 2 -1 -3 2")); /* no tolerance */
  UT_CHECK(is_text(cells_text(b.column(1).cells()), "bool true false false false"));
  UT_CHECK(is_text(cells_text(b.column(2).cells()), "vec3 2.75,5,2.75 -0.25,6,-0.25 -3,7,-3 2.9999999999999996,8,2.9999999999999996"));
  b.set("d1", 7, Value(), Kind::Input, 1);
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(1).cells()), "bool false false true false"));

  /* the ends of 64 bits */
  b.set("d1", 1, cell_list({{1, 0, 0, -0x1p63}, {2, 0, 0, 0x1.fffffffffffffp62}}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "int -9223372036854775808 9223372036854774784"));
  for (const double v : {0x1p63, -0x1.0000000000001p63, 1e300}) {
    b.set("d1", 1, cell_list({{1}, {2, 0, 0, v}}));
    UT_CHECK(b.fails(ErrorCode::OpFailed, "column.floor: row 1 (id ") &&
             b.fails(ErrorCode::OpFailed, "which is beyond 64 bits; input a is from d1/2"));
  }
  /* empty columns have a type */
  b.set("d1", 1, cell_list({}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "int") && is_text(cells_text(b.column(1).cells()), "bool") &&
           is_text(cells_text(b.column(2).cells()), "vec3"));

  /* an int column stays as it is */
  CollBench whole(replaced(kSingles, "a = 2 values", "a = 3 values"));
  whole.set("d1", 1, cell_list({{1, kMost}, {2, -4}}));
  whole.run_ok();
  UT_CHECK(is_text(cells_text(whole.column(0).cells()), "int 9223372036854775807 -4"));

  const struct {
    const char *from, *to, *says;
  } wrong[] = {
      {"a = 2 values", "a = 4 values", "column.floor: a is a column of string, not of int or float; input a is from d1/4"},
      {"a = 4 values", "a = 3 values", "column.is: a is a column of int, not of string; input a is from d1/3"},
      {"y = 5 items", "y = 4 values", "column.vec3: y is a column of string, not of int or float; input y is from d1/4"},
      {"z = 2 values", "z = 7 flags", "column.vec3: z is a column of bool, not of int or float; input z is from d1/7"},
  };
  for (const auto &w : wrong) {
    CollBench c(replaced(kSingles, w.from, w.to));
    UT_CHECK(c.fails(ErrorCode::OpFailed, w.says));
  }
}

/* Columns whose rows aren't the same: of other nodes, or some of them. */
void test_other_rows()
{
  const std::string graph = R"(def d1 root
  out 901 column "out"
  node 1 cell.rows
    before = none
  node 2 cell.rows
    before = none
  node 3 attr.get
    param name "i"
    items = 1 items
  node 4 attr.get
    param name "i"
    items = 2 items
  node 5 attr.get
    param name "b"
    items = 1 items
  node 6 filter
    items = 1 items
    flags = 5 values
  node 7 attr.get
    param name "i"
    items = 6 match
  node 8 column.math
    param op add
    a = 3 values
    b = 4 values
    number = value
  result 901 = 8 values
)";
  const std::vector<Cell> cells = {{1, 10, 0, 0, 0, "", true}, {2, 20}, {3, 30, 0, 0, 0, "", true}};
  const struct {
    const char *a, *b, *says;
  } cases[] = {
      {"3 values", "4 values", "column.math: row 0 (id "},
      {"3 values", "4 values", ") of a has no value in b; input b is from d1/4"},
      {"3 values", "7 values", "column.math: row 1 (id "},
      {"3 values", "7 values", ") of a has no value in b; input b is from d1/7"},
      {"7 values", "3 values", "column.math: row 1 (id "},
      {"7 values", "3 values", ") of b isn't in a; input b is from d1/3"},
  };
  for (const auto &c : cases) {
    CollBench b(replaced(replaced(graph, "a = 3 values", std::string("a = ") + c.a), "b = 4 values", std::string("b = ") + c.b));
    b.set("d1", 1, cell_list(cells));
    b.set("d1", 2, cell_list(cells));
    UT_CHECK(b.fails(ErrorCode::OpFailed, c.says));
  }
}

/* The rows that b keeps: one whose next row is gone, one whose next row is there, and the last, which has none. In a
 * group and outside it. */
void test_has_ref()
{
  const std::string graph = R"(def d1 group
  out 901 column "flags"
  out 902 column "next"
  node 1 cell.rows
    before = none
  node 2 x.next
    items = 1 items
  node 3 attr.get
    param name "b"
    items = 2 items
  node 4 filter
    items = 2 items
    flags = 3 values
  node 5 attr.get
    param name "next"
    items = 4 match
  node 6 column.has_ref
    a = 5 values
  result 901 = 6 flags
  result 902 = 5 values
def d2 root
  out 901 column "inside"
  out 902 column "outside"
  node 20 group d1
  node 21 column.has_ref
    a = 20 902
  result 901 = 20 901
  result 902 = 21 flags
)";
  CollBench b(graph);
  b.options.tier = RunTier::Strict;
  b.set("d1", 1, cell_list({{1, 0, 0, 0, 0, "", true}, {2}, {3, 0, 0, 0, 0, "", true}, {4, 0, 0, 0, 0, "", true}}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "bool true true false"));
  UT_CHECK(b.r.outputs[1].hash() == b.r.outputs[0].hash() && b.r.outputs[1].content_hash() == b.r.outputs[0].content_hash());
  b.set("d1", 1, cell_list({}));
  b.run_ok();
  UT_CHECK(is_text(cells_text(b.column(0).cells()), "bool"));

  CollBench wrong(replaced(graph, "a = 5 values", "a = 3 values"));
  UT_CHECK(wrong.fails(ErrorCode::OpFailed, "column.has_ref: a is a column of bool, not of ref; input a is from "));
}

void test_vectors()
{
  CollBench b(R"(def d1 root
  in 801 float "x"
  in 802 float "y"
  in 803 float "z"
  out 901 vec2 "two"
  out 902 vec3 "three"
  out 903 float "x"
  out 904 float "y"
  out 905 float "z"
  node 1 vec.make2
    x = in 801
    y = in 802
  node 2 vec.make3
    x = in 801
    y = in 802
    z = in 803
  node 3 vec.split3
    value = 2 value
  result 901 = 1 value
  result 902 = 2 value
  result 903 = 3 x
  result 904 = 3 y
  result 905 = 3 z
)");
  const double in[] = {1.5, -0.0, -7e300};
  for (int i = 0; i < 3; i++) {
    b.values.inputs[i].f[0] = in[i];
  }
  b.options.tier = RunTier::Strict;
  b.run_ok();
  const auto same = [](double x, double y) { return x == y && std::signbit(x) == std::signbit(y); };
  for (int i = 0; i < 3; i++) {
    UT_CHECK(same(b.r.outputs[1].value().f[i], in[i]) && same(b.r.outputs[2 + i].value().f[0], in[i]));
    UT_CHECK(i == 2 || same(b.r.outputs[0].value().f[i], in[i]));
  }
}

} // namespace

int main()
{
  test_math();
  test_overflow();
  test_math_errors();
  test_compare();
  test_singles();
  test_other_rows();
  test_has_ref();
  test_vectors();
  return ut_test_end();
}
