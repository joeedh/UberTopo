/* body.set_columns: numbers that a graph gives to the faces of a body
 * (docs/plans/2026-12-24-barriers-and-power-lines/ops.md). */

#include "ubertopo/shape/sweep/sweep_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape_maker.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;

/* The column's name, for the start of a message. */
static string column_says(const OpCall &call, std::string_view name)
{
  string out = op_says(call) + "the column ";
  append_excerpt(out, name);
  return out;
}

/* Puts a column of the table into the parts. @p row_of has the table's row of each face, or -1. */
static bool set_column(OpCall &call, int input, std::string_view name, const Vector<int, 1> &row_of, BodyParts &parts)
{
  const Collection &table = call.object<Collection>(input);
  const Cells *cells = table.find(name);
  if (name.size() == 0) {
    call.fail(op_says(call) + "a column has an empty name");
    return false;
  }
  if (!cells) {
    fail_no_column(call, input, name);
    return false;
  }
  const CellType type = cells->type();
  if (type != CellType::Bool && type != CellType::Int && type != CellType::Float) {
    string message = column_says(call, name);
    append(message, " has values of the type ");
    append(message, cell_type_name(type));
    append(message, ", but a body only takes bool, int and float");
    call.fail(std::move(message), input);
    return false;
  }
  BodyParts::Column *old = nullptr;
  for (BodyParts::Column &column : parts.columns) {
    old = view(column.name) == name ? &column : old;
  }
  if (!old) {
    parts.columns.append(BodyParts::Column{make_string(name), CellsPtr()});
    old = &parts.columns.last();
  }
  else if (old->cells->type() != type) {
    string message = column_says(call, name);
    append(message, " has values of the type ");
    append(message, cell_type_name(type));
    append(message, ", but the body has ");
    append(message, cell_type_name(old->cells->type()));
    append(message, " there");
    call.fail(std::move(message), input);
    return false;
  }
  string why;
  const auto source = [&](int face) {
    return row_of[face] >= 0 ? CellSource{cells, row_of[face]} : CellSource{old->cells.get(), face};
  };
  old->cells = gather_cells(type, int(row_of.size()), source, why);
  return true;
}

void body_set_columns(OpCall &call)
{
  constexpr int kBody = 0, kFaces = 1;
  const Records names = call.records(0);
  if (!names) {
    return;
  }
  const Collection &table = call.object<Collection>(kFaces);
  BodyParts parts;
  parts_of(call.object<Body>(kBody), parts); /* every body has the columns */
  Vector<Hash128, 1> ids;
  Vector<int, 1> row_of; /* by face, or -1 */
  for (const BodyParts::Face &face : parts.faces) {
    ids.append(face.id);
    row_of.append(-1);
  }
  const IdArrayPtr faces = make_ids(std::move(ids));
  const RowMap at = match_rows(*table.ids(), *faces);
  if (at.missing >= 0) {
    return fail_row(call, *table.ids(), at.missing, "isn't a face of the body", kFaces);
  }
  for (int row = 0; row < table.size(); row++) {
    row_of[at[row]] = row;
  }
  for (int i = 0; i < names.size(); i++) {
    if (!set_column(call, kFaces, view(names.list->text(i, 0)), row_of, parts)) {
      return;
    }
  }
  /* as they are after saving and loading */
  std::sort(parts.columns.begin(), parts.columns.end(),
            [](const BodyParts::Column &a, const BodyParts::Column &b) { return view(a.name) < view(b.name); });
  Body out;
  uint32_t bent = 0;
  BodyFault fault;
  if (!build_body(std::move(parts), out, bent, fault)) {
    return call.fail(op_says(call) + "the body can't be built with the columns", kBody);
  }
  call.give(0, make_object(std::move(out)));
}

} // namespace ubertopo::shape
