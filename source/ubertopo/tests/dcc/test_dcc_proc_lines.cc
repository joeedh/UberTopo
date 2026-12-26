/* The line of a road in a document: its nodes give the same curve and the same stations as a run without coredcc, also
 * after saving and loading (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road's line"). */

#include "proc_generated_rig.h"

#include "../support/shape_lines.h"
#include "../support/terrain_ground.h"

#include "ubertopo/dcc/proc/height_commands.h"

#include <set>

using namespace ubertopo;
using test::Heights;
using test::Turns;

namespace {

constexpr int64_t kMargin = 2;
constexpr double kSpacing = 5, kFollow = 40, kAbove = 0.5, kStations = 15;

/* The tile goes to 90 m on both sides. */
const Turns &road()
{
  static const Turns points = {{"a", -160, -40}, {"b", -30, -30, 70, 20}, {"c", 50, 60, 60, 0}, {"d", 190, 50}};
  return points;
}
Heights ground()
{
  return Heights(41, 41, [](int row, int column) { return 100 + test::hill(row, column) / 40; });
}

/* The nodes: 1 the ground, 2 to 5 the points, 6 the line, 7 its heights, 8 the stations. */
void run_plain(test::RoadBench &b)
{
  test::DefMaker d(*b.table, "d1");
  const std::string tile = d.add("terrain.grid", {{"heights", test::heights_value(ground(), *b.table)},
                                                  {"spacing", test::number(kSpacing)},
                                                  {"margin", test::whole(kMargin)}});
  std::string points = "none";
  for (const test::Turn &p : road()) {
    points = d.add("bend_point.add", {{"before", points},
                                      {"key", test::text_value(p.key.c_str())},
                                      {"x", test::number(p.x)},
                                      {"y", test::number(p.y)},
                                      {"radius", test::number(p.radius)},
                                      {"transition", test::number(p.transition)}});
  }
  const std::string flat = d.add("curve.alignment", {{"before", points}});
  const std::string curve =
      d.add("ground.follow",
            {{"terrain", tile}, {"curve", flat}, {"spacing", test::number(kFollow)}, {"above", test::number(kAbove)}});
  d.out("curve", curve);
  d.out("coll", test::add_line_stations(d, curve, kStations));
  test::use_defs(b, {&d});
  b.run_ok();
}

cd::Status make_nodes(cd::GraphEdit &g, const cd::PropValue &heights)
{
  const cd::NodeId grid{1}, line{6}, follow{7}, stations{8}, out{90};
  const auto real = [](double v) { return cd::PropValue::ofFloat(v); };
  CDCC_TRY(g.insertNode(node_state(1, "proc.terrain.grid")));
  CDCC_TRY(g.insertNode(node_state(6, "proc.curve.alignment")));
  CDCC_TRY(g.insertNode(node_state(7, "proc.ground.follow")));
  CDCC_TRY(g.insertNode(node_state(8, "proc.curve.stations")));
  CDCC_TRY(g.insertNode(node_state(90, cd::kGraphOutputType)));
  CDCC_TRY(g.setParam(grid, "heights", heights));
  CDCC_TRY(g.setLiteral(grid, "spacing", real(kSpacing)));
  CDCC_TRY(g.setLiteral(grid, "margin", cd::PropValue::ofInt(kMargin)));
  for (int i = 0; i < 4; i++) {
    const test::Turn &p = road()[size_t(i)];
    const cd::NodeId node{2 + i};
    CDCC_TRY(g.insertNode(node_state(2 + i, "proc.bend_point.add")));
    CDCC_TRY(g.setLiteral(node, "key", cd::PropValue::ofString(p.key.c_str())));
    CDCC_TRY(g.setLiteral(node, "x", real(p.x)));
    CDCC_TRY(g.setLiteral(node, "y", real(p.y)));
    CDCC_TRY(g.setLiteral(node, "radius", real(p.radius)));
    CDCC_TRY(g.setLiteral(node, "transition", real(p.transition)));
    if (i > 0) {
      CDCC_TRY(g.link({cd::NodeId{1 + i}, "items"}, {node, "before"}).status());
    }
  }
  CDCC_TRY(g.link({cd::NodeId{5}, "items"}, {line, "before"}).status());
  CDCC_TRY(g.link({grid, "terrain"}, {follow, "terrain"}).status());
  CDCC_TRY(g.link({line, "curve"}, {follow, "curve"}).status());
  CDCC_TRY(g.setLiteral(follow, "spacing", real(kFollow)));
  CDCC_TRY(g.setLiteral(follow, "above", real(kAbove)));
  CDCC_TRY(g.link({follow, "curve"}, {stations, "curve"}).status());
  CDCC_TRY(g.setLiteral(stations, "spacing", real(kStations)));
  cd::Result<int64_t> curve = g.addInterface(cd::SocketSide::Output, "curve", "proc.curve");
  CDCC_TRY(curve.status());
  cd::Result<int64_t> rows = g.addInterface(cd::SocketSide::Output, "stations", "proc.coll");
  CDCC_TRY(rows.status());
  CDCC_TRY(g.link({follow, "curve"}, {out, key(*curve)}).status());
  return g.link({stations, "items"}, {out, key(*rows)}).status();
}

/* The hashes of all outputs. A document has them in another order. */
std::string hashes_of(const proc::RunResult &r)
{
  std::set<std::string> sorted;
  for (const proc::Datum &v : r.outputs) {
    sorted.insert(test::hash_text(v.content_hash()));
  }
  std::string out;
  for (const std::string &h : sorted) {
    out += h + "\n";
  }
  return out;
}
/* Those of a graph in a document, or its error. */
std::string outputs_of(World &w, cd::BlockId graph)
{
  dcc::ProcBridge bridge(w.lib, w.table, w.snapshots);
  UT_CHECK(bridge.translate(w.lib.find(graph)));
  const dcc::ProcGraph &g = bridge.graph();
  proc::Cache cache;
  proc::RunOptions strict;
  strict.tier = proc::RunTier::Strict;
  proc::RunResult r;
  if (!proc::run(g.program, w.table, g.layout, g.values, proc::State(), cache, strict, r)) {
    return r.error.describe().c_str();
  }
  return hashes_of(r);
}

void test_same_as_without()
{
  World w(false);
  w.scene = *cd::newScene(w.lib, "Scene");
  w.ctx.setScene(w.scene);
  const Heights h = ground();
  const cd::PropValue values =
      cd::PropValue::ofBytes({reinterpret_cast<const uint8_t *>(h.z.data()), h.z.size() * sizeof(double)});
  const cd::BlockHandle samples = w.handle(
      w.run(dcc::kNewHeightsCommand,
            {{"rows", cd::PropValue::ofInt(h.rows)}, {"columns", cd::PropValue::ofInt(h.columns)}, {"values", values}})
          ->get("block"));
  const cd::PropValue heights = w.pointer(w.lib.get(samples)->id(), dcc::kHeightsType);
  const World::Shown road_line = w.add("road");
  const cd::BlockId graph = w.lib.get(road_line.graph)->id();
  UT_CHECK(w.edit(w.graph(road_line.graph), "Road", [&](cd::GraphEdit &g) { return make_nodes(g, heights); }));

  test::RoadBench plain;
  run_plain(plain);
  const std::string wanted = hashes_of(plain.r);
  UT_CHECK(plain.path(0).has_bends() && plain.path(0).heights().size() > 5 && plain.coll(1).size() > 20);
  UT_CHECK(test::is_text(outputs_of(w, graph), wanted.c_str()));

  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  UT_CHECK(test::is_text(outputs_of(loaded, graph), wanted.c_str()));

  /* what is refused names the node */
  UT_CHECK(w.edit(w.graph(road_line.graph), "Sharp",
                  [](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{3}, "radius", cd::PropValue::ofFloat(4)); }));
  const std::string error = outputs_of(w, graph);
  UT_CHECK(error.find("curve.alignment: the radius at the point \"b\" is 4 m") != std::string::npos);
  UT_CHECK(w.undo() && test::is_text(outputs_of(w, graph), wanted.c_str()));
}

} // namespace

int main()
{
  test_same_as_without();
  return ut_test_end();
}
