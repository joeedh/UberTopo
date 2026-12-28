/* gen/terrain: the op terrain.level_along (docs/plans/2026-12-28-small-site/ops.md), without coredcc.
 *
 *   test_ground_level_along           all tests
 *   test_ground_level_along --hashes  prints what kHashes has to be
 *   test_ground_level_along --times   how long it takes on a tile of 2 km (not a test) */

#include "support/ground_level.h"
#include "support/shape_lines.h"
#include "support/splitmix64.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kRounding = 1e-11;
/* What the op lets a line differ from a kept place that it passes. */
constexpr double kSameHeight = 0.1;

bool same_bits(const Heights &a, const Heights &b)
{
  return a.z.size() == b.z.size() && !memcmp(a.z.data(), b.z.data(), a.z.size() * sizeof(double));
}

struct Random {
  litestl::test::SplitMix64 bits;
  double from(double least, double most)
  {
    return least + (most - least) * bits.unit();
  }
};

/* ---- The line in a second way ---- */

/* The least of a function that falls and then rises, between 0 and 1. */
template <typename Fn> double least_of(Fn &&fn)
{
  double low = 0, high = 1;
  for (int i = 0; i < 70; i++) {
    const double a = low + (high - low) / 3, b = high - (high - low) / 3;
    const bool left = fn(a) < fn(b);
    (left ? high : low) = left ? b : a;
  }
  return std::min({fn(low), fn(0), fn(1)});
}

/* How far the box of two spacings around a sample is from the line, and the height of the line at the place nearest to
 * the sample itself. */
