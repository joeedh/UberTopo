/* gen/road: the type `corridor` and the op corridor.fit (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road"),
 * without coredcc. test_road_random.cc has many more roads.
 *
 *   test_road_corridor           all tests
 *   test_road_corridor --hashes  prints what kHashes has to be */

#include "support/road_corridor.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using road::kLeft;
using road::kRight;

namespace {

/* All of these tiles are squares whose edges are 100 m from the middle, with 50 m of samples around them. */
constexpr double kHalf = 100;
Heights level(double z = 10)
{
  return Heights(61, 61, [z](int, int) { return z; });
}
/* Low hills, without a function of libm. */
Heights hills()
{
  return Heights(61, 61, [](int row, int column) {
    const auto wave = [](double t) { return 16 * t * t * (1 - t) * (1 - t); };
    return 100 + 5 * wave(double((column + 3) % 26) / 26) + 4 * wave(double((row + 9) % 31) / 31);
  });
}
/* Straight, 20 m north of the middle, at one height. The tile begins at the distance 50 m and ends at 250 m. */
RoadCase straight(double height, const Heights &ground = level())
{
  RoadCase c;
  c.ground = ground;
  c.points = {{"a", -150, 20}, {"b", 150, 20}};
  c.heights = {{0, height}, {300, height}};
  return c;
}
/* Two bends, over the hills. */
RoadCase curved()
{
  RoadCase c;
  c.ground = hills();
  c.points = {{"a", -160, -40}, {"b", -30, -30, 70, 20}, {"c", 50, 60, 60, 0}, {"d", 190, 50}};
  c.follow = 60;
  return c;
}

bool is_near(double a, double b, double by = 1e-6)
{
  if (!(std::fabs(a - b) <= by)) {
    fprintf(stderr, "  got: %.9g, wanted: %.9g\n", a, b);
    return false;
  }
  return true;
}
/* What a border has at a distance along the curve, in metres. */
double offset_at(const Corridor &c, int border, double distance)
{
  return c.borders[border].offset.eval(c.begin + distance / kStepSize) * kStepSize;
}
double height_at(const Corridor &c, int border, double distance)
{
  return c.borders[border].height.eval(c.begin + distance / kStepSize) * kStepSize;
}
std::string stations_of(const Corridor &c)
{
  std::string out;
  for (const road::Station &station : c.stations) {
    char at[40];
    snprintf(at, sizeof at, " at %.1f", c.distance(station.at));
    out += (out.empty() ? "" : ", ") + station_name(station) + at;
  }
  return out;
}

/* ---- Values ---- */

void test_level()
{
  /* above the ground, and below it */
  for (const double height : {13.0, 8.0}) {
    CorridorBench b(straight(height));
    b.run_ok();
    const Corridor &c = b.corridor();
    /* from the right to the left */
    UT_CHECK(c.strips() == 6 && c.lanes.size() == 4 && c.middle == 3 && c.foot(kRight) == 0 && c.edge(kLeft) == 5);
    UT_CHECK(view(c.lanes[0].key) == "right edge" && view(c.lanes[1].key) == "right");
    UT_CHECK(view(c.lanes[2].key) == "left" && view(c.lanes[3].key) == "left edge");
    UT_CHECK(view(c.lanes[0].material) == "gravel" && view(c.lanes[0].lane_class) == "shoulder");
    UT_CHECK(view(c.slope_material) == "grass");
    const double edge = height - 3.5 * 0.02 - 2 * 0.04, up = edge - 10;
    const double run = (up > 0 ? 2 : 1.5) * up, width = std::sqrt(1 + run * run);
    for (const double at : {50.0, 131.7, 250.0}) {
      const double offsets[7] = {-5.5 - width, -5.5, -3.5, 0, 3.5, 5.5, 5.5 + width};
      const double heights[7] = {10, edge, height - 0.07, height, height - 0.07, edge, 10};
      for (int i = 0; i < 7; i++) {
        UT_CHECK(is_near(offset_at(c, i, at), offsets[i]) && is_near(height_at(c, i, at), heights[i]));
      }
    }
    for (const road::Border &border : c.borders) {
      UT_CHECK(is_near(c.distance(border.enter), 50) && is_near(c.distance(border.leave), 250));
    }
    UT_CHECK(is_near(c.highest_fill, std::max(up, 0.0)) && is_near(c.deepest_cut, std::max(-up, 0.0)));
    UT_CHECK(b.r.outputs[1].value().f[0] == c.deepest_cut && b.r.outputs[2].value().f[0] == c.highest_fill);
    UT_CHECK(c.terrain == b.r.outputs[3].content_hash());
    UT_CHECK(is_text(stations_of(c), "start 1 at 100.0, start 2 at 150.0, start 3 at 200.0"));
    CorridorFacts facts;
    UT_CHECK(is_text(check_corridor(c, straight(height), 1, facts), ""));
    /* where it enters, x is that of the west edge, and the road goes from the south to the north */
    const Vector<road::CutPoint> &end = c.cuts[1][5].points;
    const road::CutPoint &first = c.cuts[0][0].points[0], &last = end[int(end.size()) - 1];
    UT_CHECK(first.x == -kHalf * 8192 && is_near(first.y * kStepSize, 20 - 5.5 - width, 2e-4) && first.z == 10 * 8192);
    UT_CHECK(last.x == kHalf * 8192 && is_near(last.y * kStepSize, 20 + 5.5 + width, 2e-4));
  }
}

/* Between two widths a lane has a smooth edge that is level at both, and the lanes beside it follow. */
void test_widths()
{
  RoadCase c = straight(10.5);
  c.lanes[0].widths = {{90, 3.5}, {130, 6}, {160, 6}, {170, 4}};
  CorridorBench b(c);
  b.run_ok();
  const Corridor &made = b.corridor();
  const std::pair<double, double> wanted[] = {
      {60, 3.5}, {90, 3.5}, {100, 3.5 + 2.5 * 5 / 32}, {110, 4.75}, {130, 6}, {150, 6}, {165, 5}, {170, 4}, {240, 4}};
  for (const auto &[at, width] : wanted) {
    UT_CHECK(is_near(offset_at(made, 4, at), width) && is_near(offset_at(made, 5, at), width + 2));
    UT_CHECK(is_near(height_at(made, 5, at), 10.5 - 0.02 * width - 0.08) && is_near(offset_at(made, 2, at), -3.5));
  }
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(made, c, 0.5, facts), ""));
}

