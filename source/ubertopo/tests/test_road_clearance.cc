/* gen/road: corridor.clearance (docs/plans/2026-12-27-vegetation-stand/ops.md, "Queries").
 *
 *   test_road_clearance --hashes   prints the hashes that every compiler has to give, after a change
 *   test_road_clearance --across   compares the distance with one that is measured straight across the road */

#include "support/gap_roads.h"
#include "support/random_roads.h"
#include "support/second_road.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

using Random = litestl::test::SplitMix64;

/* A road and points near it. */
struct ClearanceBench : QueryBench {
  ClearanceBench(const RoadCase &c, const Places &points, double farthest = 1000, const std::vector<int> &order = {})
      : QueryBench([&](DefMaker &d) {
          const std::string corridor = add_road(d, c).corridor;
          return d.add("corridor.clearance", {{"points", add_places(d, points, 900, order)},
                                              {"corridor", corridor},
                                              {"farthest", number(farthest)}});
        })
  {
  }
};

/* Points round a road: on it, near its feet, far from it, and round its ends. */
Places points_near(const SecondRoad &road, int count, double around, Random &random)
{
  Places out;
  for (int i = 0; i < count; i++) {
    const double s = i % 5 == 0 ? (random.coin() ? road.lo : road.hi) : road.lo + (road.hi - road.lo) * random.unit();
    const int side = random.coin() ? kLeft : kRight;
    const double off = around * std::pow(random.unit(), 3) - 3 * random.unit();
    Place2 p = road.at(s, road.offset(side, s) + road::sign_of(side) * off / kStepSize);
    if (i % 5 == 0) {
      p.x += (random.unit() - 0.5) * around;
      p.y += (random.unit() - 0.5) * around;
    }
    out.push_back(p);
  }
  return out;
}

/* A road that turns by half a circle, so that its two ends are 24 m apart. */
RoadCase turned_back()
{
  RoadCase c = straight(11);
  c.points = {{"a", -150, -12}, {"b", 50, -12, 11.9, 0}, {"c", 50, 12, 11.9, 0}, {"d", -150, 12}};
  c.heights = {{0, 11}, {SecondLine(c.points).length, 11}};
  return c;
}
/* The tightest bends whose slopes don't fold over themselves, in a cut and on a fill. */
RoadCase tight(double height)
{
  RoadCase c = straight(height);
  c.points = {{"a", -160, -30}, {"b", 0, -30, 13, 5}, {"c", 20, 30, 13, 0}, {"d", 160, 30}};
  c.heights = {{0, 10}, {150, height}, {SecondLine(c.points).length, 10}};
  return c;
}

std::vector<RoadCase> many_roads(int random_ones)
{
  std::vector<RoadCase> out = {straight(13),  straight(8), curved(),  through_corner(),
                               turned_back(), tight(11),   tight(9.4)};
  constexpr GroundKind kGrounds[] = {GroundKind::Smooth, GroundKind::Terraces, GroundKind::Banks, GroundKind::Noise};
  for (int i = 0; i < random_ones; i++) {
    RandomRoads of;
    of.kind = RoadKind(i % 7);
    of.ground = kGrounds[i % 4];
    of.grade = 0.05 + 0.05 * (i % 3);
    of.least_radius = 60;
    of.most_radius = 300;
    of.tile = 400;
    out.push_back(random_road(of, 300 + i));
  }
  return out;
}
/* Makes the corridor. False if corridor.fit refuses the road. */
bool fits(const RoadCase &c, std::unique_ptr<CorridorBench> &out)
{
  out = std::make_unique<CorridorBench>(c);
  return out->attempt();
}

/* ---- Against the second way ---- */

