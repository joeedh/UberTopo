/* column.by_text and column.join_text. */

#include "ubertopo/proc/nodes/columns/text_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>

namespace ubertopo::proc {

/* ---- column.by_text ---- */

namespace {

struct TextNumber {
  std::string_view text;
  double number = 0;
};

} // namespace

/* Null if there is none. @p numbers are sorted by text. */
static const TextNumber *find_text(const Vector<TextNumber> &numbers, std::string_view text)
{
  const TextNumber *end = numbers.data() + numbers.size();
  const TextNumber *at = std::lower_bound(numbers.data(), end, text,
                                          [](const TextNumber &n, std::string_view t) { return n.text < t; });
  return at != end && at->text == text ? at : nullptr;
}

static void column_by_text(OpCall &call)
{
  constexpr int kKeys = 0, kBefore = 1;     /* inputs */
  constexpr int kText = 0, kNumber = 1;     /* fields of an entry */
  if (!needs_type(call, kKeys, CellType::String)) {
    return;
  }
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  Vector<TextNumber> numbers;
  for (int i = 0; i < records.list->size(); i++) {
    numbers.append(TextNumber{view(records.list->text(i, kText)), records.list->number(i, kNumber)});
  }
  std::sort(numbers.data(), numbers.data() + numbers.size(),
            [](const TextNumber &a, const TextNumber &b) { return a.text < b.text; });
  const ColumnValues &keys = call.object<ColumnValues>(kKeys);
  CellsBuilder values(CellType::Float, keys.cells().size());
  for (int row = 0; row < keys.cells().size(); row++) {
    const std::string_view text = keys.cells().text(row);
    const TextNumber *found = find_text(numbers, text);
    if (!found) {
      string what = "has the text ";
      append_excerpt(what, text);
      append(what, ", which has no number");
      return fail_row(call, *keys.rows(), row, view(what), kKeys);
    }
    values.add_float(found->number);
  }
  string why;
  give_column(call, 0, keys.rows(), values.finish(why));
}

/* ---- column.join_text ---- */

static void column_join_text(OpCall &call)
{
  constexpr int kA = 0, kB = 1, kBetween = 2;
  if (!needs_type(call, kA, CellType::String) || !needs_type(call, kB, CellType::String)) {
    return;
  }
  const ColumnValues &a = call.object<ColumnValues>(kA);
  const Cells &ends = call.object<ColumnValues>(kB).cells();
  const std::string_view between = view(call.input(kBetween).value().s);
  RowMap map;
  if (!match_column(call, *a.rows(), kA, kB, true, map)) {
    return;
  }
  const int count = a.cells().size();
  /* a long text for many rows: ask before it is copied */
  if (int64_t(between.size()) * count > kMaxColumnText) {
    return call.fail(op_says(call) + "the texts of all rows are too long together", kBetween);
  }
  CellsBuilder values(CellType::String, count);
  string text;
  for (int row = 0; row < count; row++) {
    text = "";
    append(text, a.cells().text(row));
    append(text, between);
    append(text, ends.text(map[row]));
    values.add_text(view(text));
  }
  string why;
  CellsPtr cells = values.finish(why);
  if (!cells) {
    return call.fail(op_says(call) + why);
  }
  give_column(call, 0, a.rows(), std::move(cells));
}

/* ---- The table ---- */

static bool has_column(const OpTable &table, const char *op, string &why)
{
  if (table.find_type(kColumnType) != kNoType) {
    return true;
  }
  why = string(op) + " needs the types coll and column in the table first";
  return false;
}

bool add_column_by_text(OpTable &table, string &why)
{
  if (!has_column(table, "column.by_text", why)) {
    return false;
  }
  ListDef def;
  def.name = kTextNumberType;
  def.key = "text";
  def.fields.append(FieldDef{"text", kString, Value()});
  def.fields.append(FieldDef{"number", kFloat, Value()});
  const TypeId numbers = table.add_list(std::move(def), why), column = table.find_type(kColumnType);
  if (numbers < 0) {
    return false;
  }
  OpDef op;
  op.name = "column.by_text";
  op.inputs = Vector<InputDef>{InputDef{"keys", column, false, Value()}, InputDef{"before", numbers, true, Value()}};
  op.outputs.append(OutputDef{"values", column});
  op.params.append(ParamDef{"numbers", numbers, false, Value()});
  op.fn = column_by_text;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

bool add_column_join_text(OpTable &table, string &why)
{
  if (!has_column(table, "column.join_text", why)) {
    return false;
  }
  const TypeId column = table.find_type(kColumnType);
  Value nothing;
  nothing.type = kString;
  OpDef op;
  op.name = "column.join_text";
  op.inputs = Vector<InputDef>{InputDef{"a", column, false, Value()}, InputDef{"b", column, false, Value()},
                               InputDef{"between", kString, false, nothing}};
  op.outputs.append(OutputDef{"values", column});
  op.fn = column_join_text;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
