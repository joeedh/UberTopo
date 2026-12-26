/* A road that is fitted to the ground and cut into it, in a document: its nodes give the same lanes, the same corridor
 * and the same body as a run without coredcc, also after saving and loading
 * (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"). */

#include "proc_generated_rig.h"

#include "../support/placed_road.h"

#include "ubertopo/dcc/proc/height_commands.h"

#include <set>

using namespace ubertopo;
using test::Heights;
using test::Turns;

namespace {

constexpr int64_t kMargin = 6;
constexpr int64_t kBlock = 4;
constexpr double kSpacing = 5, kFollow = 60, kAbove = 0.4, kStep = 60, kDepth = 40;

/* The tile goes to 70 m on both sides. */
const Turns &road_points()
{
  static const Turns points = {{"a", -120, -40}, {"b", 0, -20, 80, 20}, {"c", 130, 60}};
  return points;
}
Heights ground()
{
  return Heights(41, 41, [](int row, int column) { return 100 + test::hill(row, column) / 40; });
}
/* The first one gets its widths as a parameter, and the second one has them from two nodes. */
const test::LanesOf &lanes()
{
  static const test::LanesOf all = {{"left", ubertopo::road::kLeft, {{0, 3.5}, {90, 3.5}, {110, 5}}},
                                    {"right", ubertopo::road::kRight, {{0, 4}, {120, 3}}, -0.03, "lane", "concrete"}};
  return all;
}

/* The nodes: 1 the ground, 2 to 4 the points, 5 the line, 6 its heights, 7 the left lane, 8 and 9 the widths of the
 * right one, 10 that lane, 11 the corridor, 12 the body of the ground, 13 the road in it. */
void run_plain(test::RoadBench &b)
{
  test::DefMaker d(*b.table, "d1");
  const std::string tile = d.add("terrain.grid", {{"heights", test::heights_value(ground(), *b.table)},
                                                  {"spacing", test::number(kSpacing)},
                                                  {"margin", test::whole(kMargin)}});
  std::string points = "none";
  for (const test::Turn &p : road_points()) {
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
  const std::string left = test::add_lanes(d, {lanes()[0]});
  std::string widths = "none";
  for (size_t i = 0; i < 2; i++) {
    const test::WidthAt &w = lanes()[1].widths[i];
    widths = d.add("lane_width.add", {{"before", widths},
                                      {"key", test::text_value(std::to_string(i).c_str())},
                                      {"distance", test::number(w.distance)},
                                      {"width", test::number(w.width)}});
  }
  const std::string both = d.add("road.lane", {{"before", left},
                                               {"key", test::text_value("right")},
                                               {"side", test::side_value(ubertopo::road::kRight)},
                                               {"crossfall", test::number(-0.03)},
                                               {"material", test::text_value("concrete")},
                                               {"widths_before", widths}});
  test::FitOptions fit;
  fit.step = kStep;
  d.out("lanes", both);
  const std::string corridor = test::add_fit(d, tile, curve, both, fit);
  d.out("corridor", corridor);
  test::PlaceCase in;
  in.block = kBlock;
  in.depth = kDepth;
  const std::string placed = test::add_place(d, test::add_ground_for(d, tile, in), corridor);
  d.out("body", placed);
  d.out("coll", test::other_output(placed, "faces"));
  test::use_defs(b, {&d});
  b.run_ok();
}

cd::PropValue text(const std::string &v)
{
  return cd::PropValue::ofString(v.c_str());
}
cd::PropValue real(double v)
{
  return cd::PropValue::ofFloat(v);
}
/* The parameter `widths`. */
cd::PropValue width_rows(const std::vector<test::WidthAt> &widths)
{
  litestl::util::Vector<cd::PropValue> rows;
  for (size_t i = 0; i < widths.size(); i++) {
    litestl::util::Vector<cd::PropValue::Field> fields;
    fields.append({"key", text(std::to_string(i))});
    fields.append({"distance", real(widths[i].distance)});
    fields.append({"width", real(widths[i].width)});
    rows.append(cd::PropValue::ofStruct(std::move(fields)));
  }
  return cd::PropValue::ofList(std::move(rows));
}

cd::Status make_nodes(cd::GraphEdit &g, const cd::PropValue &heights)
{
  const cd::NodeId grid{1}, line{5}, follow{6}, left{7}, right{10}, fit{11}, body{12}, place{13}, out{90};
  const std::pair<int, const char *> nodes[] = {
      {1, "proc.terrain.grid"},    {2, "proc.bend_point.add"}, {3, "proc.bend_point.add"}, {4, "proc.bend_point.add"},
      {5, "proc.curve.alignment"}, {6, "proc.ground.follow"},  {7, "proc.road.lane"},      {8, "proc.lane_width.add"},
      {9, "proc.lane_width.add"},  {10, "proc.road.lane"},     {11, "proc.corridor.fit"},  {12, "proc.terrain.body"},
      {13, "proc.corridor.place"}, {90, cd::kGraphOutputType}};
  for (const auto &[id, type] : nodes) {
    CDCC_TRY(g.insertNode(node_state(id, type)));
  }
  CDCC_TRY(g.setParam(grid, "heights", heights));
  CDCC_TRY(g.setLiteral(grid, "spacing", real(kSpacing)));
  CDCC_TRY(g.setLiteral(grid, "margin", cd::PropValue::ofInt(kMargin)));
  for (int i = 0; i < 3; i++) {
    const test::Turn &p = road_points()[size_t(i)];
    const cd::NodeId node{2 + i};
    CDCC_TRY(g.setLiteral(node, "key", text(p.key)));
    CDCC_TRY(g.setLiteral(node, "x", real(p.x)));
    CDCC_TRY(g.setLiteral(node, "y", real(p.y)));
    CDCC_TRY(g.setLiteral(node, "radius", real(p.radius)));
    CDCC_TRY(g.setLiteral(node, "transition", real(p.transition)));
    if (i > 0) {
      CDCC_TRY(g.link({cd::NodeId{1 + i}, "items"}, {node, "before"}).status());
    }
  }
  CDCC_TRY(g.link({cd::NodeId{4}, "items"}, {line, "before"}).status());
  CDCC_TRY(g.link({grid, "terrain"}, {follow, "terrain"}).status());
  CDCC_TRY(g.link({line, "curve"}, {follow, "curve"}).status());
  CDCC_TRY(g.setLiteral(follow, "spacing", real(kFollow)));
  CDCC_TRY(g.setLiteral(follow, "above", real(kAbove)));

  CDCC_TRY(g.setLiteral(left, "key", text("left")));
  CDCC_TRY(g.setParam(left, "side", text("left")));
  CDCC_TRY(g.setParam(left, "widths", width_rows(lanes()[0].widths)));
  for (int i = 0; i < 2; i++) {
    const test::WidthAt &w = lanes()[1].widths[size_t(i)];
    const cd::NodeId node{8 + i};
    CDCC_TRY(g.setLiteral(node, "key", text(std::to_string(i))));
    CDCC_TRY(g.setLiteral(node, "distance", real(w.distance)));
    CDCC_TRY(g.setLiteral(node, "width", real(w.width)));
  }
  CDCC_TRY(g.link({cd::NodeId{8}, "items"}, {cd::NodeId{9}, "before"}).status());
  CDCC_TRY(g.link({cd::NodeId{9}, "items"}, {right, "widths_before"}).status());
  CDCC_TRY(g.link({left, "lanes"}, {right, "before"}).status());
  CDCC_TRY(g.setLiteral(right, "key", text("right")));
  CDCC_TRY(g.setParam(right, "side", text("right")));
  CDCC_TRY(g.setLiteral(right, "crossfall", real(-0.03)));
  CDCC_TRY(g.setLiteral(right, "material", text("concrete")));

  CDCC_TRY(g.link({grid, "terrain"}, {fit, "terrain"}).status());
  CDCC_TRY(g.link({follow, "curve"}, {fit, "curve"}).status());
  CDCC_TRY(g.link({right, "lanes"}, {fit, "lanes"}).status());
  CDCC_TRY(g.setLiteral(fit, "step", real(kStep)));
  CDCC_TRY(g.link({grid, "terrain"}, {body, "terrain"}).status());
  CDCC_TRY(g.setLiteral(body, "block", cd::PropValue::ofInt(kBlock)));
  CDCC_TRY(g.setLiteral(body, "material", text(test::GroundOptions().material)));
  CDCC_TRY(g.setLiteral(body, "depth", real(kDepth)));
  CDCC_TRY(g.link({body, "body"}, {place, "ground"}).status());
  CDCC_TRY(g.link({fit, "corridor"}, {place, "corridor"}).status());
  cd::Result<int64_t> made = g.addInterface(cd::SocketSide::Output, "lanes", "proc.lanes");
  CDCC_TRY(made.status());
  cd::Result<int64_t> corridor = g.addInterface(cd::SocketSide::Output, "corridor", "proc.corridor");
  CDCC_TRY(corridor.status());
  CDCC_TRY(g.link({right, "lanes"}, {out, key(*made)}).status());
  cd::Result<int64_t> placed = g.addInterface(cd::SocketSide::Output, "body", "proc.body");
  CDCC_TRY(placed.status());
  cd::Result<int64_t> faces = g.addInterface(cd::SocketSide::Output, "faces", "proc.coll");
  CDCC_TRY(faces.status());
  CDCC_TRY(g.link({place, "body"}, {out, key(*placed)}).status());
  CDCC_TRY(g.link({place, "faces"}, {out, key(*faces)}).status());
  return g.link({fit, "corridor"}, {out, key(*corridor)}).status();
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
  const World::Shown shown = w.add("road");
  const cd::BlockId graph = w.lib.get(shown.graph)->id();
  UT_CHECK(w.edit(w.graph(shown.graph), "Road", [&](cd::GraphEdit &g) { return make_nodes(g, heights); }));

  test::RoadBench plain;
  run_plain(plain);
  const std::string wanted = hashes_of(plain.r);
  const test::Corridor &c = static_cast<const test::Corridor &>(*plain.r.outputs[1].object());
  UT_CHECK(c.strips() == 4 && c.stations.size() > 1);
  UT_CHECK(std::count(wanted.begin(), wanted.end(), '\n') == 4);
  UT_CHECK(test::is_text(outputs_of(w, graph), wanted.c_str()));

  const std::vector<uint8_t> file = w.save();
  World loaded(false);
  UT_CHECK(loaded.load(file) && loaded.save() == file);
  UT_CHECK(test::is_text(outputs_of(loaded, graph), wanted.c_str()));

  /* what is refused names the op, and the document can go back */
  UT_CHECK(w.edit(w.graph(shown.graph), "Far above",
                  [](cd::GraphEdit &g) { return g.setLiteral(cd::NodeId{6}, "above", real(35)); }));
  const std::string error = outputs_of(w, graph);
  UT_CHECK(error.find("corridor.fit: the right slope doesn't meet the ground within 40 m") != std::string::npos);
  UT_CHECK(w.undo() && test::is_text(outputs_of(w, graph), wanted.c_str()));
}

} // namespace

int main()
{
  test_same_as_without();
  return ut_test_end();
}
