/* aggregate: counts rows and adds up their numbers, all together or for each value of a column.
 *
 * Exact: + - * / and square roots in one order, that of the rows' ids. */

#include "ubertopo/proc/nodes/scatter/scatter_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/value/sort_ids.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc {

constexpr int kItems = 0, kBefore = 1; /* inputs */
constexpr int kBy = 0, kColumns = 1;   /* parameters */

namespace {

/* Which group each row is in. */
struct Groups {
  /* null: all rows are one group, also if there are none */
  const Cells *by = nullptr;
  /* by group: a row of it. The groups are sorted by their value. */
  Vector<int, 1> row;
  /* by row; empty if all are one group */
  Vector<int, 1> of;

  int size() const
  {
    return by ? int(row.size()) : 1;
  }
  bool is_text() const
  {
    return by->type() == CellType::String;
  }
};

struct Row {
  PersistentId id;
  int row;
};

/* Numbers different texts. The first few are compared one by one, which is faster than a hash. */
class TextNumbers {
public:
  /* The number of the text, which counts from 0 in the order of first use. */
  int number(std::string_view text)
  {
    for (int i = 0; i < int(first_.size()); i++) {
      if (first_[i] == text) {
        return i;
      }
    }
    if (int(first_.size()) < kFirst) {
      first_.append(text);
      return count_++;
    }
    const Hash128 key = ident::derive(ident::tag::ProcColumn, text);
    if (const int *found = others_.lookup_ptr(key)) {
      return *found;
    }
    others_.add(key, count_);
    return count_++;
  }

private:
  static constexpr int kFirst = 8;
  Vector<std::string_view, kFirst> first_;
  litestl::util::Map<Hash128, int> others_;
  int count_ = 0;
};
class WholeNumbers {
public:
  int number(int64_t v)
  {
    if (const int *found = known_.lookup_ptr(v)) {
      return *found;
    }
    known_.add(v, count_);
    return count_++;
  }

private:
  litestl::util::Map<int64_t, int> known_;
  int count_ = 0;
};

/* What is known of the numbers of a group. */
struct Numbers {
  int64_t count = 0;
  double sum = 0, least = 0, most = 0;
  /* the sums of the differences from a first mean, and of their squares */
  double first_mean = 0, differences = 0, squares = 0;

  void add(double v)
  {
    least = count > 0 ? std::min(least, v) : v;
    most = count > 0 ? std::max(most, v) : v;
    sum += v;
    count++;
  }
  /* After all add(), once more for each number. */
  void add_difference(double v)
  {
    const double d = v - first_mean;
    differences += d;
    squares += d * d;
  }
  /* The first mean is off by its rounding, which the sum of the differences shows. So numbers that are large and
   * nearly equal lose nothing. */
  double mean() const
  {
    return count > 0 ? std::clamp(first_mean + differences / double(count), least, most) : 0;
  }
  double deviation() const
  {
    if (least == most || !std::isfinite(squares)) {
      return least == most ? 0 : squares;
    }
    return std::sqrt(std::max(0.0, squares - differences * differences / double(count)) / double(count));
  }
};

} // namespace

/* Finds the groups of the values that @p value_of gives for a row, and sorts them. */
template <typename Known, typename ValueOf> static void number_groups(int rows, ValueOf value_of, Groups &out)
{
  Known known;
  out.of.reserve_exact(size_t(rows));
  for (int row = 0; row < rows; row++) {
    const int group = known.number(value_of(row));
    if (group == int(out.row.size())) {
      out.row.append(row);
    }
    out.of.append(group);
  }
  Vector<int, 1> order, place;
  for (int group = 0; group < int(out.row.size()); group++) {
    order.append(group);
  }
  std::sort(order.data(), order.data() + order.size(),
            [&](int a, int b) { return value_of(out.row[a]) < value_of(out.row[b]); });
  place.resize(order.size());
  Vector<int, 1> sorted;
  for (int i = 0; i < int(order.size()); i++) {
    place[order[i]] = i;
    sorted.append(out.row[order[i]]);
  }
  for (int &group : out.of) {
    group = place[group];
  }
  out.row = std::move(sorted);
}

/* False if the call has failed. */
static bool find_groups(OpCall &call, const Collection &items, Groups &out)
{
  const std::string_view name = view(call.param(kBy).s);
  if (name.empty()) {
    return true;
  }
  out.by = items.find(name);
  if (!out.by) {
    fail_no_column(call, kItems, name);
    return false;
  }
  const Cells &by = *out.by;
  if (by.type() == CellType::String) {
    number_groups<TextNumbers>(by.size(), [&](int row) { return by.text(row); }, out);
    return true;
  }
  if (by.type() == CellType::Int) {
    number_groups<WholeNumbers>(by.size(), [&](int row) { return by.whole(row); }, out);
    return true;
  }
  string message = op_says(call) + "the column ";
  append_excerpt(message, name);
  append(message, " has values of the type ");
  append(message, cell_type_name(by.type()));
  append(message, ". Rows can be put together by a text or a whole number");
  call.fail(std::move(message), kItems);
  return false;
}