/* The curves that stage 6 gives to a body. */
void test_curves(const Corridor &c)
{
  curves::attr::PoolStore store;
  curves::register_pools(store);
  road::CorridorCurves first, again;
  UT_CHECK(!road::add_curves(c, store, first) && !road::add_curves(c, store, again));
  UT_CHECK(first.borders.size() == c.borders.size() && first.lines.size() == c.borders.size());
  UT_CHECK(first.road == again.road && first.slopes[kLeft] == again.slopes[kLeft] && first.line == again.line);
  for (int i = 0; i < int(c.borders.size()); i++) {
    UT_CHECK(first.borders[i] == again.borders[i] && first.lines[i] == again.lines[i]);
    /* a border in space, and the same place on the surfaces on both sides */
    const auto curve = curves::curve3(store, first.borders[i]);
    const road::Border &border = c.borders[i];
    for (const double part : {0.0, 0.3, 0.77, 1.0}) {
      const double s = border.enter + part * (border.leave - border.enter);
      curves::Vec<3> p;
      curve->eval(s, 0, &p, curves::Side::Above);
      UT_CHECK(is_near(p[2], border.height.eval(s), 1e-3));
      for (const int strip : {i - 1, i}) {
        if (strip < 0 || strip >= c.strips()) {
          continue;
        }
        curves::Vec<3> q;
        const auto surface = curves::surface(store, first.surface(c, strip));
        surface->eval_piece(s, border.offset.eval(s), 0, &q, road::CorridorCurves::piece(c, strip));
        UT_CHECK(is_near(p[0], q[0], 1e-3) && is_near(p[1], q[1], 1e-3) && is_near(p[2], q[2], 1e-3));
      }
    }
  }
}

