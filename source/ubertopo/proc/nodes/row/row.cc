/* The type `row`, row.number, row.text and row.seed. All are exact: two copy a value, the third hashes. */

#include "ubertopo/proc/nodes/row/row.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/proc/value/bytes.h"

#include <cstring>

namespace ubertopo::proc {

static const Row &as_row(const Object &v)
{
  return static_cast<const Row &>(v);
}

static void hash_cell(const Cells &cells, int row, Hasher128 &h)
{
  switch (cells.type()) {
  case CellType::Bool:
    h.boolean(cells.boolean(row));
    return;
  case CellType::Int:
    h.i64(cells.whole(row));
    return;
  case CellType::String:
    h.str(cells.text(row));
    return;
  case CellType::Prototype:
    h.h128(prototype_in(cells, row).hash());
    return;
  default:
    for (int i = 0; i < cell_numbers(cells.type()); i++) {
      h.f64_bits(cells.number(row, i));
    }
  }
}

TypeFns row_fns()
{
  TypeFns f;
  f.hash = [](const Object &v, Hasher128 &h) {
    const Row &row = as_row(v);
    h.h128((*row.table().draw_keys())[row.at]);
    for (const Collection::Column &column : row.table().columns()) {
      /* a ref is an id, and no op can read one */
      if (column.cells->type() != CellType::Ref) {
        h.str(view(column.name)).str(cell_type_name(column.cells->type()));
        hash_cell(*column.cells, row.at, h);
      }
    }
  };
  f.ids = [](const Object &, IdList &) {};
  f.rename = [](const Object &, const IdMap &, string &why) {
    why = "a row has no ids to rename";
    return ObjectPtr();
  };
  f.write = [](const Object &, string &) {};
  f.read = [](const ReadContext &, std::string_view, string &why) {
    why = "a row can't be saved";
    return ObjectPtr();
  };
  f.bytes = [](const Object &) { return kBlockBytes + int64_t(sizeof(Row)); };
  return f;
}

constexpr int kRow = 0, kSeed = 1; /* inputs */
constexpr int kName = 0;           /* the parameter */

static void row_number(OpCall &call)
{
  const Row &row = call.object<Row>(kRow);
  if (const Cells *cells = number_column(call, kRow, row.table(), view(call.param(kName).s))) {
    call.give_number(0, cells->as_float(row.at));
  }
}

static void row_text(OpCall &call)
{
  const Row &row = call.object<Row>(kRow);
  if (const Cells *cells = typed_column(call, kRow, row.table(), view(call.param(kName).s), CellType::String)) {
    Value text;
    text.type = kString;
    text.s = make_string(cells->text(row.at));
    call.give(0, std::move(text));
  }
}

static void row_seed(OpCall &call)
{
  const Row &row = call.object<Row>(kRow);
  const Hash128 h = ident::derive(ident::tag::ProcDraw, "row_seed", (*row.table().draw_keys())[row.at],
                                  call.input(kSeed).value().i, view(call.param(kName).s));
  uint64_t bits;
  memcpy(&bits, &h, sizeof(bits));
  Value seed;
  seed.type = kInt;
  seed.i = int64_t(bits >> 1);
  call.give(0, std::move(seed));
}

static bool add(OpTable &table, const char *name, Vector<InputDef> inputs, OutputDef output, OpFn fn, string &why)
{
  OpDef op;
  op.name = name;
  op.inputs = std::move(inputs);
  op.outputs.append(std::move(output));
  op.params.append(ParamDef{"name", kString, true, Value()});
  op.fn = fn;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

bool add_row_ops(OpTable &table, string &why)
{
  if (table.find_type(kCollType) == kNoType || table.find_type(kColumnType) == kNoType) {
    why = "row.number needs the types coll and column in the table first";
    return false;
  }
  TypeDef type;
  type.name = kRowType;
  type.fns = row_fns();
  const TypeId row = table.add_type(std::move(type), why);
  if (row < 0) {
    return false;
  }
  const InputDef from{"row", row, false, Value()}, seed{"seed", kInt, false, Value()};
  return add(table, "row.number", {from}, OutputDef{"value", kFloat}, row_number, why) &&
         add(table, "row.text", {from}, OutputDef{"value", kString}, row_text, why) &&
         add(table, "row.seed", {from, seed}, OutputDef{"seed", kInt}, row_seed, why);
}

} // namespace ubertopo::proc
