#pragma once

/* For the tests of the ops that the simple building adds to proc/nodes (docs/plans/2026-12-24-simple-building/ops.md):
 * a table with logic, select, column.text and layout.grid, and a list of walls. */

#include "proc_graph_maker.h"
#include "proc_prototypes.h"

#include "ubertopo/proc/nodes/columns/column_choice.h"
#include "ubertopo/proc/nodes/place/layout.h"

namespace ubertopo::test {

/** prototype_table() with those ops, and the list `wall` with `wall.rows`. */
inline const OpTable &building_table()
{
  static const OpTable table = [] {
    OpTable t = prototype_table();
    string why;
    UT_CHECK(add_logic(t, why) && add_select(t, why) && add_column_text(t, why) && add_layout_grid(t, why));
    ListDef wall;
    wall.name = "wall";
    wall.key = "key";
    wall.fields.append(FieldDef{"key", kInt, Value()});
    wall.fields.append(FieldDef{"width", kFloat, Value()}); /* a field can't be called length */
    wall.fields.append(FieldDef{"height", kFloat, Value()});
    wall.fields.append(FieldDef{"storeys", kInt, Value()});
    const TypeId walls = t.add_list(wall, why);
    UT_CHECK(walls >= 0 && add_list_rows(t, walls, why) >= 0);
    return t;
  }();
  return table;
}

struct WallEntry {
  double length, height = 3;
};
/** Their keys count from 1, and each has one storey. */
inline Value wall_list(const std::vector<WallEntry> &walls)
{
  const OpTable &t = building_table();
  const TypeId type = t.find_type("wall");
  ListBuilder b(t.type(type)->list);
  int64_t key = 0;
  for (const WallEntry &w : walls) {
    const Value v[4] = {whole(++key), number(w.length), number(w.height), whole(1)};
    b.append(v);
  }
  return list_value(type, b.finish());
}
/** Adds nodes that make a table of walls, with the length also in the column `length`. */
inline std::string add_walls(DefMaker &d, const std::vector<WallEntry> &walls)
{
  const std::string rows = d.add("wall.rows", {{"items", wall_list(walls)}});
  const std::string widths = d.add("attr.get", {{"items", rows}, {"name", "width"}});
  return d.add("attr.set", {{"items", rows}, {"name", "length"}, {"values", widths}});
}

/** One definition as the root. */
struct BuildBench : CollBench {
  BuildBench()
  {
    table = &building_table();
  }
  explicit BuildBench(const DefMaker &root) : BuildBench()
  {
    use_defs(*this, {&root});
  }
};

/** Gives @p b a root that runs the group `d1` twice: once itself, and once inside the group `d2`. The outputs of the
 * first come first. @p types are those of the outputs of d1. */
inline void use_two_depths(Bench &b, const DefMaker &d1, const std::vector<const char *> &types)
{
  const int count = int(types.size());
  DefMaker d2(*b.table, "d2"), root(*b.table, "d3");
  const auto forward = [&](DefMaker &to, const char *label) {
    const std::vector<std::string> from = to.group(label, count);
    for (int i = 0; i < count; i++) {
      to.out(types[i], from[i]);
    }
  };
  forward(d2, "d1");
  forward(root, "d1");
  forward(root, "d2");
  use_defs(b, {&d1, &d2, &root});
}

/** Whether two tables have the same rows but for their ids, of which they share none. Refs aren't compared. */
inline bool same_but_ids(const Collection &a, const Collection &b)
{
  bool same = a.size() == b.size() && a.draw_keys()->hash() == b.draw_keys()->hash() &&
              a.columns().size() == b.columns().size();
  for (int i = 0; same && i < int(a.columns().size()); i++) {
    const Collection::Column &x = a.columns()[i], &y = b.columns()[i];
    same = x.name == y.name && x.cells->type() == y.cells->type() &&
           (x.cells->type() == CellType::Ref || x.cells->hash() == y.cells->hash());
  }
  for (const PersistentId &id : a.ids()->all()) {
    same = same && b.ids()->all().index_of(id) < 0;
  }
  return same;
}

} // namespace ubertopo::test
