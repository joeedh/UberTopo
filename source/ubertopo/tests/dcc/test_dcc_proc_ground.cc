/* Level ground and a line on the ground in a document (docs/plans/2026-12-28-small-site.md, stage 2): the nodes
 * terrain.level, terrain.level_along and ground.drape give the same as a run without coredcc, also after an edit, undo,
 * saving and loading. */

#include "proc_generated_rig.h"
#include "proc_graph_from_text.h"
#include "proc_list_edits.h"
#include "proc_terrain_proof.h"

#include "../support/ground_level.h"
#include "../support/proc_barriers_proof.h"

namespace {

/* Two places at different heights, and a drive from one of them that is laid on the ground. */
test::Heights ground()
{
  return test::hills(41, 41, 6, 17);
}
void use_ground(test::LevelBench &b)
{
  test::DefMaker d(*b.table, "d1");
  test::GroundOptions o;
  o.spacing = 2;
  o.margin = 2;
  const test::PlaceNodes places =
      test::add_places(d, {{"hut", -10, 6, 9, 7, 3, 30}, {"shed", 18, -12, 6, 5, 1.5, -20}});
  const std::string level = test::add_level(d, test::add_terrain(d, ground(), o), places, 0.6);
  const test::LevelLine line = {{{"a", -10, 6}, {"b", 5, 20}, {"c", 30, 22}}, 4, 1, 0.05};
  const std::string on_ground = d.add("ground.drape", {{"terrain", level},
                                                       {"curve", test::add_straight_line(d, line.points)},
                                                       {"step", test::number(1.5)},
                                                       {"above", test::number(0.05)}});
  const std::string made = test::add_level_along(d, level, on_ground, line, &places);
  d.out("terrain", made);
  d.out("float", test::other_output(made, "deepest_cut"));
  d.out("float", test::other_output(made, "highest_fill"));
  d.out("curve", on_ground);
  test::use_defs(b, {&d});
}

std::string outputs_of(World &w, cd::BlockId graph)
{
  dcc::ProcBridge bridge(w.lib, w.table, w.snapshots);
  if (!bridge.translate(w.lib.find(graph))) {
    return bridge.error().describe().c_str();
  }
  const dcc::ProcGraph &g = bridge.graph();
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  proc::RunResult r;
  if (!proc::run(g.program, w.table, g.layout, g.values, proc::State(), cache, strict, r)) {
    return r.error.describe().c_str();
  }
  return test::output_hashes(r);
}

/* The node of an op. */
int64_t node_of(const TextGraphs &t, const proc::OpTable &table, std::string_view op)
{
  for (const proc::Node &n : t.program.defs[t.program.root].nodes) {
    if (n.group < 0 && proc::view(table.op(n.op)->name) == op) {
      return n.id;
    }
  }
  UT_CHECK(false);
  return 0;
}

void test_document()
{
  test::LevelBench plain;
  use_ground(plain);
  plain.run_ok();
  const std::string wanted = test::output_hashes(plain.r);
  /* the outputs have the ids 901 to 904, which the document needs for a node */
  std::string text = str(proc::write_graph(plain.program, *plain.table, plain.layout).text);
  for (const char *line : {"\n  out 90", "\n  result 90"}) {
    for (size_t at = text.find(line); at != std::string::npos; at = text.find(line, at + 1)) {
      text[text.find('9', at)] = '7';
    }
  }
  const proc::Hash128 hash = proc::hash_graph_text(text);
  const std::string values = str(proc::write_values(plain.program, *plain.table, plain.layout, plain.values, hash));

  World w(false);
  w.scene = *cd::newScene(w.lib, "Scene");
  w.ctx.setScene(w.scene);
  const TextGraphs graphs = graphs_from_text(w, text);
  w.root = graphs.root();
  const cd::BlockId id = w.root.id;
  set_values(w, graphs, values, hash, cd::BlockId(), add_heights_block(w, ground()));
  w.history.clear();
  UT_CHECK(test::is_text(outputs_of(w, id), wanted.c_str()));

  const cd::NodeId along{node_of(graphs, w.table, "terrain.level_along")},
      level{node_of(graphs, w.table, "terrain.level")};
  UT_CHECK(w.edit(w.root, "Width", [&](cd::GraphEdit &g) { return g.setLiteral(along, "width", number(5)); }));
  const std::string wider = outputs_of(w, id);
  UT_CHECK(wider != wanted && wider.find("output 4") != std::string::npos);
  UT_CHECK(w.undo() && test::is_text(outputs_of(w, id), wanted.c_str()));

  /* what is refused names the node and the place */
  UT_CHECK(w.edit(w.root, "Slope", [&](cd::GraphEdit &g) { return g.setLiteral(level, "slope", number(0)); }));
  const std::string error = outputs_of(w, id);
  UT_CHECK(error.find("terrain.level: ") != std::string::npos);
  UT_CHECK(w.undo() && redo_inside(w, w.root) && test::is_text(outputs_of(w, id), error.c_str()));

  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file && test::is_text(outputs_of(loaded, id), error.c_str()));
  UT_CHECK(w.undo());
  const std::vector<uint8_t> good = w.save();
  World again(false);
  UT_CHECK(again.load(good) && test::is_text(outputs_of(again, id), wanted.c_str()));
}

} // namespace

int main()
{
  test_document();
  return ut_test_end();
}