struct FromLine {
  double box = HUGE_VAL, middle = HUGE_VAL, height = 0, at = 0;
};
FromLine from_line(const LevelLine &l, double x, double y, double reach)
{
  FromLine out;
  double start = 0;
  const size_t runs = l.points.size() - (l.closed ? 0 : 1);
  for (size_t i = 0; i < runs; i++) {
    const PathPoint &a = l.points[i], &b = l.points[(i + 1) % l.points.size()];
    const auto place = [&](double t) { return PlanPoint{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; };
    const double length = std::hypot(b.x - a.x, b.y - a.y);
    const double t = std::clamp(((x - a.x) * (b.x - a.x) + (y - a.y) * (b.y - a.y)) / (length * length), 0.0, 1.0);
    const double middle = std::hypot(place(t).x - x, place(t).y - y);
    /* the corner of the box is 1.42 times as far as its sides, so more than 1 m is left here */
    if (middle > l.width + 1.42 * reach + 1) {
      out.box = std::min(out.box, middle - 1.42 * reach);
    }
    else {
      out.box = std::min(out.box, least_of([&](double at) {
                           const PlanPoint p = place(at);
                           return std::hypot(std::max(std::fabs(p.x - x) - reach, 0.0),
                                             std::max(std::fabs(p.y - y) - reach, 0.0));
                         }));
    }
    if (middle < out.middle - 1e-9) {
      out.middle = middle;
      out.height = a.z + (b.z - a.z) * t;
      out.at = start + length * t;
    }
    start += length;
  }
  return out;
}

/* Checks the ground of a line without kept places: the bed, the slopes beside it, and that nothing else moved. */
void check_bed(const LevelCase &c, const Heights &before, const Heights &got)
{
  FixedHeights fixed;
  Heights now = got;
  for (int row = 0; row < got.rows; row++) {
    for (int column = 0; column < got.columns; column++) {
      const FromLine at = from_line(c.line, sample_at(column, got.columns, c.spacing),
                                    sample_at(row, got.rows, c.spacing), 2 * c.spacing);
      /* not where rounding decides */
      UT_CHECK(std::fabs(at.box - c.line.width / 2) > 1e-7);
      if (at.box < c.line.width / 2) {
        UT_CHECK(std::fabs(now.at(row, column) - at.height + c.line.above) < 1e-9);
        fixed[row * got.columns + column] = now.at(row, column);
      }
    }
  }
  UT_CHECK(fixed.size() > 5);
  UT_CHECK(same_bits(got, second_ground(before, c.spacing, fixed, c.line.slope)));
  UT_CHECK(keeps_slope(before, got, c.spacing, c.line.slope));
}

void test_bed()
{
  LevelBench b;
  /* in all directions, with corners, through the edge, closed, and nearly shorter than the spacing */
  const std::vector<LevelLine> lines = {
      {{{"a", -31.3, -12, 1}, {"b", 33.1, 17, 3}}, 5, 0.5, 0.06},
      {{{"a", -90, 7.3, 2}, {"b", 80.3, -11.1, 5}}, 6.1, 0.4, 0},
      {{{"a", 3.1, -30.7, 0}, {"b", 3.3, 1.9, 1}, {"c", 31.7, 24.1, 2.2}}, 3.3, 0.8, 0.5},
      {{{"a", -20.1, -20.3, 2}, {"b", 21.3, -19.7, 2.1}, {"c", 1.7, 22.9, 2.2}}, 4.7, 0.6, 0, true},
      {{{"a", 4.03, 5.01, 3}, {"b", 4.31, 5.27, 3}}, 0.07, 0.5, 0},
  };
  for (const LevelLine &line : lines) {
    for (const double spacing : {1.0, 2.0, 5.0}) {
      const LevelCase c{hills(37, 43, 7, 17), spacing, 1, {}, 0.5, line};
      b.use_case(c);
      b.run_ok();
      check_bed(c, c.h, b.heights());
      UT_CHECK(b.cut() > 0 || b.fill() > 0);
    }
  }
  /* The surface across a line of one grade is a plane: level across, and at the line's height. */
  const LevelCase c{hills(61, 61, 9, 15), 2, 0, {}, 0.5, lines[0]};
  b.use_case(c);
  b.run_ok();
  const PathPoint from = c.line.points[0], to = c.line.points[1];
  const double length = std::hypot(to.x - from.x, to.y - from.y), ux = (to.x - from.x) / length,
               uy = (to.y - from.y) / length;
  const curves::HeightfieldView surface(&b.terrain().field());
  double worst = 0;
  /* away from the ends, where the bed is round */
  for (double at = 6; at < length - 6; at += 0.37) {
    for (double across = -2.5; across <= 2.5; across += 0.25) {
      const double x = from.x + ux * at - uy * across, y = from.y + uy * at + ux * across;
      const double height = from.z + (to.z - from.z) * at / length - c.line.above;
      worst = std::max(worst, std::fabs(surface.height(x * 8192, y * 8192) / 8192 - height));
    }
  }
  UT_CHECK(worst < 1e-9);
}

/* A road with bends and a profile. Its bed is as high as the road all across. */
void test_bends()
{
  LevelBench b;
  DefMaker d(*b.table, "d1");
  const Heights h = hills(101, 101, 12, 40);
  const std::string ground = add_terrain(d, h, {2, 0});
  const TypeId type = b.table->find_type(shape::kBendPointType);
  ListBuilder list(b.table->type(type)->list);
  for (const auto &[key, x, y, radius, transition] :
       {std::tuple{"a", -120.0, -30.0, 0.0, 0.0}, {"b", -20.0, -20.0, 25.0, 10.0}, {"c", 20.0, 110.0, 0.0, 0.0}})
  {
    const Value v[5] = {text_value(key), number(x), number(y), number(radius), number(transition)};
    list.append(v);
  }
  const std::string line = d.add("curve.alignment", {{"points", list_value(type, list.finish())}});
  const std::string road =
      d.add("ground.follow", {{"terrain", ground}, {"curve", line}, {"spacing", number(60)}, {"above", number(0)}});
  const std::string made = add_level_along(d, ground, road, {{}, 7, 0.5, 0.25}, nullptr);
  d.out("terrain", made);
  d.out("curve", road);
  use_defs(b, {&d});
  b.run_ok();
  const shape::Path &path = static_cast<const shape::Path &>(*b.r.outputs[1].object());
  const shape::Measured along(path);
  const curves::HeightfieldView surface(&b.terrain().field());
  double worst = 0;
  int points = 0;
  for (double at = 0; at < along.length(); at += 0.5) {
    const Frame f = along.at_distance(at);
    const FrameMatrix m = matrix_of(f);
    for (double across = -3.5; across <= 3.5; across += 0.5) {
      const double x = f.at[0] - m.m[1][0] * across, y = f.at[1] + m.m[0][0] * across;
      if (std::fabs(x) < 99 && std::fabs(y) < 99) {
        worst = std::max(worst, std::fabs(surface.height(x * 8192, y * 8192) / 8192 + 0.25 - f.at[2]));
        points++;
      }
    }
  }
  printf("a road with a bend of 25 m: the bed is at most %.4f m off\n", worst);
  UT_CHECK(points > 5000 && worst < 0.02);
}

/* ---- Kept places ---- */

/* The ground under the kept places has the same bits as before, and is level. */
void check_kept(const LevelCase &c, const LevelBench &b)
{
  const Heights before = b.heights(3), after = b.heights();
  for (const auto &[sample, height] : level_samples(c)) {
    UT_CHECK(after.z[sample] == height && before.z[sample] == height);
  }
  for (const LevelPlace &p : c.places) {
    UT_CHECK(unevenness(b.terrain(), p, 60) < kRounding);
  }
  UT_CHECK(keeps_slope(before, after, c.spacing, c.line.slope));
}

/* The bed beside a building, from 1 to 10 m from its wall, at all angles and heights. Either the building stays level
 * and the bed is where the line wants it, or the error names the building. */
void test_beside_a_wall()
{
  Random random{litestl::test::SplitMix64(12)};
  int good = 0, steep = 0, shared = 0;
  LevelBench b;
  for (int i = 0; i < 240; i++) {
    const double spacing = std::array{1.0, 2.0, 5.0}[i % 3], turn = random.from(0, 360);
    const double c0 = std::cos(turn * 0.017453292519943295), s0 = std::sin(turn * 0.017453292519943295);
    const double wall = 1 + i % 10, height = random.from(1, 6), off = i % 4 == 0 ? 0 : random.from(-4, 4);
    LevelCase c{hills(spacing == 5 ? 31 : 61, 61, 8, 13), spacing, 0, {{"store", 1.3, -2.1, 14, 9, height, turn}}, 0.7};
    /* along the longer wall */
    const double away = 4.5 + wall + 2.5;
    const auto at = [&](double along, double z) {
      return PathPoint{along < 0 ? "a" : "b", 1.3 + c0 * along - s0 * away, -2.1 + s0 * along + c0 * away, z};
    };
    c.line = {{at(-24, height + off), at(24, height + off + (i % 4 == 0 ? 0 : random.from(-1, 1)))}, 5, 0.7, 0};
    b.use_case(c);
    if (!b.attempt()) {
      const std::string error = b.error();
      UT_CHECK(error.find("terrain.level_along: the line passes too close to the place \"store\"") == 0);
      const size_t slope = error.find("A slope of ");
      if (slope == std::string::npos) {
        shared++;
        UT_CHECK(error.find("Both need the ground between them") != std::string::npos);
        continue;
      }
      steep++;
      const double enough = atof(error.c_str() + slope + 11);
      UT_CHECK(enough > 0.7);
      c.line.slope = enough;
      b.use_case(c);
      b.run_ok();
      c.line.slope = enough - 0.011;
      LevelBench less(c);
      UT_CHECK(c.line.slope <= 0.7 || !less.attempt());
      c.line.slope = enough;
    }
    good++;
    check_kept(c, b);
    /* the bed isn't quietly buried either */
    const curves::HeightfieldView surface(&b.terrain().field());
    const PathPoint p = c.line.points[0], q = c.line.points[1];
    for (int k = 0; k <= 100; k++) {
      for (const double across : {-2.5, 0.0, 2.5}) {
        const double u = 0.1 + 0.8 * k / 100, x = p.x + (q.x - p.x) * u - s0 * across,
                     y = p.y + (q.y - p.y) * u + c0 * across;
        if (std::fabs(x) < spacing * 30 - 1 && std::fabs(y) < spacing * (c.h.rows / 2) - 1) {
          const double is = surface.height(x * 8192, y * 8192) / 8192;
          UT_CHECK(std::fabs(is - p.z - (q.z - p.z) * u) < 1.3 * kSameHeight);
        }
      }
    }
  }
  printf("a bed beside a building: %d fit, of them %d with a larger slope, %d share samples\n", good, steep, shared);
  UT_CHECK(good > 80 && steep > 12 && shared > 60);
}

/* The line begins on a place, as a drive does at the entrance, or crosses one. */
void test_on_a_place()
{
  LevelCase c{hills(61, 61, 8, 23), 2, 0, {{"entrance", -20, 0, 12, 10, 3, 20}, {"store", 20, 25, 8, 8, 5}}, 0.5};
  c.line = {{{"a", -20, 0, 3}, {"b", -10, 4, 3}, {"c", 28, 6, 5}}, 5, 0.5, 0};
  LevelBench b(c);
  b.run_ok();
  check_kept(c, b);
  const uint64_t cuts = b.r.outputs[0].content_hash().lo;
  std::swap(c.places[0], c.places[1]);
  b.use_case(c);
  b.run_ok();
  UT_CHECK(b.r.outputs[0].content_hash().lo == cuts);
  /* half a metre before the edge of the place, and level with it */
  c.line.points[0] = {"a", -13.4, 1.5, 3};
  c.line.points[1] = {"b", -8, 4, 3};
  b.use_case(c);
  b.run_ok();
  check_kept(c, b);
  /* across it */
  c.line.points = {{"a", -50, -10.9, 3}, {"b", 0, 7.3, 3}};
  b.use_case(c);
  b.run_ok();
  check_kept(c, b);
  /* and at other heights */
  c.line.points = {{"a", -20, 0, 3.4}, {"c", 28, 6, 5}};
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed,
                               "terrain.level_along: the line passes over the place \"entrance\" at "
                               "the distance "));
  c.line.points = {{"a", -20, 0, 3.4}, {"b", 28, 0, 3.4}};
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed, "There its bed is at the height 3.4 m, but the place is at 3 m"));
  c.line.above = 0.4;
  UT_CHECK(LevelBench(c).attempt());
  /* The line leads to the entrance and comes back beside it, 2 m higher. The first visit doesn't excuse the second. */
  c.line.above = 0;
  c.line.points = {{"a", -20, 0, 3}, {"b", 28, 0, 3}, {"c", 28, 50, 5}, {"d", -20, 12, 5}, {"e", -50, 12, 5}};
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed, "the line passes too close to the place \"entrance\""));
}