static void aggregate(OpCall &call)
{
  const Collection &items = call.object<Collection>(kItems);
  const Records names = call.records(kColumns, kBefore);
  if (!names) {
    return;
  }
  const std::string_view by_name = view(call.param(kBy).s);
  Groups groups;
  if (!find_groups(call, items, groups) || !check_row_count(call, groups.size())) {
    return;
  }

  /* The same numbers in another order can have another sum. So the order is that of the ids. */
  Vector<Row, 1> rows;
  rows.reserve_exact(size_t(items.size()));
  for (int row = 0; row < items.size(); row++) {
    rows.append(Row{(*items.ids())[row], row});
  }
  sort_by_id(rows, &Row::id);
  Vector<int, 1> group_in_order;
  group_in_order.reserve_exact(rows.size());
  for (const Row &r : rows) {
    group_in_order.append(groups.by ? groups.of[r.row] : 0);
  }

  Rows made(groups.size());
  for (int group = 0; group < groups.size(); group++) {
    if (!groups.by) {
      made.add(call.make_id("all"), ident::derive(ident::tag::ProcDraw, "aggregate"));
    }
    else if (groups.is_text()) {
      const std::string_view text = groups.by->text(groups.row[group]);
      made.add(call.make_id("text", text), ident::derive(ident::tag::ProcDraw, "aggregate", "text", text));
    }
    else {
      const int64_t number = groups.by->whole(groups.row[group]);
      made.add(call.make_id("whole", number), ident::derive(ident::tag::ProcDraw, "aggregate", "whole", number));
    }
  }
  Collection out(std::move(made));

  /* False if the call has failed. */
  const auto set = [&](std::string_view of, const char *what, CellsPtr cells) {
    string name;
    append(name, of);
    append(name, what);
    if (out.find(view(name))) {
      string message = op_says(call) + "the result would have two columns with the name ";
      append_excerpt(message, view(name));
      call.fail(std::move(message));
      return false;
    }
    out.set(view(name), std::move(cells));
    return true;
  };
  string why;
  if (groups.by) {
    CellsBuilder values(groups.by->type(), groups.size());
    values.add_rows(*groups.by, groups.row);
    CellsPtr cells = values.finish(why);
    if (!cells) {
      return call.fail(op_says(call) + why, kItems);
    }
    if (!set(by_name, "", std::move(cells))) {
      return;
    }
  }
  Vector<int64_t, 1> counts;
  counts.resize(size_t(groups.size()));
  for (const int group : group_in_order) {
    counts[group]++;
  }
  CellsBuilder count(CellType::Int, groups.size());
  for (const int64_t n : counts) {
    count.add_int(n);
  }
  if (!set("count", "", count.finish(why))) {
    return;
  }

  Vector<double, 1> in_order;
  for (int i = 0; i < names.size(); i++) {
    const std::string_view name = view(names.list->text(i, 0));
    const Cells *cells = number_column(call, kItems, name);
    if (!cells) {
      return;
    }
    Vector<Numbers, 1> all;
    all.resize(size_t(groups.size()));
    in_order.clear();
    for (const Row &r : rows) {
      in_order.append(cells->as_float(r.row));
    }
    for (int k = 0; k < int(in_order.size()); k++) {
      all[group_in_order[k]].add(in_order[k]);
    }
    for (Numbers &n : all) {
      n.first_mean = n.count > 0 ? n.sum / double(n.count) : 0;
    }
    for (int k = 0; k < int(in_order.size()); k++) {
      all[group_in_order[k]].add_difference(in_order[k]);
    }
    const struct {
      const char *name;
      double (*of)(const Numbers &);
    } results[] = {{"_sum", [](const Numbers &n) { return n.sum; }},
                   {"_min", [](const Numbers &n) { return n.least; }},
                   {"_max", [](const Numbers &n) { return n.most; }},
                   {"_mean", [](const Numbers &n) { return n.mean(); }},
                   {"_sd", [](const Numbers &n) { return n.deviation(); }}};
    for (const auto &result : results) {
      CellsBuilder values(CellType::Float, groups.size());
      for (const Numbers &n : all) {
        values.add_float(result.of(n));
      }
      CellsPtr finished = values.finish(why);
      if (!finished) {
        string message = op_says(call) + "the numbers of the column ";
        append_excerpt(message, name);
        append(message, " are too large to add up");
        return call.fail(std::move(message), kItems);
      }
      if (!set(name, result.name, std::move(finished))) {
        return;
      }
    }
  }
  call.give(0, make_object(std::move(out)));
}

bool add_aggregate(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), names = table.find_type(kColumnNameType);
  if (coll == kNoType || names == kNoType) {
    why = "aggregate needs the types coll and column_name in the table first";
    return false;
  }
  OpDef op;
  op.name = "aggregate";
  op.inputs = Vector<InputDef>{InputDef{"items", coll, false, Value()}, InputDef{"before", names, true, Value()}};
  op.outputs.append(OutputDef{"items", coll});
  op.params = Vector<ParamDef>{ParamDef{"by", kString, true, Value()}, ParamDef{"columns", names, false, Value()}};
  op.fn = aggregate;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