void test_dense()
{
  Random random(21);
  double most = 0, deepest = 0, highest = 0;
  int made = 0, inside = 0, near = 0, number_of = 0;
  for (const RoadCase &c : many_roads(10)) {
    std::unique_ptr<CorridorBench> b;
    number_of++;
    if (!fits(c, b)) {
      UT_CHECK(number_of > 7); /* the first ones are all possible */
      continue;
    }
    made++;
    deepest = std::max(deepest, b->corridor().deepest_cut);
    highest = std::max(highest, b->corridor().highest_fill);
    const SecondRoad road(b->corridor());
    Places points = points_near(road, 125, 60, random);
    /* the corners at the edge of the tile are on the road */
    const size_t corners = points.size();
    for (const Vector<road::Cut> &end : b->corridor().cuts) {
      for (const road::Cut &cut : end) {
        for (const road::CutPoint &p : cut.points) {
          points.push_back({p.x * kStepSize, p.y * kStepSize});
        }
      }
    }
    ClearanceBench q(c, points);
    const std::vector<double> got = q.numbers();
    double off = 0;
    for (size_t i = 0; i < points.size(); i++) {
      if (i >= corners) {
        UT_CHECK(got[i] < 0.001);
        continue;
      }
      const double want = road.distance(points[i]), across = road.across(points[i]);
      off = std::max(off, std::fabs(got[i] - want));
      inside += got[i] == 0;
      near += got[i] > 0 && got[i] < 5;
      /* straight across is one way to the foot, so it is never shorter */
      UT_CHECK(got[i] <= across + 0.001);
    }
    if (off > 0.0006) {
      fprintf(stderr, "  road %d is off by %g m\n", number_of - 1, off);
    }
    most = std::max(most, off);
  }
  printf("  %d roads, cuts of up to %.1f m and fills of up to %.1f m: %d points on them, %d within 5 m; at most %.3f mm "
         "from the second way\n",
         made, deepest, highest, inside, near, most * 1000);
  UT_CHECK(made >= 12 && inside > 180 && near > 300 && deepest > 2 && highest > 2 && most < 0.0006);
}

/* A gap counts as a part of the road, so things that keep away from the road aren't put into it either. */
void test_gaps()
{
  Random random(26);
  Places points;
  for (int i = 0; i < 1500; i++) {
    points.push_back({220 * random.unit() - 110, 220 * random.unit() - 110});
  }
  /* on level ground nothing changes */
  const std::vector<double> with = ClearanceBench(straight_with_gaps(), points).numbers(),
                            without = ClearanceBench(straight(13), points).numbers();
  /* over rivers, against the second way: its feet go through the gaps too */
  CorridorBench b(over_rivers());
  b.run_ok();
  const SecondRoad road(b.corridor());
  const std::vector<double> got = ClearanceBench(over_rivers(), points).numbers();
  double most = 0, off = 0;
  int inside = 0;
  for (size_t i = 0; i < points.size(); i++) {
    most = std::max(most, std::fabs(with[i] - without[i]));
    off = std::max(off, std::fabs(got[i] - road.distance(points[i])));
    inside += got[i] == 0;
  }
  UT_CHECK(most < 0.001 && off < 0.0006 && inside > 100);
}

/* From one point to the next, the clearance changes by no more than the way between them: also past the ends of the
 * road, inside tight bends and where pieces meet. */
void test_no_jumps()
{
  Random random(22);
  for (const RoadCase &c : many_roads(0)) {
    std::unique_ptr<CorridorBench> b;
    if (!fits(c, b)) {
      continue;
    }
    const SecondRoad road(b->corridor());
    Places points;
    constexpr int kWays = 24, kSteps = 400;
    for (int way = 0; way < kWays; way++) {
      const Places ends = points_near(road, 6, 40, random);
      const Place2 from = ends[random.below(6)], to = ends[0]; /* near an end of the road */
      for (int i = 0; i <= kSteps; i++) {
        points.push_back({from.x + (to.x - from.x) * i / kSteps, from.y + (to.y - from.y) * i / kSteps});
      }
    }
    const std::vector<double> got = ClearanceBench(c, points).numbers();
    int jumps = 0, zeros = 0;
    for (size_t i = 1; i < points.size(); i++) {
      if (i % (kSteps + 1) != 0) {
        const double way = std::hypot(points[i].x - points[i - 1].x, points[i].y - points[i - 1].y);
        /* a side is half a millimetre from the foot at most, and the slopes end there */
        jumps += std::fabs(got[i] - got[i - 1]) > way + 1e-9;
      }
      zeros += got[i] == 0;
    }
    UT_CHECK(jumps == 0 && zeros > 50);
  }
}

/* ---- Known places ---- */

void test_known()
{
  /* A road along x at y = 20, with 5.5 m of lanes on each side. It lies 3 m above the level ground, less the crossfall:
   * 3.5 m * 2% + 2 m * 4% = 0.15 m. So a slope is sqrt(1 + (2 * 2.85)^2) m wide. */
  const double wide = 5.5 + std::sqrt(1 + 5.7 * 5.7);
  const Places points = {{0, 20},           {30, 20 + wide - 0.1}, {30, 20 + wide + 3}, {-50, 20 - wide - 7},
                         {99, 20 + wide + 4}, {105, 20},           {105, 20 + wide + 2}, {-30, 20 - wide - 90}};
  const std::vector<double> got = ClearanceBench(straight(13), points, 50).numbers();
  const double want[] = {0, 0, 3, 7, 4, 0, 2, std::nextafter(50, INFINITY)};
  for (size_t i = 0; i < points.size(); i++) {
    UT_CHECK(std::fabs(got[i] - want[i]) < 0.02);
  }
  UT_CHECK(got[0] == 0 && got[1] == 0 && got[5] == 0 && got[7] == want[7]);
  /* with a limit that is the one of a comparison */
  const std::vector<double> near = ClearanceBench(straight(13), points, 3.5).numbers();
  for (size_t i = 0; i < points.size(); i++) {
    UT_CHECK((near[i] > 3.5) == (got[i] > 3.5));
  }
}