/* A closed line starts just behind a place and ends in it, so it leads to the place from both ends. */
void test_around()
{
  LevelCase c{hills(51, 51, 3, 21), 2, 0, {{"entrance", 0, 0, 10, 8, 3}}, 1};
  c.line = {{{"a", 7, 0, 3}, {"b", 30, 0, 5.3}, {"c", 0, 35, 5}, {"d", -30, 0, 5.4}, {"e", -5, 0, 3}}, 4, 1, 0, true};
  LevelBench b(c);
  b.run_ok();
  check_kept(c, b);
}

/* A kept place doesn't move the ground: with the bed's gentle slope that would reach far. */
void test_keep_moves_nothing()
{
  const Heights flat(51, 51, [](int, int) { return 0; });
  LevelCase c{flat, 2, 0, {{"mound", -30, -20, 10, 8, 3}}, 1};
  c.line = {{{"a", 0, 30, 1}, {"b", 40, 30, 1}}, 4, 0.1, 0};
  LevelBench b(c);
  b.run_ok();
  const Heights was = b.heights(3), got = b.heights();
  int moved = 0;
  for (int row = 0; row < 51; row++) {
    for (int column = 0; column < 51; column++) {
      const double x = sample_at(column, 51, 2), y = sample_at(row, 51, 2);
      const bool is_far = std::hypot(x - std::clamp(x, 0.0, 40.0), y - 30) > 2 + 2 * 2 * 1.42 + 10;
      const size_t i = size_t(row * 51 + column);
      moved += got.z[i] != was.z[i];
      UT_CHECK(!is_far || got.z[i] == was.z[i]);
    }
  }
  UT_CHECK(moved > 100);
}

