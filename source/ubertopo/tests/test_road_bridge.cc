/* gen/road/bridge: the ops corridor.deck, corridor.supports and corridor.edge (docs/design/procedural-bridges.md),
 * without coredcc. */

#include "support/gap_roads.h"
#include "support/placed_road.h"

#include <algorithm>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

/** The numbers of the ops. An empty gap means all of them. */
struct BridgeNumbers {
  std::string gap;
  double thickness = 0.8, edge_width = 0.4, edge_height = 0.3;
  double most_span = 20, length = 1, below = 0.3;
};

/** The outputs: 0 the deck, 1 its body with the full check, 2 the piers, and 3 the corridor. */
struct BridgeBench : RoadBench {
  BridgeBench(const RoadCase &c, const BridgeNumbers &n = {}, bool other_terrain = false)
  {
    DefMaker d(*table, "d1");
    const RoadNodes road = add_road(d, c);
    const std::string shape = d.add("corridor.deck", {{"corridor", road.corridor},
                                                      {"thickness", number(n.thickness)},
                                                      {"edge_width", number(n.edge_width)},
                                                      {"edge_height", number(n.edge_height)},
                                                      {"gap", text_value(n.gap.c_str())}});
    Value solid;
    solid.type = table->find_type("occupancy");
    solid.i = 1;
    const std::string body =
        d.add("body.finish", {{"shape", shape}, {"inside", solid}, {"check", check_value(true)}});
    std::string terrain = road.terrain;
    if (other_terrain) {
      terrain = d.add("terrain.grid", {{"heights", heights_value(level(9), line_table())},
                                       {"spacing", number(c.spacing)},
                                       {"margin", whole(c.margin)}});
    }
    const std::string piers = d.add("corridor.supports", {{"corridor", road.corridor},
                                                          {"terrain", terrain},
                                                          {"most_span", number(n.most_span)},
                                                          {"thickness", number(n.thickness)},
                                                          {"pier_length", number(n.length)},
                                                          {"below", number(n.below)},
                                                          {"gap", text_value(n.gap.c_str())}});
    d.out("shape", shape);
    d.out("body", body);
    d.out("coll", piers);
    d.out("corridor", road.corridor);
    use_defs(*this, {&d});
  }
  const Shape &deck() const
  {
    return shape(0);
  }
  const Collection &piers() const
  {
    return coll(2);
  }
  const Corridor &corridor() const
  {
    return static_cast<const Corridor &>(*r.outputs[3].object());
  }
};

/** corridor.edge alone, as the output 0. */
struct EdgeBench : RoadBench {
  EdgeBench(const RoadCase &c, const char *gap, int side, double beside = 0.2, double height = 0.3)
  {
    DefMaker d(*table, "d1");
    d.out("curve", d.add("corridor.edge", {{"corridor", add_road(d, c).corridor},
                                           {"gap", text_value(gap)},
                                           {"side", side_value(side)},
                                           {"beside", number(beside)},
                                           {"height", number(height)}}));
    use_defs(*this, {&d});
  }
};

bool is_near(double value, double wanted, double tolerance = 2e-4)
{
  if (std::fabs(value - wanted) <= tolerance) {
    return true;
  }
  fprintf(stderr, "  got: %.6f, wanted: %.6f\n", value, wanted);
  return false;
}

/** `river/1 river 1 at 112.00, 2.83 high, 11.00 wide` for each pier, with lines between them. */
std::string piers_text(const Collection &piers)
{
  std::string out;
  for (int i = 0; i < piers.size(); i++) {
    char numbers[100];
    snprintf(numbers, sizeof numbers, " %d at %.2f, %.3f high, %.2f wide", int(piers.find("number")->whole(i)),
             piers.find("distance")->number(i), piers.find("height")->number(i), piers.find("width")->number(i));
    out += (i > 0 ? "\n" : "") + std::string(piers.find("key")->text(i)) + " " +
           std::string(piers.find("gap")->text(i)) + numbers;
  }
  return out;
}

