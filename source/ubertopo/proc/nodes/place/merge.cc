#include "ubertopo/proc/nodes/place/merge.h"

#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/nodes/place/placement.h"

#include <algorithm>

namespace ubertopo::proc {

constexpr int kFirst = 0, kSecond = 1, kCommonOnly = 2;

static std::string_view input_name(int input)
{
  return input == kFirst ? "first" : "second";
}

/* ---- Rows ---- */

/* Whether no id is in both tables. If one is, the call fails. */
static bool have_different_rows(OpCall &call, const IdArray &first, const IdArray &second)
{
  const std::span<const PersistentId> a = first.sorted(), b = second.sorted();
  size_t i = 0, j = 0;
  while (i < a.size() && j < b.size() && a[i] != b[j]) {
    a[i] < b[j] ? i++ : j++;
  }
  if (i == a.size() || j == b.size()) {
    return true;
  }
  /* the first such row of `first`, and not the one with the least id */
  int row = 0;
  while (!std::binary_search(b.begin(), b.end(), first[row])) {
    row++;
  }
  string message = op_says(call);
  append_row(message, first, row);
  append(message, " of first is also row ");
  append_int(message, second.all().index_of(first[row]));
  append(message, " of second; a table can't have a row twice");
  call.fail(std::move(message), kSecond);
  return false;
}

/* ---- Columns ---- */

/* A column of the output. One of the two can be null, and `absent` is then for the rows of that table. */
struct MergedColumn {
  std::string_view name;
  const Cells *cells[2] = {nullptr, nullptr};
  AbsentValue absent;

  CellType type() const
  {
    return (cells[kFirst] ? cells[kFirst] : cells[kSecond])->type();
  }
};

struct MergedColumns {
  Vector<MergedColumn> columns;
  /* by table: the names that only it has, and that can't be filled in */
  Vector<std::string_view> only[2];
  /* Both tables have a column of frames, so the agreed columns mean the same in them. */
  bool placed = false;