void test_curved()
{
  const RoadCase road = curved();
  CorridorBench b(road);
  b.run_ok();
  const Corridor &c = b.corridor();
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(c, road, 0.4, facts), ""));
  UT_CHECK(facts.off_ground < 0.005 && facts.too_close < 0.03 && facts.corners == 0);
  /* the middle is the curve */
  const shape::HeightLine &heights = b.path(4).heights();
  for (double at = 65; at < 280; at += 7.3) {
    UT_CHECK(offset_at(c, c.middle, at) == 0 && is_near(height_at(c, c.middle, at), heights.at(at), 1e-9));
  }
  UT_CHECK(c.deepest_cut > 0.3 && c.highest_fill > 0.3);
  /* the middles of the two arcs have the number 0 */
  const std::string stations = stations_of(c);
  UT_CHECK(stations.find("start 1 at ") == 0 && stations.find("after b 0 at ") != std::string::npos);
  UT_CHECK(stations.find("after c 0 at ") != std::string::npos && stations.find("after d") == std::string::npos);
  test_curves(c);
}

/* A corner of the tile lies in the road. */
void test_corner()
{
  RoadCase road = straight(10.4);
  road.points = {{"a", -160, -132}, {"b", 150, 60}};
  road.heights = {{0, 10.4}, {SecondLine(road.points).length, 10.4}};
  CorridorBench b(road);
  b.run_ok();
  CorridorFacts facts;
  UT_CHECK(is_text(check_corridor(b.corridor(), road, 1, facts), ""));
  UT_CHECK(facts.corners > 0);
  /* it is a point of the cut, with its place on the road */
  bool found = false;
  for (const road::Cut &cut : b.corridor().cuts[0]) {
    for (const road::CutPoint &p : cut.points) {
      found |= p.x == -kHalf * 8192 && p.y == -kHalf * 8192;
    }
  }
  UT_CHECK(found);
}

/* ---- What is refused ---- */