/** A road over hills with a bend in its gap and a left lane that gets wider. */
RoadCase widening_bend()
{
  RoadCase c = curved();
  c.above = 2;
  c.lanes[0].widths = {{0, 3.5}, {200, 6}};
  c.fit.gaps = GapsOf{{"river", 118, 150}};
  return c;
}

/* ---- The deck ---- */

/** The road is 13 m high, with its line at y = 20, and the distance is x + 150. */
void test_straight_deck()
{
  BridgeBench b(straight_with_gaps());
  b.run_ok(); /* with the full check of the body */
  const Shape &deck = b.deck();
  /* two pieces over the river, one over the path, and one more at each end of both */
  UT_CHECK(is_text(counts_text(deck.faces(), "class"), "42 bottom 28 edge 4 end 14 side 28 top"));
  UT_CHECK(is_text(counts_text(deck.faces(), "material"), "14 asphalt 88 concrete 14 gravel"));
  UT_CHECK(deck.places()->size() == 9 * 16);
  UT_CHECK(deck.spaces().size() == 2);
  UT_CHECK(deck.spaces().find("number")->whole(0) == 0 && deck.spaces().find("number")->whole(1) == 1);
  UT_CHECK(b.body(1).k.regions.live_count() == 3);

  const auto has = [&](double x, double y, double z) {
    for (int i = 0; i < deck.places()->size(); i++) {
      const shape::StepPoint &p = (*deck.places())[i];
      if (std::fabs(p.x * shape::kStep - x) < 2e-4 && std::fabs(p.y * shape::kStep - y) < 2e-4 &&
          std::fabs(p.z * shape::kStep - z) < 2e-4)
      {
        return true;
      }
    }
    fprintf(stderr, "  no point at %g %g %g\n", x, y, z);
    return false;
  };
  /* where the gap begins: the road's middle, the edges of the lanes, and the slab under them */
  UT_CHECK(has(-50, 20, 13) && has(-50, 23.5, 12.93) && has(-50, 25.5, 12.85) && has(-50, 14.5, 12.85));
  UT_CHECK(has(-50, 20, 12.2) && has(-50, 25.5, 12.05));
  /* the raised edges */
  UT_CHECK(has(-50, 25.5, 13.15) && has(-50, 25.9, 13.15) && has(-50, 25.9, 12.05) && has(-50, 14.1, 13.15));
  /* 5 cm inside the abutments, where the lanes are 2 cm lower */
  UT_CHECK(has(-50.05, 20, 12.98) && has(-50.05, 20, 12.2) && has(-25.95, 20, 12.98));
  UT_CHECK(has(29.95, 25.5, 12.83) && has(40.05, 25.5, 12.83));
}

/** The middle of each lane's piece, as the mean of its corners, compared with the road. */
void test_deck_in_a_bend()
{
  BridgeBench b(widening_bend());
  b.run_ok();
  const Shape &deck = b.deck();
  UT_CHECK(is_text(counts_text(deck.faces(), "class"), "132 bottom 88 edge 2 end 44 side 88 top"));
  UT_CHECK(is_text(hash_text(deck.places()->hash()), "aa3d8fdde6cb31b1bbe8f4cfec90d876"));
  const Corridor &c = b.corridor();
  const RoadPlaces places(c);
  const double from = c.gaps()[0].from, to = c.gaps()[0].to;
  constexpr int kPieces = 20;
  double beside = 0, up = 0;
  int looked_at = 0, lane = 0;
  for (int f = 0; f < deck.faces().size(); f++) {
    if (deck.face_class(f) != "top") {
      continue;
    }
    const road::Border &right = c.borders[c.edge(kRight) + lane], &left = c.borders[c.edge(kRight) + lane + 1];
    lane = (lane + 1) % 4;
    const int row = int(deck.faces().find("number")->whole(f));
    if (row == 0 || row > kPieces) {
      continue; /* inside an abutment */
    }
    double x = 0, y = 0, z = 0;
    const int *corners = deck.loops()->points(deck.loops()->first_loop(f));
    for (int i = 0; i < 4; i++) {
      const shape::StepPoint &p = (*deck.places())[corners[i]];
      x += p.x * kStepSize / 4;
      y += p.y * kStepSize / 4;
      z += p.z * kStepSize / 4;
    }
    const double s = from + (to - from) * (row - 0.5) / kPieces;
    const Spot on_road = places.at(s, (right.offset.eval(s) + left.offset.eval(s)) / 2);
    beside = std::max(beside, std::hypot(on_road.x - x, on_road.y - y));
    up = std::max(up, std::fabs((right.height.eval(s) + left.height.eval(s)) / 2 * kStepSize - z));
    looked_at++;
  }
  UT_CHECK(looked_at == 4 * kPieces);
  UT_CHECK(is_near(beside, 0, 0.0055) && is_near(up, 0, 0.0055));
}