/* A hut on the level ground of a yard. Its height comes from the ground there, which is calculated and rounded. */
void test_on_level_ground()
{
  LevelCase c{hills(51, 51, 6, 9), 2, 0, {{"yard", 3, 2, 24, 18, 3.7, 20}}, 0.5};
  LevelBench yard(c);
  yard.run_ok();
  c.h = yard.heights();
  c.levels = false;
  c.line = {{{"a", 3, 2, 3.7}, {"b", 3, -40, 3.7}}, 5, 0.5, 0};
  c.places.push_back({"hut", 8, 5, 4, 3, 3.7, 20});
  LevelBench b(c);
  b.run_ok();
  const Heights exact = b.heights();
  for (const double off : {1e-12, -1e-12, 1e-6, -1e-6}) {
    c.places[1].height = 3.7 + off;
    b.use_case(c);
    if (std::fabs(off) < 1e-9) {
      b.run_ok();
      UT_CHECK(same_bits(b.heights(), exact));
      UT_CHECK(unevenness(b.terrain(), c.places[0], 80) < 1e-11);
    }
    else {
      UT_CHECK(b.fails(ErrorCode::OpFailed, "terrain.level_along: the ground isn't level at the place "));
    }
  }
}

/* ---- Lines that come near themselves ---- */

