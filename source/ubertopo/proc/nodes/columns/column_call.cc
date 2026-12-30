#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>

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

bool check_row_count(OpCall &call, int64_t rows)
{
  const int64_t most = std::min<int64_t>(call.max_ids(), kMaxRows);
  if (rows <= most) {
    return true;
  }
  string message = op_says(call);
  append(message, "more than ");
  append_int(message, most);
  append(message, " rows");
  call.fail(std::move(message));
  return false;
}

void append_columns(string &out, const Collection &items)
{
  constexpr int kMostNames = 20;
  const int count = int(items.columns().size());
  append(out, count == 0 ? ", as it has none" : "; it has ");
  for (int i = 0; i < std::min(count, kMostNames); i++) {
    append(out, i == 0 ? "" : ", ");
    append_excerpt(out, view(items.columns()[i].name));
  }
  if (count > kMostNames) {
    append(out, " and ");
    append_int(out, count - kMostNames);
    append(out, " more");
  }
}

static void fail_no_column(OpCall &call, int input, const Collection &items, std::string_view name)
{
  string message = op_says(call);
  append(message, view(call.op().inputs[input].name));
  append(message, " has no column ");
  append_excerpt(message, name);
  append_columns(message, items);
  call.fail(std::move(message), input);
}

void fail_no_column(OpCall &call, int input, std::string_view name)
{
  fail_no_column(call, input, call.object<Collection>(input), name);
}

static void fail_column_type(OpCall &call, int input, std::string_view name, const Cells &cells,
                             std::string_view wanted)
{
  string message = op_says(call);
  append(message, "the column ");
  append_excerpt(message, name);
  append(message, " has values of the type ");
  append(message, cell_type_name(cells.type()));
  append(message, ", not ");
  append(message, wanted);
  call.fail(std::move(message), input);
}

const Cells *typed_column(OpCall &call, int input, std::string_view name, CellType type)
{
  return typed_column(call, input, call.object<Collection>(input), name, type);
}

const Cells *typed_column(OpCall &call, int input, const Collection &items, std::string_view name, CellType type)
{
  const Cells *cells = items.find(name);
  if (!cells) {
    fail_no_column(call, input, items, name);
    return nullptr;
  }
  if (cells->type() == type) {
    return cells;
  }
  fail_column_type(call, input, name, *cells, cell_type_name(type));
  return nullptr;
}

const Cells *number_column(OpCall &call, int input, std::string_view name)
{
  return number_column(call, input, call.object<Collection>(input), name);
}

const Cells *number_column(OpCall &call, int input, const Collection &items, std::string_view name)
{
  const Cells *cells = items.find(name);
  if (!cells) {
    fail_no_column(call, input, items, name);
    return nullptr;
  }
  if (cells->type() == CellType::Int || cells->type() == CellType::Float) {
    return cells;
  }
  fail_column_type(call, input, name, *cells, "int or float");
  return nullptr;
}

bool joined_names(OpCall &call, const Collection &items, int owner, const Collection &from, std::string_view prefix,
                  Vector<string> &out)
{
  for (const Collection::Column &c : from.columns()) {
    out.append(make_string(prefix) + c.name);
    if (items.find(view(out.last()))) {
      string message = op_says(call);
      append(message, "items has a column ");
      append_excerpt(message, view(out.last()));
      append(message, " already");
      call.fail(std::move(message), owner);
      return false;
    }
  }
  return true;
}

bool join_columns(OpCall &call, int input, const RowMap &rows, const Vector<string> &names, Collection &out)
{
  const Collection &from = call.object<Collection>(input);
  for (int i = 0; i < int(names.size()); i++) {
    string why;
    CellsPtr cells = take_rows(from.columns()[i].cells, rows, why);
    if (!cells) {
      call.fail(op_says(call) + why, input);
      return false;
    }
    out.set(view(names[i]), std::move(cells));
  }
  return true;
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