void test_one_gap()
{
  BridgeNumbers n;
  n.gap = "path";
  n.most_span = 5;
  BridgeBench b(straight_with_gaps(), n);
  b.run_ok();
  UT_CHECK(is_text(counts_text(b.deck().faces(), "class"), "18 bottom 12 edge 2 end 6 side 12 top"));
  /* the number of the gap in the corridor, also without the other one */
  UT_CHECK(b.deck().spaces().size() == 1 && b.deck().spaces().find("number")->whole(0) == 1);
  UT_CHECK(is_text(piers_text(b.piers()), "path/1 path 1 at 185.00, 2.825 high, 11.00 wide"));
}

void test_without_gaps()
{
  BridgeBench b(straight(13));
  b.run_ok();
  UT_CHECK(b.deck().faces().size() == 0 && b.deck().spaces().size() == 0 && b.piers().size() == 0);
}

/* ---- The piers ---- */

/** The ground is 10 m high. The top of a pier is in the middle between the lowest place of the lanes above it and the
 * highest one of the slab's lower side, which are 12.85 m and 12.2 m high. */
void test_piers()
{
  BridgeBench b(straight_with_gaps());
  b.run_ok();
  /* the path is too short for one */
  UT_CHECK(is_text(piers_text(b.piers()), "river/1 river 1 at 112.00, 2.825 high, 11.00 wide"));
  FrameMatrix m = matrix_of(station_frame(b.piers(), 0));
  UT_CHECK(is_near(m.m[0][3], -38) && is_near(m.m[1][3], 20) && is_near(m.m[2][3], 9.7));
  UT_CHECK(is_near(m.m[0][0], 1) && is_near(m.m[1][1], 1) && is_near(m.m[2][2], 1));

  BridgeNumbers n;
  n.most_span = 5;
  BridgeBench many(straight_with_gaps(), n);
  many.run_ok();
  UT_CHECK(is_text(piers_text(many.piers()), "river/1 river 1 at 104.80, 2.825 high, 11.00 wide\n"
                                             "river/2 river 2 at 109.60, 2.825 high, 11.00 wide\n"
                                             "river/3 river 3 at 114.40, 2.825 high, 11.00 wide\n"
                                             "river/4 river 4 at 119.20, 2.825 high, 11.00 wide\n"
                                             "path/1 path 1 at 185.00, 2.825 high, 11.00 wide"));

  /* The lanes fall by 7 cm to the shoulder and by 1 cm more in its first 25 cm. That is 0.8 of this thin slab. */
  n = {};
  n.thickness = 0.1;
  BridgeBench thin(straight_with_gaps(), n);
  thin.run_ok();
  UT_CHECK(is_text(piers_text(thin.piers()), "river/1 river 1 at 112.00, 3.210 high, 7.50 wide"));

  /* The lower side of this slab touches the ground, so nothing has to carry it. */
  n.thickness = 3;
  BridgeBench thick(straight_with_gaps(), n);
  thick.run_ok();
  UT_CHECK(thick.piers().size() == 0);
}