void test_hairpins()
{
  Random random{litestl::test::SplitMix64(77)};
  LevelBench b;
  int good = 0, refused = 0;
  for (int i = 0; i < 150; i++) {
    const double slope = std::array{0.05, 0.2, 0.5, 1.0, 2.0}[i % 5], height = i % 2 ? 40 : 5;
    const double gap = random.from(1, 25), grade = random.from(0, 0.15), first = height * random.from(0.2, 0.6);
    const double bend = 60 * grade, more = gap * grade;
    LevelCase c{hills(51, 51, height, 21), i % 3 ? 2.0 : 5.0, 0, {}, 0.5};
    c.line = {{{"a", -30, -10, first},
               {"b", 30, -10 + random.from(-2, 2), first + bend},
               {"c", 30.5, -10 + gap, first + bend + more},
               {"d", -30, -9 + gap, first + 2 * bend + more}},
              random.from(3, 7),
              slope,
              0};
    b.use_case(c);
    if (b.attempt()) {
      good++;
      check_bed(c, c.h, b.heights());
      continue;
    }
    refused++;
    const std::string error = b.error();
    UT_CHECK(
        error.find("terrain.level_along: the line comes too close to itself, or climbs too steeply, for a slope of ") ==
        0);
    UT_CHECK(error.find(": between its distances ") != std::string::npos);
    c.line.slope = atof(error.c_str() + error.find("A slope of ") + 11);
    UT_CHECK(c.line.slope > slope);
    b.use_case(c);
    b.run_ok();
    check_bed(c, c.h, b.heights());
  }
  printf("hairpins: %d fit, %d need a larger slope\n", good, refused);
  UT_CHECK(good > 15 && refused > 25);
}

/* ---- Refused ---- */