void test_refused()
{
  const auto refuses = [](const RoadCase &c, const char *part) {
    return CorridorBench(c).fails(ErrorCode::OpFailed, part);
  };
  const auto with = [](RoadCase c, const std::function<void(RoadCase &)> &change) {
    change(c);
    return c;
  };
  const RoadCase plain = straight(10);
  const auto line = [&](const Turns &points, double height = 10) {
    return with(plain, [&](RoadCase &c) {
      c.points = points;
      c.heights = {{0, height}, {1000, height}};
      /* the last row can't be behind the end of the curve */
      const SecondLine second(points);
      c.heights[1].distance = second.length;
    });
  };

  /* the numbers */
  const auto number_is = [&](double FitOptions::*which, double v, const char *part) {
    return refuses(with(plain, [&](RoadCase &c) { c.fit.*which = v; }), part);
  };
  UT_CHECK(number_is(&FitOptions::cut, -0.1, "corridor.fit: the slope in a cut is -0.1 m for each metre of height"));
  UT_CHECK(number_is(&FitOptions::fill, 101, "corridor.fit: the slope of a fill is 101 m for each metre of height"));
  UT_CHECK(number_is(&FitOptions::verge, 0.02, "corridor.fit: the verge is 0.02 m, and only 0.1 to 100 m"));
  UT_CHECK(number_is(&FitOptions::limit, 0.9,
                     "corridor.fit: the limit of a slope's width is 0.9 m, and only 1 to 200 m are possible"));
  UT_CHECK(number_is(&FitOptions::limit, 201, "the limit of a slope's width is 201 m"));
  UT_CHECK(number_is(&FitOptions::step, 4, "corridor.fit: the largest length of a piece is 4 m"));

  /* the curve and the tile */
  UT_CHECK(refuses(line({{"a", -90, 20}, {"b", 150, 20}}),
                   "corridor.fit: the curve begins inside the tile, 10 m from its edge"));
  UT_CHECK(refuses(line({{"a", -150, 20}, {"b", 70, 20}}), "corridor.fit: the curve ends inside the tile, 30 m"));
  UT_CHECK(refuses(line({{"a", -150, 120}, {"b", 150, 120}}), "corridor.fit: the curve never enters the tile"));
  UT_CHECK(refuses(line({{"a", 80, 119.5}, {"b", 120.5, 79}}), "corridor.fit: the curve is in the tile for "));
  /* the line is 4.2 m and 6 m from a corner of the tile */
  UT_CHECK(
      refuses(line({{"a", 0, 194}, {"b", 194, 0}}), "the outer edge of the lane \"left edge\" never enters the tile"));
  UT_CHECK(refuses(line({{"a", 0, 191.5}, {"b", 191.5, 0}}), "the foot of the left slope never enters the tile"));
  /* a bend near the edge, whose outer side leaves the tile for a while */
  UT_CHECK(refuses(line({{"a", -150, -60}, {"b", 0, 140, 60, 0}, {"c", 150, -60}}),
                   "the outer edge of the lane \"left\" crosses the edge of the tile more than twice: it leaves the "
                   "tile at the distance "));
  UT_CHECK(refuses(line({{"a", -150, 93}, {"b", 150, 93}}),
                   "the foot of the left slope runs along the edge of the tile at the distance "));

  /* the slopes */
  UT_CHECK(refuses(straight(40),
                   "corridor.fit: the right slope doesn't meet the ground within 40 m at the distance 50.25 m; 9.86 m "
                   "of height are left there"));
  UT_CHECK(refuses(with(straight(12),
                        [](RoadCase &c) {
                          c.ground = Heights(41, 41, [](int, int) { return 10.0; });
                          c.margin = 0;
                          c.points = {{"a", -150, 92}, {"b", 150, 92}};
                        }),
                   "corridor.fit: the foot of the left slope is beyond the samples of the terrain at the distance "));

  /* tight bends */
  const Turns tight = {{"a", -150, 0}, {"b", 0, 0, 10, 0}, {"c", 0, 150}};
  UT_CHECK(refuses(line(tight, 13), "corridor.fit: the left slope folds over itself at the distance "));
  UT_CHECK(refuses(line(tight, 13), ": the bend has a radius of 10 m there, and the foot of the slope is "));
  UT_CHECK(refuses(with(line(tight), [](RoadCase &c) { c.lanes[0].widths = {{0, 9}}; }),
                   "corridor.fit: the road folds over itself at the distance "));

  /* there and back, 20.4 m apart, with slopes that need 19.5 m of that; and a line that crosses itself */
  const Turns back = {{"a", -150, 0}, {"b", 0, 0, 10, 0}, {"c", 0, 20.4, 10, 0}, {"d", -150, 20.4}};
  UT_CHECK(refuses(with(line(back), [](RoadCase &c) { c.lanes[0].widths = c.lanes[2].widths = {{0, 6.7}}; }),
                   "corridor.fit: the road comes back to itself: at the distances "));
  const Turns crossed = {
      {"a", -150, 0}, {"b", 60, 0, 25, 0}, {"c", 60, 60, 25, 0}, {"d", 0, 60, 25, 0}, {"e", 0, -150}};
  UT_CHECK(refuses(line(crossed), "corridor.fit: the road comes back to itself: at the distances "));

  /* a road that is wider than the tile */
  UT_CHECK(refuses(with(plain, [](RoadCase &c) { c.lanes[0].widths = {{0, 78}}; }),
                   "the outer edge of the lane \"left edge\" never enters the tile"));
  /* the left foot is in the tile for 0.4 m */
  UT_CHECK(refuses(line({{"a", 0, 190.525}, {"b", 190.525, 0}}),
                   "the road is in the tile for less than 1 m, as its slopes cut a corner off"));
  /* across the northern edge at one degree, on a tile of 800 m */
  UT_CHECK(refuses(with(line({{"a", -450, 407.85}, {"b", 450, 392.15}}), [](RoadCase &c) { c.spacing = 20; }),
                   "the foot of the right slope crosses the edge of the tile at too flat an angle where the road "
                   "enters"));

  /* Rough ground with a sample every 10 cm, on which 10 rounds aren't enough. */
  RoadCase rough = straight(10);
  litestl::test::SplitMix64 random(3);
  rough.ground = Heights(261, 100, [&](int, int) { return 10 + 3 * random.unit(); });
  rough.spacing = 0.1;
  rough.margin = 30;
  rough.points = {{"a", -4, 0}, {"b", 4, 0}};
  rough.heights = {{0, 10}, {8, 10}};
  UT_CHECK(refuses(rough, "corridor.fit: the right slope can't be fitted to the ground within 16 mm at the distance "));
}

/* ---- Saving, ids, groups ---- */