void test_piers_in_a_bend()
{
  BridgeNumbers n;
  n.most_span = 8;
  BridgeBench b(widening_bend(), n);
  b.run_ok();
  UT_CHECK(is_text(piers_text(b.piers()), "river/1 river 1 at 126.00, 2.194 high, 12.71 wide\n"
                                          "river/2 river 2 at 134.00, 2.131 high, 12.85 wide\n"
                                          "river/3 river 3 at 142.00, 2.004 high, 12.98 wide"));
  const FrameMatrix m = matrix_of(station_frame(b.piers(), 1));
  UT_CHECK(is_near(m.m[0][3], -28.5371) && is_near(m.m[1][3], -21.6214) && is_near(m.m[2][3], 100.4101));
  UT_CHECK(is_near(m.m[0][0], 0.86108) && is_near(m.m[1][0], 0.50847) && is_near(m.m[2][0], 0));
}

/* ---- The line along an edge ---- */

void test_edges()
{
  for (const int side : {kLeft, kRight}) {
    EdgeBench b(straight_with_gaps(), "river", side);
    b.run_ok();
    const Path &line = b.path(0);
    UT_CHECK(is_text(keys_text(line), "0 1 2"));
    UT_CHECK(line.size() == 3 && !line.closed());
    for (int i = 0; i < line.size(); i++) {
      UT_CHECK(is_near(line.x(i), -50 + 12 * i) && is_near(line.y(i), side == kLeft ? 25.7 : 14.3));
      UT_CHECK(is_near(line.z(i), 13.15));
    }
  }
  /* on the lanes */
  EdgeBench inside(straight_with_gaps(), "path", kLeft, -2, 0);
  inside.run_ok();
  const Path &line = inside.path(0);
  UT_CHECK(line.size() == 2 && is_near(line.x(0), 30) && is_near(line.y(0), 23.5) && is_near(line.z(0), 12.85));
}

/* ---- Ids ---- */

using Ids = std::set<PersistentId>;
Ids set_of(const IdArray &ids)
{
  return Ids(ids.all().begin(), ids.all().end());
}

void test_ids()
{
  BridgeNumbers n;
  n.most_span = 5;
  BridgeBench b(straight_with_gaps(), n);
  b.run_ok();
  const Ids faces = set_of(*b.deck().faces().ids()), points = set_of(*b.deck().point_ids());
  const Ids piers = set_of(*b.piers().ids());
  UT_CHECK(faces.size() == 116 && points.size() == 144 && piers.size() == 5);

  BridgeBench moved(straight_with_gaps({{"river", 101, 125}, {"path", 180, 190}}), n);
  moved.run_ok();
  UT_CHECK(set_of(*moved.deck().faces().ids()) == faces && set_of(*moved.deck().point_ids()) == points);
  UT_CHECK(set_of(*moved.piers().ids()) == piers);

  BridgeBench more(straight_with_gaps({{"ditch", 70, 74}, {"river", 100, 124}, {"path", 180, 190}}), n);
  more.run_ok();
  const Ids more_faces = set_of(*more.deck().faces().ids()), more_piers = set_of(*more.piers().ids());
  UT_CHECK(more_faces.size() == 116 + 50 && more_piers.size() == 5);
  UT_CHECK(std::includes(more_faces.begin(), more_faces.end(), faces.begin(), faces.end()));
  UT_CHECK(more_piers == piers);
}

/* ---- Errors ---- */

