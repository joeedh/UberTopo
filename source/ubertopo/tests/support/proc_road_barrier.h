#pragma once

/* The graph data/proc/road_barrier.*: a road on uneven ground, with a crash barrier that follows it through a bend
 * (docs/plans/2026-12-30-sweep-arcs.md, "What the user writes"). Its copy in data/proc/kept/ keeps curve.chords. It
 * needs the ops of product_table(). */

#include "proc_curved_street.h"
#include "shape_sweeps.h"

namespace ubertopo::test {

namespace road_barrier {
/** The outputs. `kPlaces` has the stations of the posts, on the line of the road. */
enum Output { kTile, kRail, kPosts, kPlaces, kOutputs };
/** The barrier stands on the shoulder, from `kFrom` to `kTo` metres along the road. The first post stands `kAnchor`
 * metres after the start of the beam, and the last one about as far before its end. */
constexpr double kFrom = 60, kTo = 221, kSpacing = 2, kAnchor = 0.5, kShoulder = 1.5, kLane = 3.5;
/** Where the beam has its front, the valleys of the front and its back, as distances to the left of the line. */
constexpr double kFront = -4.6, kInner = -4.65, kBack = -4.68;
/** The top of the beam and of the posts, and the foot of the posts: above the line of the road. */
constexpr double kBeamTop = 0.75, kPostTop = 0.7, kPostFoot = -0.5;
} // namespace road_barrier

/** The barrier, a group: from the road's line and two distances, the beam, the posts, and their places on the line. */
inline DefMaker barrier_group()
{
  using namespace road_barrier;
  DefMaker d(product_table(), "d1");
  const std::string line = d.in("curve", "line"), from = d.in("float", "from"), to = d.in("float", "to");
  const std::string chords = d.add("curve.chords", {{"curve", line}, {"from", from}, {"to", to}});

  const SectionPoints beam = {{"b0", kBack, 0.44, "back"},  {"f0", kInner, 0.44, "beam"},
                              {"f1", kFront, 0.50, "beam"}, {"f2", kInner, 0.58, "beam"},
                              {"f3", kInner, 0.61, "beam"}, {"f4", kFront, 0.69, "beam"},
                              {"f5", kInner, kBeamTop, "beam"}, {"b1", kBack, kBeamTop, "back"}};
  const std::string section = add_section(d, beam, true, product_table());
  const std::string rail =
      d.add("sweep", {{"section", section}, {"curve", chords}, {"material", text_value("steel")}});
  const std::string origin = d.add("frame.make", {});
  d.out("coll", add_placed(d, add_prototype(d, add_checked(d, rail, true)), origin), "rail");

  Value exact;
  exact.type = product_table().find_type(shape::kSpreadType);
  exact.i = int64_t(0);
  const std::string places = d.add(
      "curve.stations",
      {{"curve", chords}, {"spacing", number(kSpacing)}, {"anchor", number(kAnchor)}, {"spread", exact}});
  /* a post stands behind the beam and touches it */
  const std::string bar = add_block(d, -0.05, -0.14, 0.1, 0.14, 1, kPostTop - kPostFoot);
  const std::string beside = add_axis(d, {0, kBack, kPostFoot}, {1, 0, 0}, {0, 0, 1});
  const std::string stands = d.add("place.turn", {{"items", places}, {"by", beside}});
  d.out("coll", add_instances(d, stands, add_prototype(d, add_checked(d, bar, true))), "posts");
  d.out("coll", places, "places");
  return d;
}

/** The definitions of road_barrier: the group and the root. */
inline std::vector<DefMaker> road_barrier_defs()
{
  using namespace road_barrier;
  const OpTable &t = product_table();
  DefMaker d(t, "d2");
  /* a tile of 200 m with hills of about 5 m */
  const Heights heights(25, 25, [](int row, int column) {
    return double(int64_t((20 + 3 * height_step(column + 5, 19) + 2 * height_step(row + 7, 14)) * 100 + 0.5)) / 100;
  });
  const std::string ground =
      d.add("terrain.grid", {{"heights", heights_value(heights, t)}, {"spacing", number(10)}, {"margin", whole(2)}});

  const auto turn = [](const char *key, double x, double y, double radius, double transition) {
    return std::vector<Value>{text_value(key), number(x), number(y), number(radius), number(transition)};
  };
  const Value points = product_list(shape::kBendPointType, {turn("a", -105, -40, 0, 0), turn("b", 20, -40, 55, 12),
                                                            turn("c", 84, 105, 0, 0)});
  const std::string flat = d.add("curve.alignment", {{"points", points}});
  const std::string line =
      d.add("ground.follow", {{"terrain", ground}, {"curve", flat}, {"spacing", number(40)}, {"above", number(0.5)}});

  std::string lanes = "none";
  const struct {
    const char *key;
    int side;
    double width, crossfall;
    const char *name, *material;
  } strips[] = {{"left", road::kLeft, kLane, -0.02, "lane", "asphalt"},
                {"left shoulder", road::kLeft, kShoulder, -0.04, "shoulder", "gravel"},
                {"right", road::kRight, kLane, -0.02, "lane", "asphalt"},
                {"right shoulder", road::kRight, kShoulder, -0.04, "shoulder", "gravel"}};
  for (const auto &s : strips) {
    Value side;
    side.type = t.find_type(road::kSideType);
    side.i = s.side;
    lanes = d.add("road.lane", {{"before", lanes},
                                {"key", text_value(s.key)},
                                {"side", side},
                                {"widths", product_list(road::kLaneWidthType,
                                                        {{text_value("0"), number(0), number(s.width)}})},
                                {"crossfall", number(s.crossfall)},
                                {"class", text_value(s.name)},
                                {"material", text_value(s.material)}});
  }
  const std::string corridor = d.add("corridor.fit", {{"terrain", ground}, {"curve", line}, {"lanes", lanes}});
  const std::string soil = d.add("terrain.body", {{"terrain", ground}, {"material", text_value("grass")}});
  const std::string body = d.add("corridor.place", {{"ground", soil}, {"corridor", corridor}});
  const std::string origin = d.add("frame.make", {});
  d.out("coll", add_placed(d, add_prototype(d, body), origin), "tile");

  const std::vector<std::string> barrier = d.group("d1", 3, {line, number(kFrom), number(kTo)});
  d.out("coll", barrier[0], "rail");
  d.out("coll", barrier[1], "posts");
  d.out("coll", barrier[2], "places");
  return {barrier_group(), d};
}

} // namespace ubertopo::test
