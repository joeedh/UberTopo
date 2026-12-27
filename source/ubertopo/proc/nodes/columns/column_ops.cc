/* column.math, column.floor, column.vec3, column.compare and column.is (docs/plans/2026-12-23-evaluator-core/
 * collections.md, "Types, results and errors of column.*"), and column.has_ref. All are exact: integers, comparisons,
 * and on doubles one + - * / each, std::floor, and the conversion from 64 bits, which rounds to nearest. */

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/columns/compare.h"

#include <cmath>
#include <limits>

namespace ubertopo::proc {

constexpr int64_t kLeast = std::numeric_limits<int64_t>::min();
constexpr int64_t kMost = std::numeric_limits<int64_t>::max();

/* Inputs of column.math and column.compare. */
constexpr int kA = 0, kB = 1, kNumber = 2;

/* The second operand of a row: a value of column b, or the number. */
struct Second {
  const Cells *cells = nullptr;
  RowMap map;
  double number = 0;

  double at(int row) const
  {
    return cells ? cells->as_float(map[row]) : number;
  }
};

/* Checks the types of a and b, and matches their rows. @p ints is whether both are columns of ints. */
static bool take_operands(OpCall &call, Second &second, bool &ints)
{
  if (!needs_numbers(call, kA) || (call.given(kB) && !needs_numbers(call, kB))) {
    return false;
  }
  const ColumnValues &a = call.object<ColumnValues>(kA);
  if (!call.given(kB)) {
    second.number = call.number(kNumber);
    ints = false;
    return true;
  }
  second.cells = &call.object<ColumnValues>(kB).cells();
  ints = a.cells().type() == CellType::Int && second.cells->type() == CellType::Int;
  return match_column(call, *a.rows(), kA, kB, true, second.map);
}

/* ---- column.math ---- */

/* False if the result is beyond 64 bits. */
static bool calculate(MathOp op, int64_t a, int64_t b, int64_t &out)
{
  switch (op) {
  case MathOp::Add:
    if (b > 0 ? a > kMost - b : a < kLeast - b) {
      return false;
    }
    out = a + b;
    return true;
  case MathOp::Sub:
    if (b < 0 ? a > kMost + b : a < kLeast + b) {
      return false;
    }
    out = a - b;
    return true;
  case MathOp::Mul:
    if (b == -1 ? a == kLeast : b > 0 ? a > kMost / b || a < kLeast / b : b < 0 && (a < kMost / b || a > kLeast / b)) {
      return false;
    }
    out = a * b;
    return true;
  case MathOp::Min:
    out = b < a ? b : a;
    return true;
  case MathOp::Max:
    out = b > a ? b : a;
    return true;
  case MathOp::Div:
    break; /* always on floats */
  }
  return false;
}

/* Equal numbers give a, so that it is decided whether the result is 0 or -0. */
static double calculate(MathOp op, double a, double b)
{
  switch (op) {
  case MathOp::Add:
    return a + b;
  case MathOp::Sub:
    return a - b;
  case MathOp::Mul:
    return a * b;
  case MathOp::Div:
    return a / b;
  case MathOp::Min:
    return b < a ? b : a;
  case MathOp::Max:
    return b > a ? b : a;
  }
  return 0;
}

static string expression(MathOp op, string a, string b)
{
  constexpr const char *kBetween[] = {" + ", " - ", " * ", " / "};
  if (op < MathOp::Min) {
    return a + kBetween[int(op)] + b;
  }
  return string(op == MathOp::Min ? "min(" : "max(") + a + ", " + b + ")";
}
static string decimal(int64_t v)
{
  string out;
  append_int(out, v);
  return out;
}
static string decimal(double v)
{
  string out;
  append_float(out, v);
  return out;
}

static void column_math(OpCall &call)
{
  const MathOp op = MathOp(call.param(0).i);
  Second second;
  bool ints = false;
  if (!take_operands(call, second, ints)) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(kA);
  const Cells &cells = a.cells();
  ints = ints && op != MathOp::Div;
  CellsBuilder values(ints ? CellType::Int : CellType::Float, cells.size());
  for (int row = 0; row < cells.size(); row++) {
    if (ints) {
      const int64_t x = cells.whole(row), y = second.cells->whole(second.map[row]);
      int64_t v = 0;
      if (!calculate(op, x, y, v)) {
        return fail_row(call, *a.rows(), row, view(string("is ") + expression(op, decimal(x), decimal(y)) +
                                                    ", which is beyond 64 bits"), kA);
      }
      values.add_int(v);
      continue;
    }
    const double x = cells.as_float(row), y = second.at(row);
    if (op == MathOp::Div && y == 0) {
      return fail_row(call, *a.rows(), row, "is divided by 0", second.cells ? kB : kNumber);
    }
    const double v = calculate(op, x, y);
    if (!std::isfinite(v)) {
      return fail_row(call, *a.rows(), row,
                      view(string("is ") + expression(op, decimal(x), decimal(y)) + ", which isn't finite"), kA);
    }
    values.add_float(v);
  }
  string why;
  give_column(call, 0, a.rows(), values.finish(why));
}

/* ---- The others ---- */

static void column_floor(OpCall &call)
{
  if (!needs_numbers(call, 0)) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(0);
  const Cells &cells = a.cells();
  if (cells.type() == CellType::Int) {
    return call.give(0, call.input(0).shared_object());
  }
  CellsBuilder values(CellType::Int, cells.size());
  for (int row = 0; row < cells.size(); row++) {
    const double v = std::floor(cells.number(row));
    if (!(v >= -0x1p63 && v < 0x1p63)) {
      return fail_row(call, *a.rows(), row, view(string("is ") + decimal(cells.number(row)) + ", which is beyond 64 bits"), 0);
    }
    values.add_int(int64_t(v));
  }
  string why;
  give_column(call, 0, a.rows(), values.finish(why));
}

static void column_vec3(OpCall &call)
{
  const Cells *cells[3] = {};
  RowMap maps[3];
  for (int c = 0; c < 3; c++) {
    if (!needs_numbers(call, c)) {
      return;
    }
    cells[c] = &call.object<ColumnValues>(c).cells();
  }
  const IdArrayPtr &rows = call.object<ColumnValues>(0).rows();
  maps[0].same = true;
  if (!match_column(call, *rows, 0, 1, true, maps[1]) || !match_column(call, *rows, 0, 2, true, maps[2])) {
    return;
  }
  CellsBuilder values(CellType::Vec3, rows->size());
  for (int row = 0; row < rows->size(); row++) {
    double v[3];
    for (int c = 0; c < 3; c++) {
      v[c] = cells[c]->as_float(maps[c][row]);
    }
    values.add_vector(v);
  }
  string why;
  give_column(call, 0, rows, values.finish(why));
}

template <typename T> static bool holds(Compare op, T a, T b)
{
  return op == Compare::Less ? a < b : op == Compare::Equal ? a == b : a > b;
}

static void column_compare(OpCall &call)
{
  const Compare op = Compare(call.param(0).i);
  Second second;
  bool ints = false;
  if (!take_operands(call, second, ints)) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(kA);
  const Cells &cells = a.cells();
  CellsBuilder flags(CellType::Bool, cells.size());
  for (int row = 0; row < cells.size(); row++) {
    flags.add_bool(ints ? holds(op, cells.whole(row), second.cells->whole(second.map[row])) :
                          holds(op, cells.as_float(row), second.at(row)));
  }
  string why;
  give_column(call, 0, a.rows(), flags.finish(why));
}

static void column_is(OpCall &call)
{
  if (!needs_type(call, 0, CellType::String)) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(0);
  const std::string_view text = view(call.input(1).value().s);
  CellsBuilder flags(CellType::Bool, a.cells().size());
  for (int row = 0; row < a.cells().size(); row++) {
    flags.add_bool(a.cells().text(row) == text);
  }
  string why;
  give_column(call, 0, a.rows(), flags.finish(why));
}

/* It doesn't look for the row that a ref names. */
static void column_has_ref(OpCall &call)
{
  if (!needs_type(call, 0, CellType::Ref)) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(0);
  CellsBuilder flags(CellType::Bool, a.cells().size());
  for (const PersistentId &id : a.cells().refs()->all()) {
    flags.add_bool(!(id == ident::kNoId));
  }
  string why;
  give_column(call, 0, a.rows(), flags.finish(why));
}

/* ---- The table ---- */

bool add_column_ops(OpTable &table, string &why)
{
  const TypeId column = table.find_type(kColumnType), compare = table.find_type(kCompareType);
  if (compare == kNoType) {
    why = "column.compare needs math.compare and its enum in the table first";
    return false;
  }
  TypeDef type;
  type.name = kMathType;
  type.kind = TypeKind::Enum;
  type.items = Vector<string>{"add", "sub", "mul", "div", "min", "max"};
  const TypeId math = table.add_type(std::move(type), why);
  if (math < 0) {
    return false;
  }
  auto add = [&](const char *name, Vector<InputDef> inputs, const char *output, TypeId op_type, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs.append(OutputDef{output, column});
    if (op_type != kNoType) {
      op.params.append(ParamDef{"op", op_type, true, Value()});
    }
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  auto in = [](const char *name, TypeId input, bool optional = false) { return InputDef{name, input, optional, Value()}; };
  return add("column.math", {in("a", column), in("b", column, true), in("number", kFloat)}, "values", math, column_math) &&
         add("column.floor", {in("a", column)}, "values", kNoType, column_floor) &&
         add("column.vec3", {in("x", column), in("y", column), in("z", column)}, "values", kNoType, column_vec3) &&
         add("column.compare", {in("a", column), in("b", column, true), in("number", kFloat)}, "flags", compare,
             column_compare) &&
         add("column.is", {in("a", column), in("text", kString)}, "flags", kNoType, column_is) &&
         add("column.has_ref", {in("a", column)}, "flags", kNoType, column_has_ref);
}

} // namespace ubertopo::proc