void test_errors()
{
  const auto refuses = [](const RoadCase &c, const auto &change, const char *part) {
    BridgeNumbers n;
    change(n);
    return BridgeBench(c, n).fails(ErrorCode::OpFailed, part);
  };
  const RoadCase two = straight_with_gaps();
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.gap = "sea"; }, "the corridor has no gap \"sea\"; it has \"river\", "
                                                                "\"path\""));
  UT_CHECK(refuses(straight(13), [](BridgeNumbers &n) { n.gap = "sea"; }, "the corridor has no gap \"sea\". It has no "
                                                                         "gaps"));
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.thickness = 0.05; }, " is 0.05 m, and only 0.1 to 10 m are possible"));
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.edge_width = 11; }, "corridor.deck: the width of the raised edges is "
                                                                    "11 m, and only 0.05 to 10 m are possible"));
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.edge_height = 0; }, "corridor.deck: the height of the raised edges is "
                                                                    "0 m, and only 0.02 to 10 m are possible"));
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.most_span = 0.5; }, "corridor.supports: the largest span is 0.5 m, and "
                                                                    "only 1 to 1000 m are possible"));
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.length = 0; }, "corridor.supports: the length of a pier is 0 m, and "
                                                               "only 0.05 to 20 m are possible"));
  UT_CHECK(refuses(two, [](BridgeNumbers &n) { n.below = -1; }, "corridor.supports: the depth of the foot in the ground "
                                                               "is -1 m, and only 0 to 100 m are possible"));
  UT_CHECK(BridgeBench(two, {}, true)
               .fails(ErrorCode::OpFailed, "corridor.supports: `terrain` is another one than corridor.fit got"));

  /* 20 cm higher from one end of the pier to the other */
  RoadCase steep = two;
  steep.heights = {{0, 11.5}, {300, 14.5}};
  const auto long_pier = [](BridgeNumbers &n) {
    n.thickness = 0.1;
    n.length = 20;
  };
  UT_CHECK(refuses(steep, long_pier, "corridor.supports: the pier \"river/1\": the road is so steep there that the top "
                                     "of a pier doesn't fit into a deck with a thickness of 0.1 m"));

  /* a bend to the left */
  RoadCase tight = straight_with_gaps({{"river", 120, 175}});
  tight.points = {{"a", -150, 20}, {"b", 0, 20, 14}, {"c", 0, 150}};
  tight.heights = {{0, 13}, {SecondLine(tight.points).length, 13}};
  UT_CHECK(refuses(tight, [](BridgeNumbers &n) { n.edge_width = 10; }, "corridor.deck: in the gap \"river\", the outside "
                                                                      "of the raised edge on the left side is 15.5 m "
                                                                      "from the road's line, but at 136"));
  UT_CHECK(EdgeBench(tight, "river", kLeft, 10)
               .fails(ErrorCode::OpFailed, "corridor.edge: in the gap \"river\", the line beside the lanes on the left "
                                           "side is 15.5 m from the road's line, but at 136"));
  EdgeBench other_side(tight, "river", kRight, 10);
  other_side.run_ok();

  UT_CHECK(EdgeBench(two, "", kLeft).fails(ErrorCode::OpFailed, "corridor.edge: the name of the gap is empty"));
  UT_CHECK(EdgeBench(two, "sea", kLeft)
               .fails(ErrorCode::OpFailed, "corridor.edge: the corridor has no gap \"sea\"; it has \"river\", \"path\""));
  UT_CHECK(EdgeBench(two, "river", kLeft, 11)
               .fails(ErrorCode::OpFailed, "corridor.edge: the distance beside the lanes is 11 m, and only -10 to 10 m "
                                           "are possible"));
  UT_CHECK(EdgeBench(two, "river", kLeft, 0, -11)
               .fails(ErrorCode::OpFailed, "corridor.edge: the height above the lanes is -11 m, and only -10 to 10 m "
                                           "are possible"));
}

} // namespace

int main()
{
  test_straight_deck();
  test_deck_in_a_bend();
  test_one_gap();
  test_without_gaps();
  test_piers();
  test_piers_in_a_bend();
  test_edges();
  test_ids();
  test_errors();
  return ut_test_end();
}
