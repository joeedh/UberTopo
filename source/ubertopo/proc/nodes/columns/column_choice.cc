/* logic, select and column.text. */

#include "ubertopo/proc/nodes/columns/column_choice.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

namespace ubertopo::proc {

/* ---- logic ---- */

static void logic(OpCall &call)
{
  constexpr int kA = 0, kB = 1;
  const Logic kind = Logic(call.param(0).i);
  if (call.given(kB) != (kind != Logic::Not)) {
    const char *what = kind == Logic::Not ? "not has only the operand a, but b is given" :
                       kind == Logic::And ? "and needs the operand b" :
                                            "or needs the operand b";
    return call.fail(op_says(call) + what, call.given(kB) ? kB : -1);
  }
  if (!needs_type(call, kA, CellType::Bool) || (call.given(kB) && !needs_type(call, kB, CellType::Bool))) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(kA);
  const Cells *b = nullptr;
  RowMap map;
  if (call.given(kB)) {
    b = &call.object<ColumnValues>(kB).cells();
    if (!match_column(call, *a.rows(), kA, kB, true, map)) {
      return;
    }
  }
  CellsBuilder flags(CellType::Bool, a.cells().size());
  for (int row = 0; row < a.cells().size(); row++) {
    const bool x = a.cells().boolean(row);
    flags.add_bool(!b ? !x : kind == Logic::And ? x && b->boolean(map[row]) : x || b->boolean(map[row]));
  }
  string why;
  give_column(call, 0, a.rows(), flags.finish(why));
}

/* ---- select ---- */

namespace {

/* What one of the two sides gives. */
struct Side {
  /* Null: the number or the text, for all rows. */
  const Cells *cells = nullptr;
  RowMap map;
  double number = 0;
  std::string_view text;
  CellType type = CellType::Float;

