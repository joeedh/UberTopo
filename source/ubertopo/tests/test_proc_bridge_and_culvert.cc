/* The graph data/proc/bridge_and_culvert.* (docs/plans/2026-12-31-bridges/stage-4-culvert.md), without coredcc: a road over
 * two rivers, with a beam bridge over the wide one and a culvert for the narrow one. Its texts and hashes, its bodies, and
 * what is under the road, as it is and after changes of its inputs. */

#include "support/shape_curved.h"
#include "support/tile_bench.h"

#include "ubertopo/proc/nodes/place/assembly.h"

#include "litestl/util/task.h"

#include <cmath>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

enum Node { kBrookLine = 13, kRoadLine = 14, kCulvertRoom = 45, kFreeHeight = 72, kCulvert = 73 };
enum Output { kTile, kWater, kCulverts, kBridge, kCrossings };
/** The rows of the crossings, in the order of the road. */
enum Crossing { kRiver, kBrook };

struct BridgeAndCulvert : TileBench {
  BridgeAndCulvert() : TileBench("bridge_and_culvert") {}
  ObjectPtr body(int output) const
  {
    return placed(output).prototype(0).content().shared_object();
  }
  const AssemblyTables &bridge() const
  {
    return static_cast<const AssemblyTables &>(*r.outputs[kBridge].object());
  }
  ObjectPtr deck() const
  {
    Placements p;
    string why;
    UT_CHECK(view(bridge().name(0)) == "deck" &&
             read_placements(bridge().items(0), "items", PlacementRows::Instances, p, why));
    return p.prototype(0).content().shared_object();
  }
  /** `deck 1, piers 1`: the name of each table and the number of its rows. */
  std::string bridge_text() const
  {
    std::string out;
    for (int i = 0; i < bridge().size(); i++) {
      out += (i > 0 ? ", " : "") + std::string(view(bridge().name(i))) + " " +
             std::to_string(bridge().items(i).size());
    }
    return out;
  }
  double crossing(const char *column, int row) const
  {
    return rows(kCrossings).find(column)->number(row);
  }
  double width(int row) const
  {
    return crossing("to", row) - crossing("from", row);
  }
};

const Body &as_body(const ObjectPtr &object)
{
  return static_cast<const Body &>(*object);
}
std::string classes_of(const ObjectPtr &body)
{
  return classes_text(faces_of(as_body(body).k, as_body(body)));
}

/* Under the middle of both gaps, 1 m beside the road's line: the bed, the water above it, and the road above both. */
void check_places(const char *what, const BridgeAndCulvert &b)
{
  const shape::PlacedMesh tile = mesh_of(b.body(kTile)), water = mesh_of(b.body(kWater));
  const shape::PlacedMesh road[2] = {mesh_of(b.deck()), mesh_of(b.body(kCulverts))};
  const double least[2] = {2.8, 1.5};
  UT_CHECK(b.rows(kCrossings).size() == 2);
  for (const int row : {kRiver, kBrook}) {
    const FrameMatrix m = matrix_of(station_frame(b.rows(kCrossings), row));
    for (const double side : {-1, 1}) {
      const double own[3] = {0, side, 0};
      double at[3];
      m.point(own, at);
      const OnTop bed = top_at(tile, at[0], at[1]), surface = top_at(water, at[0], at[1]);
      const OnTop top = top_at(road[row], at[0], at[1]);
      printf("  %-20s the bed %.2f m, the water %.2f m, the road %.2f m\n", what, bed.z, surface.z, top.z);
      UT_CHECK(top.material == "asphalt" && surface.material == "water");
      /* the lanes fall by 2 cm in the first metre */
      UT_CHECK(std::fabs(top.z - (at[2] - 0.02)) < 0.01);
      UT_CHECK(std::fabs(surface.z - b.crossing("level", row)) < 0.02);
      UT_CHECK(top.z - surface.z > least[row] && bed.z < surface.z - 0.3);
    }
  }
}

/* ---- The texts ---- */

