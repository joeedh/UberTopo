#pragma once

/* Lines of masts that are copies of finished assemblies, with wires between the copies
 * (docs/plans/2026-12-29-wires-between-copies.md): pieces of such graphs, and the graph data/proc/mast_line.*, which has
 * masts of two kinds in one line. All of it needs the ops of product_table(). */

#include "proc_barriers_proof.h"
#include "proc_gate.h"
#include "proc_join_equal.h"
#include "proc_poses.h"
#include "shape_paths.h"

#include <cstring>

namespace ubertopo::test {

/* ---- Pieces of a graph ---- */

/** Rows along a line through @p points. Their keys, for the copies, are the names of the corners. */
inline std::string add_line_places(DefMaker &d, const PathPoints &points, double spacing, bool closed = false)
{
  const OpTable &t = product_table();
  Value even;
  even.type = t.find_type(shape::kSpreadType);
  even.i = 1;
  const std::string curve =
      d.add("curve.polyline", {{"points", waypoint_list(points, t)}, {"closed", flag_value(closed)}});
  const std::string places =
      d.add("curve.stations", {{"curve", curve}, {"spacing", number(spacing)}, {"spread", even}});
  return copy_column(d, places, "corner", "key");
}
inline std::string add_without(DefMaker &d, const std::string &items, const char *column)
{
  return d.add("attr.remove",
               {{"items", items}, {"before", d.add("column_name.add", {{"name", text_value(column)}})}});
}

/** A mast with arms above each other that pan by one pose, and insulators on them. */
struct LineMast {
  double height = 8;
  int arms = 1;
  /** One insulator more on each arm. */
  bool middle = false;
  /** The insulators are attached to the arms and not only placed on them. */
  bool attached = false;
};
/** An assembly with the tables `poles`, `arms` and `insulators`. The insulators have the text column `slot`: which arm
 * and which place on it, `high/left`. An insulator has the connectors `wire`, `in` and `out`, a pole and an arm have
 * the connector `eye`. */
inline std::string add_line_mast(DefMaker &d, const LineMast &m)
{
  using List = std::vector<ConnectorEntry>;
  List on_pole = {{"high", "arm", {0.1, 0.1, m.height}}, {"eye", "eye", {0.2, 0.1, m.height - 2}}};
  if (m.arms == 2) {
    on_pole.push_back({"low", "arm", {0.1, 0.1, m.height - 1}});
  }
  List on_arm = {{"base", "base", {1.5, 0.1, 0}, {1, 0, 0}, {0, 0, -1}},
                 {"left", "insulator", {0.1, 0.1, 0}, {1, 0, 0}, {0, 0, -1}},
                 {"right", "insulator", {2.9, 0.1, 0}, {1, 0, 0}, {0, 0, -1}},
                 {"eye", "eye", {2.5, 0.1, 0}}};
  if (m.middle) {
    on_arm.push_back({"middle", "insulator", {0.8, 0.1, 0}, {1, 0, 0}, {0, 0, -1}});
  }
  const std::string pole = add_box_part(d, {0.2, 0.2, m.height}, 0, on_pole);
  const std::string arm = add_box_part(d, {3, 0.2, 0.2}, 0, on_arm);
  const std::string insulator = add_box_part(d, {0.1, 0.1, 0.5}, 0,
                                             {{"foot", "base", {0.05, 0.05, 0}, {1, 0, 0}, {0, 0, -1}},
                                              {"wire", "wire", {0.03, 0.07, 0.5}},
                                              {"in", "wire", {0, 0.05, 0.4}},
                                              {"out", "wire", {0.1, 0.05, 0.4}}});
  const std::string origin = d.add("place.points", {{"points", place_list({{"o"}}, product_table())}});
  const std::string poles = add_instances(d, origin, pole);
  const std::string heads = add_filter(d, add_connectors(d, poles), "connector_kind", "arm");
  const std::string arms = add_joint(d, add_instances(d, copy_column(d, heads, "connector", "arm"), arm), poles, "base",
                                     0, {{"name", text_value("pan")}});
  const std::string at = add_filter(d, add_connectors(d, arms), "connector_kind", "insulator");
  const std::string slots = d.add("column.join_text", {{"a", get_column(d, at, "arm")},
                                                       {"b", get_column(d, at, "connector")},
                                                       {"between", text_value("/")}});
  std::string insulators = add_instances(d, set_column(d, at, "slot", slots), insulator);
  if (m.attached) {
    insulators = add_mate(d, insulators, arms, "foot");
  }
  return add_tables(d, {{"poles", poles}, {"arms", arms}, {"insulators", insulators}});
}

/** The connectors @p connector of the table @p table of the copies, with the columns of their place after `mast_`. */
inline std::string add_line_ends(DefMaker &d, const std::string &copies, const std::string &places,
                                 const char *connector = "wire", const char *table = "insulators")
{
  /* without the frames, which would become mast_frame */
  return d.add("attr.join", {{"items", add_connectors(d, add_table_of(d, copies, table), connector)},
                             {"from", add_without(d, places, "frame")},
                             {"by", "copy_of"},
                             {"prefix", "mast_"}});
}
/** What two ends of a wire have equal: the mast after the first is that of the second, and the slot is the same. */
inline const ColumnNames kNextMast = {{"mast_next", "copy_of"}, {"slot", ""}};

inline std::string add_line_wires(DefMaker &d, const std::string &pairs, double sag = 0.5)
{
  return d.add("wire.span", {{"pairs", pairs}, {"sag", number(sag)}, {"radius", number(0.01)}});
}

/* ---- data/proc/mast_line.* ---- */

namespace mast_line {
/** The outputs. `kFree` and `kTowerFree` are the insulators without a wire to a next mast. */
constexpr int kPlaces = 0, kMasts = 1, kTowers = 2, kFree = 3, kTowerFree = 4, kEnds = 5, kTowerEnds = 6, kOutputs = 7;
} // namespace mast_line

/** The definitions: the plain mast, the tower, which has another arm below, the group that finds the ends of the wires,
 * and the root. */
inline std::vector<DefMaker> mast_line_defs()
{
  const OpTable &t = product_table();
  DefMaker mast(t, "d1"), tower(t, "d2"), ends(t, "d3"), d(t, "d4");
  mast.out("assembly", add_line_mast(mast, {8, 1}), "parts");
  tower.out("assembly", add_line_mast(tower, {10, 2, true, true}), "parts");
  const std::string copies = ends.in("assembly", "copies"), rows = ends.in("coll", "places");
  ends.out("coll", add_line_ends(ends, copies, rows), "ends");

  /* towers at two corners with no mast between them */
  std::string places = add_line_places(
      d, {{"a", 0, 0}, {"b", 80, 0, 1}, {"c", 105, 20, 3}, {"d", 170, 40, -2}, {"e", 175, 90}}, 40);
  const std::string turns = d.add("column.math", {{"a", get_column(d, places, "number")}, {"op", "mul"}, {"number", number(23)}});
  places = set_column(d, places, "pan", turns);
  const TextNumbers kinds = {{"", 0}, {"a", 0}, {"b", 1}, {"c", 1}, {"d", 0}, {"e", 0}};
  const std::string is_tower = d.add(
      "column.compare", {{"a", add_numbers(d, places, kinds, "key", t)}, {"op", "greater"}, {"number", number(0.5)}});
  const std::string of_towers = d.add("filter", {{"items", places}, {"flags", is_tower}});
  const std::string of_masts = rest_of(of_towers);
  const std::string masts = add_copies(d, d.group("d1", 1)[0], of_masts, {{"pan"}}, t);
  const std::string towers = add_copies(d, d.group("d2", 1)[0], of_towers, {{"pan", "pan", -1, 10}}, t);
  const std::string from_masts = d.group("d3", 1, {masts, of_masts})[0];
  const std::string from_towers = d.group("d3", 1, {towers, of_towers})[0];

  JoinOptions once;
  once.one_to_one = true;
  /* the same pairs of columns, one from an op */
  JoinOptions by_slot = once;
  by_slot.before = d.add("column_pair.add", {{"column", text_value("slot")}});
  JoinOptions with_ref = once;
  /* wire.span leaves out the columns that start with to_ */
  with_ref.ref = "next_end";
  const std::string mast_mast = add_equal_join(d, from_masts, from_masts, kNextMast, t, once);
  const std::string mast_tower = add_equal_join(d, rest_of(mast_mast), from_towers, kNextMast, t, once);
  const std::string tower_tower = add_equal_join(d, from_towers, from_towers, kNextMast, t, with_ref);
  const std::string tower_mast =
      add_equal_join(d, rest_of(tower_tower), from_masts, {{"mast_next", "copy_of"}}, t, by_slot);
  const auto with_wires = [&](std::string parts, const std::string &same, const std::string &other) {
    for (const auto &[name, pairs] : {std::pair("wires", same), std::pair("wires to the other kind", other)}) {
      parts = d.add("assembly.add", {{"before", parts}, {"name", text_value(name)}, {"items", add_line_wires(d, pairs)}});
    }
    return parts;
  };
  d.out("coll", places, "places");
  d.out("assembly", with_wires(masts, mast_mast, mast_tower), "masts");
  d.out("assembly", with_wires(towers, tower_tower, tower_mast), "towers");
  d.out("coll", rest_of(mast_tower), "free ends of the masts");
  d.out("coll", rest_of(tower_mast), "free ends of the towers");
  d.out("coll", from_masts, "ends on the masts");
  d.out("coll", from_towers, "ends on the towers");
  return {mast, tower, ends, d};
}

/** A run of the graph with its values. */
struct MastLineBench : PoseBench {
  MastLineBench()
  {
    table = &product_table();
    options.tier = RunTier::Strict;
    options.copy_row_keys = true;
    const std::vector<DefMaker> defs = mast_line_defs();
    use_defs(*this, {&defs[0], &defs[1], &defs[2], &defs[3]});
  }
};

/** The texts of the files `mast_line.NAME.txt`, by NAME: `graph`, `values` and `expected`. */
inline std::map<std::string, std::string> mast_line_files(MastLineBench &b)
{
  b.run_ok();
  const GraphText graph = write_graph(b.program, *b.table, b.layout);
  const string values = write_values(b.program, *b.table, b.layout, b.values, graph.hash);
  return {{"graph", graph.text.c_str()}, {"values", values.c_str()}, {"expected", output_hashes(b.r)}};
}
inline void write_mast_line_files(const std::string &folder)
{
  MastLineBench b;
  for (const auto &[name, text] : mast_line_files(b)) {
    FILE *f = fopen((folder + "/mast_line." + name + ".txt").c_str(), "wb");
    UT_CHECK(f && fwrite(text.data(), 1, text.size(), f) == text.size());
    if (f) {
      fclose(f);
    }
  }
}

} // namespace ubertopo::test