  void add_to(CellsBuilder &out, CellType as, int row) const;
};

} // namespace

void Side::add_to(CellsBuilder &out, CellType as, int row) const
{
  if (!cells) {
    return as == CellType::Float ? out.add_float(number) : out.add_text(text);
  }
  const int at = map[row];
  switch (as) {
  case CellType::Bool:
    return out.add_bool(cells->boolean(at));
  case CellType::Int:
    return out.add_int(cells->whole(at));
  case CellType::Float:
    return out.add_float(cells->as_float(at));
  case CellType::String:
    return out.add_text(cells->text(at));
  case CellType::Ref:
    return out.add_ref((*cells->refs())[at]);
  case CellType::Prototype:
    return out.add_prototype(cells->prototypes()[cells->place(at)]);
  case CellType::Vec2:
  case CellType::Vec3:
  case CellType::Vec4:
  case CellType::Frame: {
    double v[kMaxCellNumbers];
    for (int c = 0; c < cell_numbers(as); c++) {
      v[c] = cells->number(at, c);
    }
    return out.add_vector(v);
  }
  }
}

/* @p column is the side's first input; the number and the text are the two after it. */
static bool take_side(OpCall &call, const IdArray &rows, int column, Side &out)
{
  const int number = column + 1, text = column + 2;
  const int given = int(call.given(column)) + int(call.given(number)) + int(call.given(text));
  if (given != 1) {
    const auto name = [&](int input) { return view(call.op().inputs[input].name); };
    string message = op_says(call);
    append(message, given == 0 ? "one of " : "only one of ");
    append(message, name(column));
    append(message, ", ");
    append(message, name(number));
    append(message, " and ");
    append(message, name(text));
    append(message, given == 0 ? " has to be given" : " can be given");
    call.fail(std::move(message));
    return false;
  }
  if (call.given(number)) {
    out.number = call.number(number);
    out.type = CellType::Float;
    return true;
  }
  if (call.given(text)) {
    out.text = view(call.input(text).value().s);
    out.type = CellType::String;
    return true;
  }
  out.cells = &call.object<ColumnValues>(column).cells();
  out.type = out.cells->type();
  return match_column(call, rows, 0, column, true, out.map);
}

static void select(OpCall &call)
{
  constexpr int kChoice = 0, kNo = 1, kYes = 4;
  if (!needs_type(call, kChoice, CellType::Bool)) {
    return;
  }
  const ColumnValues &choice = call.object<ColumnValues>(kChoice);
  Side no, yes;
  if (!take_side(call, *choice.rows(), kNo, no) || !take_side(call, *choice.rows(), kYes, yes)) {
    return;
  }
  const auto is_number = [](CellType type) { return type == CellType::Int || type == CellType::Float; };
  CellType type = no.type;
  if (no.type != yes.type) {
    if (!is_number(no.type) || !is_number(yes.type)) {
      string message = op_says(call);
      append(message, "no has values of the type ");
      append(message, cell_type_name(no.type));
      append(message, ", and yes of the type ");
      append(message, cell_type_name(yes.type));
      return call.fail(std::move(message));
    }
    type = CellType::Float;
  }
  CellsBuilder values(type, choice.cells().size());
  for (int row = 0; row < choice.cells().size(); row++) {
    (choice.cells().boolean(row) ? yes : no).add_to(values, type, row);
  }
  string why;
  CellsPtr cells = values.finish(why);
  if (!cells) {
    return call.fail(op_says(call) + why); /* the texts are too long together */
  }
  give_column(call, 0, choice.rows(), std::move(cells));
}

/* ---- column.text ---- */

static void column_text(OpCall &call)
{
  const IdArrayPtr &rows = call.object<Collection>(0).ids();
  const std::string_view text = view(call.input(1).value().s);
  CellsBuilder values(CellType::String, rows->size());
  /* a long text for many rows: ask before it is copied */
  if (int64_t(text.size()) * rows->size() > kMaxColumnText) {
    return call.fail(op_says(call) + "the texts of all rows are too long together", 1);
  }
  for (int row = 0; row < rows->size(); row++) {
    values.add_text(text);
  }
  string why;
  CellsPtr cells = values.finish(why);
  if (!cells) {
    return call.fail(op_says(call) + why, 1);
  }
  give_column(call, 0, rows, std::move(cells));
}

/* ---- The table ---- */

static InputDef in(const char *name, TypeId type, bool optional = false)
{
  return InputDef{name, type, optional, Value()};
}

static bool has_column(const OpTable &table, const char *op, string &why)
{
  if (table.find_type(kColumnType) != kNoType) {
    return true;
  }
  why = string(op) + " needs the types coll and column in the table first";
  return false;
}

bool add_logic(OpTable &table, string &why)
{
  if (!has_column(table, "logic", why)) {
    return false;
  }
  TypeDef type;
  type.name = kLogicType;
  type.kind = TypeKind::Enum;
  type.items = Vector<string>{"and", "or", "not"};
  const TypeId kind = table.add_type(std::move(type), why), column = table.find_type(kColumnType);
  if (kind < 0) {
    return false;
  }
  OpDef op;
  op.name = "logic";
  op.inputs = Vector<InputDef>{in("a", column), in("b", column, true)};
  op.outputs.append(OutputDef{"flags", column});
  op.params.append(ParamDef{"kind", kind, true, Value()});
  op.fn = logic;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

bool add_select(OpTable &table, string &why)
{
  if (!has_column(table, "select", why)) {
    return false;
  }
  const TypeId column = table.find_type(kColumnType);
  OpDef op;
  op.name = "select";
  op.inputs = Vector<InputDef>{in("choice", column),          in("no", column, true),   in("no_number", kFloat, true),
                               in("no_text", kString, true),  in("yes", column, true),  in("yes_number", kFloat, true),
                               in("yes_text", kString, true)};
  op.outputs.append(OutputDef{"values", column});
  op.fn = select;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

bool add_column_text(OpTable &table, string &why)
{
  if (!has_column(table, "column.text", why)) {
    return false;
  }
  OpDef op;
  op.name = "column.text";
  op.inputs = Vector<InputDef>{in("rows", table.find_type(kCollType)), in("text", kString)};
  op.outputs.append(OutputDef{"values", table.find_type(kColumnType)});
  op.fn = column_text;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