void test_refused()
{
  LevelCase c{hills(41, 41, 5, 19), 2, 0, {{"store", 0, 0, 8, 8, 2}}, 0.5};
  c.line = {{{"a", -30, -20, 2}, {"b", 30, -20, 2}}, 5, 0.5, 0};
  const auto refuses = [&](const char *part) { return LevelBench(c).fails(ErrorCode::OpFailed, part); };
  UT_CHECK(LevelBench(c).attempt());
  c.line.width = 0;
  UT_CHECK(refuses("terrain.level_along: the width is 0, but has to be more than 0"));
  c.line.width = 5;
  c.line.slope = -0.5;
  UT_CHECK(refuses("terrain.level_along: the slope is -0.5, but has to be more than 0"));
  c.line.slope = 0.5;
  for (PathPoint &p : c.line.points) {
    p.y -= 200;
  }
  UT_CHECK(refuses("terrain.level_along: the line doesn't come near the samples of the terrain"));
  for (PathPoint &p : c.line.points) {
    p.y += 200;
  }
  /* the places have to be level already */
  c.levels = false;
  UT_CHECK(refuses("terrain.level_along: the ground isn't level at the place \"store\", so there is nothing to keep. "
                   "terrain.level has to come first, with the same places and sizes"));
  /* without places to keep it doesn't matter */
  c.keeps = false;
  UT_CHECK(LevelBench(c).attempt());

  for (int without = 0; without < 3; without++) {
    LevelBench b;
    DefMaker d(*b.table, "d1");
    const std::string ground = add_terrain(d, c.h, {2, 0});
    PlaceNodes places = add_places(d, c.places);
    (without == 0 ? places.places : without == 1 ? places.widths : places.depths) = "none";
    d.out("terrain", add_level_along(d, ground, add_straight_line(d, c.line.points), c.line, &places));
    use_defs(b, {&d});
    UT_CHECK(b.fails(ErrorCode::OpFailed, "terrain.level_along: keep, keep_widths and keep_depths belong together, but "
                                          "only some of them are linked"));
  }
  /* an empty table keeps nothing */
  LevelBench b;
  DefMaker d(*b.table, "d1");
  const std::string ground = add_terrain(d, c.h, {2, 0});
  const PlaceNodes none = add_places(d, {});
  const std::string line = add_straight_line(d, c.line.points);
  d.out("terrain", add_level_along(d, ground, line, c.line, &none));
  d.out("terrain", add_level_along(d, ground, line, c.line, nullptr));
  use_defs(b, {&d});
  b.run_ok();
  UT_CHECK(b.r.outputs[0].content_hash() == b.r.outputs[1].content_hash());
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "1bbb639c66f19dccb890e31bc75baec8",
};
std::vector<std::string> all_hashes()
{
  LevelCase c{hills(61, 71, 9, 23), 2, 5, {{"store", -31, 12, 22, 13, 4, 31}, {"hut", 40, -20, 5, 4, 1.1, 90}}, 0.5};
  c.line = {{{"a", -31, 12, 4}, {"e", -14, 9, 4}, {"b", 10.7, 1.3, 4.9}, {"c", 33.3, 40.1, 6}}, 5, 0.5, 0.06};
  LevelBench b(c);
  b.run_ok();
  Hasher128 h(ident::tag::TestOnly);
  h.h128(b.r.outputs[0].content_hash()).f64_bits(b.cut()).f64_bits(b.fill());
  return {hash_text(h.finish())};
}

/* ---- Measurements ---- */

void print_times()
{
  for (const double slope : {0.5, 0.1}) {
    for (const int count : {0, 12, 100}) {
      const Heights h(401, 401, wide_hills);
      LevelCase c{h, 5, 0, {}, slope};
      const int across = int(std::ceil(std::sqrt(double(count))));
      for (int i = 0; i < count; i++) {
        c.places.push_back({"p" + std::to_string(i), -1000 + 2000 * (i % across + 0.5) / across,
                            -1000 + 2000 * (i / across + 0.5) / across, 30, 20, 200, 37});
      }
      /* level at 200 m, so that everything fits together */
      c.line = {{{"a", -1100, 13, 200}, {"b", 0, 91, 200}, {"c", 1100, 11, 200}}, 9, slope, 0};
      double best = HUGE_VAL;
      LevelBench b(c);
      b.run_ok();
      for (int k = 1; k < 6; k++) {
        /* everything but the last op is in the cache */
        c.line.slope = slope + k * 1e-6;
        b.use_case(c);
        const auto start = std::chrono::steady_clock::now();
        b.run_ok();
        best =
            std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        UT_CHECK(b.runs("terrain.level") == 0 && b.runs("terrain.level_along") == 1);
      }
      printf("slope %.1f, %3d kept places: %6.2f ms\n", slope, count, best);
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times();
    return 0;
  }
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("    \"%s\",\n", got[0].c_str());
    return 0;
  }
  test_bed();
  test_bends();
  test_beside_a_wall();
  test_on_a_place();
  test_around();
  test_keep_moves_nothing();
  test_on_level_ground();
  test_hairpins();
  test_refused();
  UT_CHECK(is_text(got[0], kHashes[0]));
  return ut_test_end();
}
