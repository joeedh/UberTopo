#pragma once

/* For the tests of groups that run once for each row of a table: a table of ops with `row` and `place.points`, and
 * tables of rows with a number and a name. */

#include "proc_placements.h"

#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/points.h"
#include "ubertopo/proc/nodes/row/row.h"

#include <cmath>

namespace ubertopo::test {

namespace detail {

/** What no op of the product reads from a row: a value of each type that a column can hold and row.number doesn't give. */
inline void row_facts(OpCall &c)
{
  const Row &row = c.object<Row>(0);
  const Cells *keys = row.table().find("key");
  const double f = row.table().find("f")->number(row.at);
  Value text;
  text.type = kString;
  if (keys && keys->type() == CellType::String) {
    append(text.s, keys->text(row.at));
  }
  c.give(0, std::move(text));
  c.give(1, whole(int64_t(std::floor(f))));
  Value flag;
  flag.type = kBool;
  flag.b = f > 2;
  c.give(2, flag);
  Value at;
  at.type = kVec3;
  for (int i = 0; i < 3; i++) {
    at.f[i] = f * (i + 1);
  }
  c.give(3, at);
}

inline void column_sum(OpCall &c)
{
  const ColumnValues &v = c.object<ColumnValues>(0);
  double sum = 0;
  for (int i = 0; i < v.shared_cells()->size(); i++) {
    sum += v.shared_cells()->number(i);
  }
  c.give_number(0, sum);
}

} // namespace detail

/** placement_table() with the ops on rows, place.points, column.by_text, and two for tests: `x.facts` reads a row, and
 * `x.sum` adds the numbers of a column. */
inline const OpTable &row_table()
{
  static const OpTable table = [] {
    OpTable t = placement_table();
    string why;
    UT_CHECK(add_row_ops(t, why) && add_place_points(t, why) && add_column_by_text(t, why));
    OpDef facts = make_op("x.facts", 1, {input("row", t.find_type(kRowType))},
                          {{"text", kString}, {"whole", kInt}, {"flag", kBool}, {"at", kVec3}});
    facts.fn = detail::row_facts;
    facts.tier = OpTier::Exact;
    OpDef sum = make_op("x.sum", 1, {input("values", t.find_type(kColumnType))}, {{"value", kFloat}});
    sum.fn = detail::column_sum;
    sum.tier = OpTier::Exact;
    UT_CHECK(t.add_op(facts, why) >= 0 && t.add_op(sum, why) >= 0);
    return t;
  }();
  return table;
}

/** A row of a test's table, whose id and draw key come from @p number. */
struct RowEntry {
  int64_t number = 0;
  double f = 0;
  const char *key = "";
};
/** Makes a table of @p rows, with the number in the column `f` and the text in the column `key`. */
inline std::string add_rows(DefMaker &d, const std::vector<RowEntry> &rows)
{
  std::vector<Cell> cells;
  for (const RowEntry &r : rows) {
    Cell c;
    c.key = r.number;
    c.f = r.f;
    c.s = r.key;
    cells.push_back(c);
  }
  return copy_column(d, d.add("cell.rows", {{"items", cell_list(cells)}}), "s", "key");
}

struct Place {
  const char *key;
  double x = 0, y = 0, direction = 0;
};
/** For `points` of place.points. */
inline Value place_list(const std::vector<Place> &places, const OpTable &t = row_table())
{
  const TypeId type = t.find_type(kPlacePointType);
  ListBuilder b(t.type(type)->list);
  for (const Place &p : places) {
    const Value v[4] = {text_value(p.key), number(p.x), number(p.y), number(p.direction)};
    b.append(v);
  }
  return list_value(type, b.finish());
}

struct RowBench : PlaceBench {
  RowBench()
  {
    table = &row_table();
  }
  /** The last definition is the root. */
  explicit RowBench(const std::vector<const DefMaker *> &defs) : RowBench()
  {
    use_defs(*this, defs);
  }
  /** The cells of an output that is a column: `float 1.5 2`. */
  std::string cells(int output) const
  {
    return cells_text(*column(output).shared_cells());
  }
  /** Whether the output @p output is a column with the ids of the rows of the output @p items. */
  bool has_ids_of(int output, int items) const
  {
    return column(output).rows()->hash() == coll(items).ids()->hash();
  }
};

} // namespace ubertopo::test
