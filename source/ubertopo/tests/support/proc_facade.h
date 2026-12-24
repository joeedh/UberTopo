#pragma once

/* The openings of a facade as records, without geometry: the proof graph of plan 3
 * (docs/plans/2026-12-23-evaluator-core/proof.md), whose texts are data/proc/facade.*. The table of ops and what the
 * graph has to give, for the test that makes it in coredcc and for the one that runs its texts without. */

#include "proc_collections.h"
#include "proc_data.h"

#include <cmath>

namespace ubertopo::test {

/** `math.*`, the ops on collections, the list `wall` with `wall.rows`, and `switch.coll`. All are exact. */
inline OpTable make_facade_table()
{
  OpTable t;
  string why;
  UT_CHECK(add_number_ops(t, why) && add_compare_op(t, why) && add_collection_ops(t, why));
  TypeDef use;
  use.name = "wall_use";
  use.kind = TypeKind::Enum;
  use.items = Vector<string>{"street", "party"};
  const TypeId uses = t.add_type(use, why);
  ListDef wall;
  wall.name = "wall";
  wall.key = "key";
  wall.fields.append(FieldDef{"key", kInt, Value()});
  wall.fields.append(FieldDef{"use", uses, Value()});
  wall.fields.append(FieldDef{"width", kFloat, Value()});
  wall.fields.append(FieldDef{"storeys", kInt, Value()});
  const TypeId walls = t.add_list(wall, why);
  UT_CHECK(walls >= 0 && add_list_rows(t, walls, why) >= 0);
  UT_CHECK(t.add_switch(t.find_type(kCollType), why) >= 0);
  return t;
}
inline const OpTable &facade_table()
{
  static const OpTable table = make_facade_table();
  return table;
}

/** The outputs of the root, by the depth of the group that makes the records. */
constexpr int kFacades = 3;
constexpr const char *kFacadeNames[kFacades] = {"facade", "floor", "tower"};

inline const Collection &records_of(const RunResult &r, int facade)
{
  return static_cast<const Collection &>(*r.outputs[facade].object());
}

/** A column as text, or `none`. */
inline std::string column_text(const Collection &items, const char *name)
{
  const Cells *cells = items.find(name);
  return cells ? cells_text(*cells) : "none";
}

/** Whether a column has these floats, with an error of at most 1e-12. */
inline bool has_numbers(const Collection &items, const char *name, const std::vector<double> &want)
{
  const Cells *cells = items.find(name);
  bool good = cells && cells->type() == CellType::Float && cells->size() == int(want.size());
  for (int row = 0; good && row < cells->size(); row++) {
    good = std::fabs(cells->number(row) - want[row]) < 1e-12;
  }
  if (!good) {
    fprintf(stderr, "  %s: %s\n", name, column_text(items, name).c_str());
  }
  return good;
}

/** The lines of facade.expected.txt for the input `level`, 0 or 1. */
inline std::string facade_hashes(const RunResult &r, int level)
{
  std::string out;
  for (int i = 0; i < kFacades; i++) {
    string hash;
    append_hash(hash, r.outputs[i].content_hash());
    out += "level " + std::to_string(level) + " " + kFacadeNames[i] + " " + hash.c_str() + "\n";
  }
  return out;
}

/** With `level` 1: the 7 openings of the table in proof.md, the same three times but for their ids. */
inline void check_openings(const RunResult &r)
{
  UT_CHECK(r.outputs.size() == kFacades);
  if (r.outputs.size() != kFacades) {
    return;
  }
  std::set<PersistentId> ids;
  const std::string picks = column_text(records_of(r, 0), "window");
  for (int i = 0; i < kFacades; i++) {
    const Collection &c = records_of(r, i);
    UT_CHECK(is_text(names_text(c), "bay_number bay_parent bay_wall_bays bay_wall_key bay_wall_storeys bay_wall_usable "
                                    "bay_wall_use bay_wall_width bay_x number parent window z"));
    UT_CHECK(has_numbers(c, "bay_x", {2, 2, 5, 5, 8, 8, 3.4}));
    UT_CHECK(has_numbers(c, "z", {0.9, 3.9, 0.9, 3.9, 0.9, 3.9, 0.9}));
    UT_CHECK(is_text(column_text(c, "bay_wall_key"), "int 1 1 1 1 1 1 4"));
    UT_CHECK(is_text(column_text(c, "bay_number"), "int 0 0 1 1 2 2 0"));
    UT_CHECK(is_text(column_text(c, "number"), "int 0 1 0 1 0 1 0"));
    UT_CHECK(is_text(column_text(c, "window"), picks.c_str()));
    for (const PersistentId &id : c.ids()->all()) {
      ids.insert(id);
    }
  }
  UT_CHECK(ids.size() == 7 * kFacades);
}

/** With `level` 0: the three walls on the street, as they are in the list. */
inline void check_walls(const RunResult &r)
{
  UT_CHECK(r.outputs.size() == kFacades);
  for (int i = 0; i < int(r.outputs.size()); i++) {
    const Collection &c = records_of(r, i);
    UT_CHECK(is_text(names_text(c), "key storeys use width"));
    UT_CHECK(is_text(column_text(c, "key"), "int 1 3 4") && is_text(column_text(c, "use"), "string street street street"));
    UT_CHECK(is_text(column_text(c, "storeys"), "int 2 3 1") && has_numbers(c, "width", {10, 1.2, 6.8}));
  }
}

/** The window of each opening, by its id. */
inline std::map<PersistentId, std::string> windows_by_id(const Collection &items)
{
  std::map<PersistentId, std::string> out;
  const Cells *windows = items.find("window");
  UT_CHECK(windows != nullptr);
  for (int row = 0; windows && row < items.size(); row++) {
    out[(*items.ids())[row]] = std::string(windows->text(row));
  }
  return out;
}
/** Whether all openings of @p before are in @p now with their windows. */
inline bool keeps_windows(const std::map<PersistentId, std::string> &before, const std::map<PersistentId, std::string> &now)
{
  bool all = before.size() > 0;
  for (const auto &[id, window] : before) {
    const auto it = now.find(id);
    all = all && it != now.end() && it->second == window;
  }
  return all;
}

} // namespace ubertopo::test