void test_saved()
{
  const SavedForm form(road::kCorridorType, line_table());
  RoadCase road = curved();
  road.fit.step = 80;
  CorridorBench b(road);
  b.run_ok();
  const Corridor &c = b.corridor();
  UT_CHECK(form.check(c, 397) > 0);
  string why;
  IdList ids;
  form.fns.ids(c, ids);
  const ObjectPtr renamed = form.fns.rename(c, IdMap(), why);
  UT_CHECK(ids.elements.size() == 0 && ids.mentions.size() == 0);
  UT_CHECK(renamed && form.hash(*renamed) == form.hash(c));

  const auto refuses = [&](const std::function<void(Corridor &)> &change, const char *part) {
    Corridor other = c;
    change(other);
    return form.refuses(other, part);
  };
  UT_CHECK(refuses([](Corridor &v) { v.middle = 0; }, "a wrong number of lanes"));
  UT_CHECK(refuses([](Corridor &v) { v.begin = -1; }, "its curve begins nowhere"));
  UT_CHECK(refuses([](Corridor &v) { v.borders[2].leave = v.borders[2].enter; }, "a border doesn't cross the tile"));
  UT_CHECK(refuses([](Corridor &v) { std::swap(v.stations[0].at, v.stations[1].at); }, "stations aren't in their"));
  UT_CHECK(refuses([](Corridor &v) { v.stations[0].after_bend = false; }, "a station has a wrong name"));
  UT_CHECK(refuses([](Corridor &v) { v.foot_tolerances[1][0] = 200; }, "a tolerance of a slope"));
  UT_CHECK(refuses([](Corridor &v) { v.cuts[0][1].points[0].z += 1; }, "the cuts at the edge of the tile don't meet"));
  UT_CHECK(refuses([](Corridor &v) { v.cuts[1][0].points[0].x += 0.5; }, "isn't on the grid"));
  UT_CHECK(refuses([](Corridor &v) { v.cuts[1][0].tolerances[0] = -1; }, "a cut at the edge of the tile is wrong"));
  UT_CHECK(refuses([](Corridor &v) { v.deepest_cut = std::nan(""); }, "its largest heights are wrong"));
  /* two borders that cross each other */
  UT_CHECK(refuses([](Corridor &v) { v.borders[2].offset = v.borders[4].offset; }, "a corridor is wrong: "));

  const int64_t before = allocated_bytes();
  const ObjectPtr again = form.read(form.bytes(c), why);
  const Size size = {form.fns.bytes(*again), allocated_bytes() - before};
  UT_CHECK(good_size("a corridor", size));
}

/* The same road in a group, in a group of that one, and without one. The points of the curve have ids of their own each
 * time, so it is fitted three times, but the corridor has no ids and is the same. */
void test_groups()
{
  const OpTable &table = line_table();
  RoadCase road = straight(11);
  DefMaker inner(table, "d1"), outer(table, "d2"), root(table, "d3");
  inner.out("corridor", add_road(inner, road).corridor);
  outer.out("corridor", outer.group("d1", 1)[0]);
  root.out("corridor", root.group("d1", 1)[0]);
  root.out("corridor", root.group("d2", 1)[0]);
  root.out("corridor", add_road(root, road).corridor);
  RoadBench b({&inner, &outer, &root});
  b.run_ok();
  UT_CHECK(b.runs("corridor.fit") == 3);
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[1].content_hash());
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[2].content_hash());
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "db046fbb0ac72af2455309d550e2cc8f",
    "d6d2c076588e656f5c5eff6489f2b51a",
};
std::vector<std::string> all_hashes()
{
  std::vector<std::string> out;
  RoadCase wide = straight(104, hills());
  wide.lanes[2].widths = {{90, 3.5}, {130, 6}};
  for (const RoadCase &road : {curved(), wide}) {
    CorridorBench b(road);
    b.run_ok();
    Hasher128 h(ident::tag::TestOnly);
    h.str(SavedForm(road::kCorridorType, line_table()).bytes(b.corridor())).h128(b.r.outputs[0].content_hash());
    out.push_back(hash_text(h.finish()));
  }
  return out;
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    for (const std::string &hash : got) {
      printf("    \"%s\",\n", hash.c_str());
    }
    return 0;
  }
  test_level();
  test_widths();
  test_curved();
  test_corner();
  test_refused();
  test_saved();
  test_groups();
  for (size_t i = 0; i < got.size(); i++) {
    UT_CHECK(is_text(got[i], kHashes[i]));
  }
  return ut_test_end();
}