  bool read(OpCall &call);

private:
  bool add(OpCall &call, MergedColumn column);
  bool has_one_parent(OpCall &call) const;
};

/* What merge fills in: the agreed columns of placements, and `copy_of`, which isn't in their list. */
static bool find_filled_column(std::string_view name, CellType &type, AbsentValue &absent)
{
  if (name == kCopyOfColumn) {
    type = CellType::Ref;
    absent = AbsentValue();
    return true;
  }
  return find_agreed_column(name, type, absent);
}

static void append_int_hint(string &message, CellType is, CellType other)
{
  if (is == CellType::Int && other == CellType::Float) {
    append(message, "; column.math with a number as the second operand makes floats");
  }
}

/* The call fails, as an agreed column has another type in the table @p input. */
static void fail_agreed_type(OpCall &call, int input, const MergedColumn &column, CellType wanted)
{
  const CellType type = column.cells[input]->type();
  string message = op_says(call);
  append(message, "the column ");
  append_excerpt(message, column.name);
  append(message, " of ");
  append(message, input_name(input));
  append(message, " has values of the type ");
  append(message, cell_type_name(type));
  append(message, ", but in a table with frames it has to have the type ");
  append(message, cell_type_name(wanted));
  append_int_hint(message, type, wanted);
  call.fail(std::move(message), input);
}

static void fail_different_types(OpCall &call, const MergedColumn &column)
{
  const CellType first = column.cells[kFirst]->type(), second = column.cells[kSecond]->type();
  string message = op_says(call);
  append(message, "the column ");
  append_excerpt(message, column.name);
  append(message, " has values of the type ");
  append(message, cell_type_name(first));
  append(message, " in first, but of the type ");
  append(message, cell_type_name(second));
  append(message, " in second");
  append_int_hint(message, first, second);
  append_int_hint(message, second, first);
  call.fail(std::move(message), kSecond);
}

/* False if the call has failed. */
bool MergedColumns::add(OpCall &call, MergedColumn column)
{
  CellType wanted;
  const bool filled = placed && find_filled_column(column.name, wanted, column.absent);
  for (int input = kFirst; filled && input <= kSecond; input++) {
    if (column.cells[input] && column.cells[input]->type() != wanted) {
      fail_agreed_type(call, input, column, wanted);
      return false;
    }
  }
  if (column.cells[kFirst] && column.cells[kSecond]) {
    if (column.cells[kFirst]->type() != column.cells[kSecond]->type()) {
      fail_different_types(call, column);
      return false;
    }
  }
  else if (!filled || wanted == CellType::Prototype) { /* both have `frame` */
    only[column.cells[kFirst] ? kFirst : kSecond].append(column.name);
    return true;
  }
  columns.append(column);
  return true;
}

/* A part is placed on a connector or attached to one. read_placements() refuses a table with the columns of both, so
 * the call fails if the output would have them. */
bool MergedColumns::has_one_parent(OpCall &call) const
{
  const auto find = [&](std::string_view name) {
    return std::find_if(columns.begin(), columns.end(), [&](const MergedColumn &c) { return c.name == name; });
  };
  const auto on = find(kConnectorOfColumn), attached = find(kAttachedToColumn);
  if (!placed || on == columns.end() || attached == columns.end()) {
    return true;
  }
  const int input = (*on).cells[kFirst] ? kFirst : kSecond;
  string message = op_says(call);
  append(message, input_name(input));
  append(message, " has the column \"connector_of\", and ");
  append(message, input_name((*attached).cells[kSecond] ? kSecond : kFirst));
  append(message, " has \"attached_to\", which would both name a parent; attach the parts of ");
  append(message, input_name(input));
  append(message, " with place.mate too, or, if they need not follow a joint, take out \"connector_of\" and ");
  append(message, "\"connector\" with attr.remove");
  call.fail(std::move(message), input);
  return false;
}

/* False if the call has failed. */
bool MergedColumns::read(OpCall &call)
{
  const Collection *tables[2] = {&call.object<Collection>(kFirst), &call.object<Collection>(kSecond)};
  const auto has_frames = [](const Collection *table) {
    const Cells *frames = table->find(kFrameColumn);
    return frames && frames->type() == CellType::Frame;
  };
  placed = has_frames(tables[kFirst]) && has_frames(tables[kSecond]);
  /* both lists are sorted by name */
  const Vector<Collection::Column, 1> &a = tables[kFirst]->columns(), &b = tables[kSecond]->columns();
  for (size_t i = 0, j = 0; i < a.size() || j < b.size();) {
    const bool in_first = i < a.size() && (j == b.size() || view(a[i].name) <= view(b[j].name));
    const bool in_second = j < b.size() && (i == a.size() || view(b[j].name) <= view(a[i].name));
    MergedColumn column;
    column.name = view(in_first ? a[i].name : b[j].name);
    if (in_first) {
      column.cells[kFirst] = a[i++].cells.get();
    }
    if (in_second) {
      column.cells[kSecond] = b[j++].cells.get();
    }
    if (!add(call, column)) {
      return false;
    }
  }
  return has_one_parent(call);
}

/* `only first has "a", "b" and 3 more` */
static void append_only(string &out, int input, const Vector<std::string_view> &names)
{
  constexpr int kMostNames = 8;
  const int count = int(names.size());
  append(out, "only ");
  append(out, input_name(input));
  append(out, " has ");
  for (int i = 0; i < std::min(count, kMostNames); i++) {
    append(out, i == 0 ? "" : ", ");
    append_excerpt(out, names[i]);
  }
  if (count > kMostNames) {
    append(out, " and ");
    append_int(out, count - kMostNames);
    append(out, " more");
  }
}

static void fail_missing(OpCall &call, const Vector<std::string_view> (&only)[2])
{
  const bool first = only[kFirst].size() > 0, second = only[kSecond].size() > 0;
  string message = op_says(call);
  if (first) {
    append_only(message, kFirst, only[kFirst]);
  }
  append(message, first && second ? ", and " : "");
  if (second) {
    append_only(message, kSecond, only[kSecond]);
  }
  append(message, "; take such columns out with attr.remove, or set common_only, which leaves out every column that ");
  append(message, "one of the tables lacks");
  call.fail(std::move(message), first ? kFirst : kSecond);
}

/* ---- The op ---- */

/* The value of @p column for @p rows rows of a table without it. */
static void add_absent(CellsBuilder &cells, const MergedColumn &column, int rows)
{
  for (int row = 0; row < rows; row++) {
    switch (column.type()) {
    case CellType::Bool:
      cells.add_bool(false);
      break;
    case CellType::Ref:
      cells.add_ref(ident::kNoId);
      break;
    case CellType::String:
      cells.add_text(column.absent.text);
      break;
    default: /* all other agreed columns that can be filled in are floats */
      cells.add_float(column.absent.number);
    }
  }
}

static void merge(OpCall &call)
{
  const Collection *tables[2] = {&call.object<Collection>(kFirst), &call.object<Collection>(kSecond)};
  const int64_t count = int64_t(tables[kFirst]->size()) + tables[kSecond]->size();
  MergedColumns merged;
  if (!check_row_count(call, count) || !have_different_rows(call, *tables[kFirst]->ids(), *tables[kSecond]->ids()) ||
      !merged.read(call))
  {
    return;
  }
  if (!call.input(kCommonOnly).value().b && (merged.only[kFirst].size() > 0 || merged.only[kSecond].size() > 0)) {
    return fail_missing(call, merged.only);
  }
  Rows rows{int(count)};
  Vector<int, 1> all[2]; /* by table: its rows in their order */
  for (int input = kFirst; input <= kSecond; input++) {
    const Collection &table = *tables[input];
    all[input].reserve_exact(size_t(table.size()));
    for (int row = 0; row < table.size(); row++) {
      rows.add((*table.ids())[row], (*table.draw_keys())[row]);
      all[input].append(row);
    }
  }
  Collection out(std::move(rows));
  for (const MergedColumn &column : merged.columns) {
    CellsBuilder cells(column.type(), int(count));
    for (int input = kFirst; input <= kSecond; input++) {
      if (column.cells[input]) {
        cells.add_rows(*column.cells[input], all[input]);
      }
      else {
        add_absent(cells, column, tables[input]->size());
      }
    }
    string why;
    CellsPtr made = cells.finish(why);
    if (!made) {
      return call.fail(op_says(call) + why, kSecond);
    }
    out.set(column.name, std::move(made));
  }
  call.give(0, make_object(std::move(out)));
}

bool add_merge(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType) {
    why = "merge needs the type coll in the table first";
    return false;
  }
  Value off;
  off.type = kBool;
  return add_place_op(table, "merge",
                      {InputDef{"first", coll, false, Value()}, InputDef{"second", coll, false, Value()},
                       InputDef{"common_only", kBool, false, off}},
                      merge, why);
}

} // namespace ubertopo::proc