void test_texts()
{
  const std::string graph = read_file("bridge_and_culvert.graph.txt");
  const std::string values = read_file("bridge_and_culvert.values.txt");
  BridgeAndCulvert b;
  UT_CHECK(view(write_graph(b.program, *b.table, b.layout).text) == graph);
  UT_CHECK(view(write_values(b.program, *b.table, b.layout, b.values, hash_graph_text(graph))) == values);
  for (const int threads : {1, 3, 16}) {
    const litestl::task::ScopedBandCount bands(threads);
    b.cache.clear();
    b.run_ok();
    UT_CHECK(is_text(output_hashes(b.r), read_file("bridge_and_culvert.expected.txt").c_str()));
  }
}

/* ---- What is made ---- */

void test_as_it_is()
{
  BridgeAndCulvert b;
  b.run_ok();
  const Cells &keys = *b.rows(kCrossings).find("key");
  UT_CHECK(keys.text(kRiver) == "river" && keys.text(kBrook) == "river B");
  UT_CHECK(std::fabs(b.width(kRiver) - 18) < 0.3 && std::fabs(b.width(kBrook) - 6) < 0.3);
  UT_CHECK(is_text(classes_of(b.body(kTile)), "24 abutment 20 lane 20 shoulder 20 slope 2 terrain 1 terrain_bottom 4 "
                                              "terrain_side"));
  UT_CHECK(is_text(classes_of(b.body(kWater)), "12 water 12 water_bed 143 water_side"));
  UT_CHECK(is_text(classes_of(b.body(kCulverts)), "2 end 6 head wall 1 roof 42 slope 84 top"));
  UT_CHECK(is_text(classes_of(b.deck()), "24 bottom 16 edge 2 end 8 side 16 top"));
  UT_CHECK(is_text(b.bridge_text(), "deck 1, piers 1, left bar 1, left posts 9, right bar 1, right posts 9"));
  for (const ObjectPtr &body : {b.body(kTile), b.body(kWater), b.body(kCulverts), b.deck()}) {
    UT_CHECK(passes_body_check(as_body(body)));
  }
  check_places("as it is", b);
}

/* ---- Other values ---- */

Value line_of(const Turns &points)
{
  return turn_list(points, product_table());
}

void test_changes()
{
  BridgeAndCulvert b;
  b.run_ok();
  const double road = b.crossing("height", kBrook);
  /* a higher roof, for which the road goes up */
  b.give(kFreeHeight, "number", number(1.4)).give(kCulvertRoom, "room", number(2.1));
  b.run_ok();
  check_places("a higher roof", b);
  UT_CHECK(std::fabs(b.crossing("height", kBrook) - road - 0.6) < 0.01);
  UT_CHECK(b.runs("terrain.channel") == 0 && b.runs("water.river") == 0);

  b.give(kFreeHeight, "number", number(0.8)).give(kCulvertRoom, "room", number(1.5));
  b.param(kBrookLine, "points", line_of({{"a", 33, 70}, {"b", 25, 0, 60}, {"c", 31, -70}}));
  b.run_ok();
  check_places("another brook", b);
  b.param(kBrookLine, "points", line_of({{"a", 48, 70}, {"b", 40, 0, 60}, {"c", 46, -70}}));
  b.param(kRoadLine, "points", line_of({{"a", -130, 5}, {"b", 0, -12, 200}, {"c", 130, 10}}));
  b.run_ok();
  check_places("another road", b);
}

/* What a person may well try, and what the graph says then. */
void test_refused()
{
  BridgeAndCulvert b;
  b.give(kFreeHeight, "number", number(1.4));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "corridor.culvert: the culvert \"river B\": the road is too low for a roof at "
                                        "59.71 m. It has to be 0.26 m higher at 173.25 m along the road"));
  b.give(kFreeHeight, "number", number(0.8));
  b.param(kBrookLine, "points", line_of({{"a", 10, 70}, {"b", 40, 0, 60}, {"c", 75, -70}}));
  UT_CHECK(b.fails(ErrorCode::OpFailed, "corridor.culvert: the culvert \"river B\" is 13.75 m wide, and `most_width` "
                                        "allows 12 m"));
  b.give(kCulvert, "most_width", number(14));
  b.run_ok();
  check_places("a wide culvert", b);
}

} // namespace

int main()
{
  test_texts();
  test_as_it_is();
  test_changes();
  test_refused();
  return ut_test_end();
}
