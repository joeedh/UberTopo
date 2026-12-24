#include "ubertopo/proc/nodes/column_call.h"

namespace ubertopo::proc {

string op_says(const OpCall &call)
{
  string out;
  append(out, view(call.op().name));
  append(out, ": ");
  return out;
}

void append_row(string &out, const IdArray &rows, int row)
{
  append(out, "row ");
  append_int(out, row);
  append(out, " (id ");
  append_hash(out, rows[row]);
  append(out, ")");
}

void fail_row(OpCall &call, const IdArray &rows, int row, std::string_view what, int input)
{
  string message = op_says(call);
  append_row(message, rows, row);
  append(message, " ");
  append(message, what);
  call.fail(std::move(message), input);
}

static void fail_type(OpCall &call, int input, std::string_view wanted)
{
  string message = op_says(call);
  append(message, view(call.op().inputs[input].name));
  append(message, " is a column of ");
  append(message, cell_type_name(call.object<ColumnValues>(input).cells().type()));
  append(message, ", not of ");
  append(message, wanted);
  call.fail(std::move(message), input);
}

bool needs_numbers(OpCall &call, int input)
{
  const CellType type = call.object<ColumnValues>(input).cells().type();
  if (type == CellType::Int || type == CellType::Float) {
    return true;
  }
  fail_type(call, input, "int or float");
  return false;
}

bool needs_type(OpCall &call, int input, CellType type)
{
  if (call.object<ColumnValues>(input).cells().type() == type) {
    return true;
  }
  fail_type(call, input, cell_type_name(type));
  return false;
}

bool match_column(OpCall &call, const IdArray &rows, int owner, int column, bool no_others, RowMap &out)
{
  const IdArray &others = *call.object<ColumnValues>(column).rows();
  const auto name = [&](int input) { return view(call.op().inputs[input].name); };
  out = match_rows(rows, others);
  if (out.missing >= 0) {
    string what("of ");
    append(what, name(owner));
    append(what, " has no value in ");
    append(what, name(column));
    fail_row(call, rows, out.missing, view(what), column);
    return false;
  }
  if (no_others && !out.same && others.size() != rows.size()) {
    string what("of ");
    append(what, name(column));
    append(what, " isn't in ");
    append(what, name(owner));
    fail_row(call, others, match_rows(others, rows).missing, view(what), column);
    return false;
  }
  return true;
}

} // namespace ubertopo::proc