/* ---- Odd inputs, and what it refuses ---- */

void test_odd()
{
  const RoadCase c = curved();
  UT_CHECK(ClearanceBench(c, {}).numbers().empty());
  const double beyond = std::nextafter(1000, INFINITY);
  UT_CHECK(ClearanceBench(c, {{1e300, 0}, {-1.7e308, 1.7e308}, {0, -5e7}}).numbers() == std::vector<double>(3, beyond));
  for (const double farthest : {0.0, -1.0, 1e-9, 1e9}) {
    UT_CHECK(ClearanceBench(c, {{0, 0}}, farthest)
                 .fails(ErrorCode::OpFailed, "m, and only 0.000001 to 268435456 m are possible"));
  }
  for (const double farthest : {double(NAN), double(INFINITY)}) {
    ClearanceBench b(c, {{0, 0}}, farthest);
    UT_CHECK(!b.attempt() && b.r.outputs.size() == 0);
  }
  /* the same with other orders of the rows */
  Random random(23);
  Places points;
  for (int i = 0; i < 3000; i++) {
    points.push_back({240 * random.unit() - 120, 240 * random.unit() - 120});
  }
  const std::vector<double> want = ClearanceBench(c, points, 40).numbers();
  for (int round = 0; round < 2; round++) {
    const std::vector<int> order = mixed_order(int(points.size()), random);
    const std::vector<double> got = ClearanceBench(c, points, 40, order).numbers();
    int wrong = 0;
    for (size_t i = 0; i < order.size(); i++) {
      wrong += got[i] != want[size_t(order[i])];
    }
    UT_CHECK(wrong == 0);
  }
}

/* ---- Hashes ---- */

const char *const kHashes[] = {
    "e1294e981d1edc182c8c2909b5c3427a",
};

std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  Random random(24);
  for (const RoadCase &c : {straight(13), curved(), through_corner(), turned_back(), tight(11)}) {
    Places points;
    for (int i = 0; i < 2000; i++) {
      points.push_back({240 * random.unit() - 120, 240 * random.unit() - 120});
    }
    for (const double v : ClearanceBench(c, points, 40).numbers()) {
      h.f64_bits(v);
    }
  }
  string text;
  append_hash(text, h.finish());
  return {text.c_str()};
}

void test_hashes()
{
  const std::vector<std::string> got = all_hashes();
  for (size_t i = 0; i < std::size(kHashes); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
}

/* ---- Straight across ---- */

void print_across()
{
  Random random(25);
  int road = 0;
  for (const RoadCase &c : many_roads(14)) {
    std::unique_ptr<CorridorBench> b;
    road++;
    if (!fits(c, b)) {
      continue;
    }
    const SecondRoad second(b->corridor());
    const double half = (c.ground.columns - 1 - 2 * double(c.margin)) * c.spacing / 2;
    Places points;
    while (points.size() < 4000) {
      const Place2 p = points_near(second, 2, 40, random)[1];
      if (std::fabs(p.x) < half && std::fabs(p.y) < half) {
        points.push_back(p);
      }
    }
    const std::vector<double> got = ClearanceBench(c, points).numbers();
    double most = 0;
    int none = 0, more = 0, wrong_side = 0, count = 0;
    for (size_t i = 0; i < points.size(); i++) {
      if (got[i] == 0) {
        continue;
      }
      count++;
      const double across = second.across(points[i]);
      none += std::isinf(across);
      if (!std::isinf(across)) {
        most = std::max(most, across - got[i]);
        more += across - got[i] > 0.1;
        wrong_side += across > 3 && got[i] <= 3;
      }
    }
    printf("  road %2d: %4d points beside it; across it is up to %6.2f m more, for %4d more than 0.1 m, %3d of them pass a "
           "limit of 3 m; %d aren't beside any place\n",
           road - 1, count, most, more, wrong_side, none);
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &h : all_hashes()) {
      printf("    \"%s\",\n", h.c_str());
    }
    return ut_test_end();
  }
  if (argc == 2 && !strcmp(argv[1], "--across")) {
    print_across();
    return ut_test_end();
  }
  test_known();
  test_odd();
  test_dense();
  test_gaps();
  test_no_jumps();
  test_hashes();
  return ut_test_end();
}
