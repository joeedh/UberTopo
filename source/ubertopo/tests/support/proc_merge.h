#pragma once

/* Pieces of a graph with `merge` (docs/plans/2026-12-29-merge-tables.md), and what its result has to be. */

#include "proc_copy_row_keys.h"
#include "proc_join_equal.h"

#include "ubertopo/proc/nodes/place/merge.h"
#include "ubertopo/proc/nodes/scatter/scatter_ops.h"

namespace ubertopo::test {

/** key_table() with `merge`, `attr.join_equal`, `assembly.table` and `random.value`. */
inline const OpTable &merge_table()
{
  static const OpTable table = [] {
    OpTable t = key_table();
    string why;
    UT_CHECK(add_assembly_table(t, why) && add_join_equal(t, why) && add_random_value(t, why) && add_merge(t, why));
    return t;
  }();
  return table;
}

inline std::string add_merged(DefMaker &d, const std::string &first, const std::string &second,
                              bool common_only = false)
{
  return d.add("merge", {{"first", first}, {"second", second}, {"common_only", flag_value(common_only)}});
}

/** One assembly of two, with @p prefix before the names of the second one. */
inline std::string add_joined_parts(DefMaker &d, const std::string &first, const std::string &second,
                                    const std::string &prefix = "")
{
  return d.add("assembly.merge", {{"first", first}, {"second", second}, {"prefix", text_value(prefix.c_str())}});
}

/** How `merged` differs from the rows of @p first and then those of @p second, in ids, draw keys and the columns that
 * both have; empty if not at all. Which columns it has otherwise isn't compared. */
inline std::string merge_difference(const Collection &merged, const Collection &first, const Collection &second)
{
  if (merged.size() != first.size() + second.size()) {
    return "another number of rows";
  }
  const Collection *const tables[2] = {&first, &second};
  for (int input = 0, start = 0; input < 2; start += tables[input++]->size()) {
    const Collection &table = *tables[input];
    RowMap rows;
    for (int row = 0; row < table.size(); row++) {
      rows.at.append(start + row);
      if (!((*merged.ids())[start + row] == (*table.ids())[row])) {
        return "another id in row " + std::to_string(start + row);
      }
      if (!((*merged.draw_keys())[start + row] == (*table.draw_keys())[row])) {
        return "another draw key in row " + std::to_string(start + row);
      }
    }
    for (const Collection::Column &c : table.columns()) {
      if (!tables[1 - input]->find(view(c.name))) {
        continue;
      }
      const Cells *cells = merged.find(view(c.name));
      if (!cells) {
        return std::string("no column ") + c.name.c_str();
      }
      for (const Collection::Column &m : merged.columns()) {
        string why;
        if (m.cells.get() == cells && take_rows(m.cells, rows, why)->hash() != c.cells->hash()) {
          return std::string("other values in ") + c.name.c_str();
        }
      }
    }
  }
  return "";
}

/** Tables of parts with different agreed columns. `arms` are only placed on their poles, and have `scale` and
 * `mirrored`. `jointed` are arms with a joint, and `copies` are poles that assembly.place copied to two places. */
struct PartTables {
  std::string places, poles, arms, jointed, copies;
  /** The two places of the copies. */
  std::string targets;
};
inline PartTables add_part_tables(DefMaker &d)
{
  PartTables p;
  const std::vector<ConnectorEntry> on_pole = {{"seat", "arm", {0, 0, 4}}, {"side", "lamp", {0, 1, 3}}};
  const std::vector<ConnectorEntry> on_arm = {{"base", "", {0, 0, 0}, {1, 0, 0}, {0, 0, -1}},
                                              {"tip", "lamp", {2, 0, 0}}};
  const std::string pole = add_part(d, 1, on_pole), arm = add_part(d, 2, on_arm);
  p.places = add_places(d, {{"a", 0, 0}, {"b", 10, 0, 30}});
  p.poles = add_instances(d, p.places, pole);
  const std::string seats = add_connectors(d, p.poles, "seat");
  p.arms = add_change(d, add_instances(d, seats, arm), [](Collection &items, const Collection *) {
    items = with_numbers(items, kScaleColumn, {2, 0.5});
    CellsBuilder flags(CellType::Bool, items.size());
    for (int row = 0; row < items.size(); row++) {
      flags.add_bool(row == 0);
    }
    string why;
    items = with_column(items, kMirroredColumn, flags.finish(why));
  });
  p.jointed = add_joint(d, add_instances(d, seats, arm), p.poles, "base", 15,
                        {{"name", text_value("pan")}, {"least", number(-20)}, {"most", number(70)}});
  p.targets = add_places(d, {{"n", 0, 50}, {"s", 0, 90}});
  const std::string copied = add_copies(d, add_tables(d, {{"poles", p.poles}}), p.targets, {}, merge_table());
  p.copies = add_table_of(d, copied, "poles");
  return p;
}

} // namespace ubertopo::test
