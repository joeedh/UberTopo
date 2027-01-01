/* gen/water: rivers in water.river, water.at, water.body and water.cover, without coredcc
 * (docs/plans/2026-12-30-water/stage-3-rivers.md). */

#include "support/splitmix64.h"
#include "support/water_bodies.h"

#include "litestl/util/task.h"

#include <cstdio>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* ---- Graphs ---- */

struct RiverCase {
  Heights h;
  PathPoints line;
  double spacing = 2;
  int64_t margin = 0;
  double reach = 30;
  LevelPlaces lakes = {};
  /** Another river after the first one. */
  PathPoints second = {};
  /** With a width of more than 0, ground.descend gives the line its heights, and terrain.level_along digs a bed that
   * looks at the ground this far around it. */
  double dug = 0;
  LevelPlaces at = {{"here", 0, 0}};
  double farthest = 50;
  int64_t steps = kFine, block = 10;
  /** A road on a dam along this line, 1 m above the ground and the water. */
  PathPoints dam = {};
  /** Lakes are added after the river. Or the river gets lakes from another ground. */
  bool lakes_last = false, other_ground = false;
};

/** The outputs: 0 the ground, 1 the water, 2 the river's width, 3 to 5 what water.at gives, 6 the cover, 7 and 8 the
 * bodies of the water and of the ground, and 9 the ground that this has, with the dam. */
struct RiverBench : Bench {
  explicit RiverBench(const RiverCase &c)
  {
    table = &product_table();
    options.tier = RunTier::Strict;
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = c.spacing;
    o.margin = c.margin;
    o.block = c.block;
    std::string ground = add_terrain(d, c.h, o), curve = add_straight_line(d, c.line);
    if (c.dug > 0) {
      curve = d.add("ground.descend", {{"terrain", ground}, {"curve", curve}, {"width", number(c.dug)}});
      LevelLine bed;
      bed.above = 1;
      ground = add_level_along(d, ground, curve, bed, nullptr);
    }
    std::string before = "none";
    if (!c.lakes.empty() && !c.lakes_last) {
      Heights changed = c.h;
      changed.at(0, 0) += 0.5;
      before = add_lakes(d, c.other_ground ? add_terrain(d, changed, o) : ground, "none", c.lakes);
    }
    const std::string first = add_river(d, ground, before, curve, c.reach);
    std::string water = first;
    if (!c.second.empty()) {
      water = add_river(d, ground, first, add_straight_line(d, c.second), c.reach);
    }
    if (c.lakes_last) {
      water = add_lakes(d, ground, water, c.lakes);
    }
    const std::string at = d.add("water.at", {{"water", water},
                                              {"terrain", ground},
                                              {"at", add_places(d, c.at).places},
                                              {"farthest", number(c.farthest)}});
    const std::string cover = d.add("water.cover", {{"terrain", ground}, {"water", water}});
    std::string with_dam = ground;
    if (!c.dam.empty()) {
      const std::string road = d.add("ground.follow", {{"terrain", cover},
                                                       {"curve", add_straight_line(d, c.dam)},
                                                       {"spacing", number(5)},
                                                       {"above", number(1)}});
      LevelLine bed;
      bed.width = 8;
      bed.above = 0.2;
      with_dam = add_level_along(d, ground, road, bed, nullptr);
    }
    d.out("terrain", ground);
    d.out("water", water);
    d.out("float", other_output(first, "widest"));
    d.out("column", at);
    d.out("column", other_output(at, "distance"));
    d.out("column", other_output(at, "surface"));
    d.out("terrain", cover);
    d.out("body", d.add("water.body", {{"terrain", ground}, {"water", water}, {"steps", whole(c.steps)}}));
    d.out("body", add_ground(d, with_dam, o));
    d.out("terrain", with_dam);
    use_defs(*this, {&d});
  }

  template <typename T> const T &object(int output) const
  {
    return static_cast<const T &>(*r.outputs[output].object());
  }
  const Water &water() const
  {
    return object<Water>(1);
  }
  double widest() const
  {
    return r.outputs[2].value().f[0];
  }
  double at(int output, int row) const
  {
    return object<ColumnValues>(output).cells().number(row);
  }
  double depth(int row) const
  {
    return at(3, row);
  }
  double distance(int row) const
  {
    return at(4, row);
  }
  double surface(int row) const
  {
    return at(5, row);
  }
  const Body &body() const
  {
    return object<Body>(7);
  }
  const Body &ground_body() const
  {
    return object<Body>(8);
  }

private:
  static std::string add_lakes(DefMaker &d, const std::string &ground, const std::string &before,
                               const LevelPlaces &lakes)
  {
    const std::string places = add_places(d, lakes).places;
    const std::string levels =
        d.add("column.by_text", {{"keys", d.add("attr.get", {{"items", places}, {"name", "key"}})},
                                 {"numbers", named_numbers(lakes, &LevelPlace::height)}});
    return d.add("water.lake", {{"terrain", ground},
                                {"before", before},
                                {"places", places},
                                {"levels", levels},
                                {"closed", flag_value(false)}});
  }
  static std::string add_river(DefMaker &d, const std::string &ground, const std::string &before,
                               const std::string &curve, double reach)
  {
    return d.add("water.river",
                 {{"terrain", ground}, {"before", before}, {"curve", curve}, {"reach", number(reach)}});
  }
};

bool refuses(const RiverCase &c, const char *part)
{
  return RiverBench(c).fails(ErrorCode::OpFailed, part);
}

/* ---- Grounds ----
 *
 * 61 x 61 samples, 2 m apart, so 60 m in each direction from the middle. */

Heights ground_of(const std::function<double(double x, double y)> &height)
{
  return Heights(61, 61, [&](int row, int column) { return height((column - 30) * 2.0, (row - 30) * 2.0); });
}

/* A valley along x that falls by 1 cm for each metre. The surface goes through squares exactly, but for the outermost
 * cells. */
double valley_height(double x, double y)
{
  return y * y / 50 - 0.01 * x;
}
/* A line in its middle that is 1 m above the ground. The shores are sqrt(50) = 7.07 m from it. */
const PathPoints kMiddle = {{"a", -70, 0, 1.7}, {"b", 70, 0, 0.3}};

RiverCase valley()
{
  return {ground_of(valley_height), kMiddle};
}

/* A steeper valley with a round hollow at x = 20, whose bottom is at -3 m. East of it the ground rises. */
RiverCase valley_with_lake()
{
  RiverCase c{ground_of([](double x, double y) {
                const double floor = -0.05 * x + 0.2 * std::max(0.0, x - 20) + y * y / 50;
                return std::min(floor, ((x - 20) * (x - 20) + y * y) / 40 - 3);
              }),
              {{"a", -70, 0, 4.4}, {"b", 10, 0, 0}, {"c", 20, 0, 0}}};
  c.lakes = {{"tarn", 20, 0, 1, 1, 0}};
  return c;
}

/* The heights of a surface at its samples, in metres. */
Heights metres_of(const curves::Heightfield &f)
{
  return Heights(int(f.ny), int(f.nx),
                 [&](int row, int column) { return f.z[row * int(f.nx) + column] / terrain::kSteps; });
}

/* The full check, closed triangles, and as many spaces as wanted. */
bool is_good_body(const Body &body, const DrawnBody &drawn, int spaces)
{
  return passes_body_check(body) && drawn.is_closed() && drawn.volume() > 0 && int(spaces_of(body).size()) == spaces;
}

/* ---- The water ---- */

void test_straight_river()
{
  RiverCase c = valley();
  c.at = {{"in", 10, 3}, {"bank", -20, 10}, {"far", 0, 59}};
  c.farthest = 20;
  RiverBench b(c);
  b.run_ok();
  const Water &w = b.water();
  UT_CHECK(w.sources().size() == 1 && w.sources()[0].kind == water::WaterKind::River);
  /* a straight line between the last wet node and the first dry one */
  UT_CHECK(std::fabs(b.widest() - 2 * std::sqrt(50)) < 0.01);
  for (int row = 0; row < w.fine_rows(); row++) {
    for (int column = 0; column < w.fine_columns(); column++) {
      const double y = (row - 120) * 0.5;
      UT_CHECK(w.node(row, column) == (y * y < 50 ? 1 : 0));
    }
  }
  UT_CHECK(std::fabs(b.depth(0) - (1 - 9.0 / 50)) < 1e-3 && b.distance(0) == 0);
  UT_CHECK(std::fabs(b.surface(0) - 0.9) < 1e-3);
  UT_CHECK(b.depth(1) == 0 && std::fabs(b.distance(1) - (10 - std::sqrt(50))) < 0.1);
  UT_CHECK(b.depth(2) == 0 && b.distance(2) > 20 && b.distance(2) < 20.001);

  const DrawnBody drawn(b.body());
  UT_CHECK(is_good_body(b.body(), drawn, 1));
  UT_CHECK(has_good_ends(drawn, DrawnBody(b.ground_body()), 60, 60, 2));
  for (const DrawnTriangle &t : drawn.triangles()) {
    for (const Spot &p : t.corners) {
      const double top = 1 - 0.01 * p[0];
      UT_CHECK(t.name != "water" || std::fabs(p[2] - top) < 1e-3);
      UT_CHECK(t.name != "water_bed" || p[2] < top - 0.099);
      /* sqrt(50) and at most three cells, slantwise at a corner that is filled */
      UT_CHECK(std::fabs(p[1]) < 7.1 + 3 * 0.5);
    }
  }
}

/* Only the nodes on the line are wet. The next ones, half a metre away, are 0.15 m above the water. */
void test_narrow_river()
{
  RiverCase c{ground_of([](double x, double y) { return std::min(y * y, 30.0) - 0.01 * x; }),
              {{"a", -70, 0, 0.8}, {"b", 70, 0, -0.6}}};
  RiverBench b(c);
  b.run_ok();
  UT_CHECK(std::fabs(b.widest() - 0.4) < 0.01);
}

/* A spring: the ground rises behind the beginning of the line. */
void test_spring()
{
  RiverCase c{ground_of([](double x, double y) { return y * y / 50 - 0.05 * x + 0.5 * std::max(0.0, -30 - x); }),
              {{"spring", -28, 0, 2.4}, {"b", 72, 0, -2.6}}};
  c.at = {{"behind", -40, 0}, {"in", 0, 0}};
  RiverBench b(c);
  b.run_ok();
  UT_CHECK(b.depth(0) == 0 && b.distance(0) > 5 && std::fabs(b.depth(1) - 1) < 1e-3);
  UT_CHECK(is_good_body(b.body(), DrawnBody(b.body()), 1));
}

void test_river_into_lake()
{
  RiverCase c = valley_with_lake();
  c.at = {{"lake", 20, 0}, {"river", -40, 0}};
  for (const int64_t steps : {4, 2}) {
    c.steps = steps;
    RiverBench b(c);
    b.run_ok();
    UT_CHECK(b.water().sources().size() == 2);
    UT_CHECK(std::fabs(b.depth(0) - 3) < 1e-3 && std::fabs(b.surface(0)) < 1e-3);
    /* the line is 2.75 m high there, and the ground 2 m */
    UT_CHECK(std::fabs(b.depth(1) - 0.75) < 1e-3 && std::fabs(b.surface(1) - 2.75) < 1e-3);
    /* one piece of water with one space */
    const DrawnBody drawn(b.body());
    UT_CHECK(is_good_body(b.body(), drawn, 1));
    UT_CHECK(std::fabs(drawn.height(-40.3, 0.3) - 2.7665) < 0.01 && std::fabs(drawn.height(24, 1)) < 0.01);
  }
}

/* A river from the west and one from the east. */
void test_two_rivers_into_lake()
{
  RiverCase c{ground_of([](double x, double y) {
                return std::min(0.05 * std::fabs(x) - 0.6 + y * y / 50, (x * x + y * y) / 40 - 3);
              }),
              {{"a", -70, 0, 4.4}, {"b", -10, 0, 0.4}, {"c", 0, 0, 0.4}}};
  c.lakes = {{"tarn", 0, 0, 1, 1, 0.4}};
  c.second = {{"a", 70, 0, 4.4}, {"b", 10, 0, 0.4}, {"c", 0, 0, 0.4}};
  RiverBench b(c);
  b.run_ok();
  UT_CHECK(b.water().sources().size() == 3);
  UT_CHECK(is_good_body(b.body(), DrawnBody(b.body()), 1));
}

/* ---- Errors ---- */

void test_line_refused()
{
  RiverCase c = valley();
  c.line = {{"a", -70, 0, 0.3}, {"b", 70, 0, 1.7}};
  UT_CHECK(refuses(c, "water.river: the line rises: at x "));
  c.line = {{"a", -70, 0, 1.7}, {"b", 30, 0, 0.7}};
  UT_CHECK(refuses(c, "water.river: the river ends at x 30 m and y 0 m, inside the tile and not in a lake"));
  c.line = {{"a", -70, 0, 0.2}, {"b", 70, 0, -1.2}};
  UT_CHECK(refuses(c, "water.river: the line has no water at x -60 m and y 0 m"));
  c = valley();
  c.reach = 3;
  UT_CHECK(refuses(c, "side at x "));
  UT_CHECK(refuses(c, ": its water gets more than 3 m (`reach`) from the line. It has to be "));
  c.reach = 0;
  UT_CHECK(refuses(c, "water.river: the reach is 0, but has to be more than 0"));

  /* the water between the two legs is as near to one as to the other, and they are not at one height */
  RiverCase bend{ground_of([](double x, double y) {
                   return 0.5 * std::max(0.0, std::fabs(y) - 30) + 0.5 * std::max(0.0, x - 20);
                 }),
                 {{"a", -70, 10, 3}, {"b", 0, 10, 2}, {"c", 0, -10, 1.7}, {"d", -70, -10, 1}}};
  bend.reach = 90;
  UT_CHECK(refuses(bend, "water.river: the river has a bend that is too tight at x "));
}

void test_lake_refused()
{
  RiverCase c = valley_with_lake();
  c.line = {{"a", -70, 0, 5.2}, {"b", 20, 0, 0.8}};
  UT_CHECK(refuses(c, "water.river: the river comes to the lake \"tarn\" 0.8 m too high at x 20 m and y 0 m"));
  c = valley_with_lake();
  c.other_ground = true;
  UT_CHECK(refuses(c, "water.river: the water was made for another terrain"));
  c = valley_with_lake();
  c.line = kMiddle;
  c.h = valley().h;
  c.lakes = {{"late", 0, 40, 1, 1, 33}};
  c.lakes_last = true;
  UT_CHECK(refuses(c, "water.lake: the water before has a river"));

  /* the lake fills the valley up to the edge of the tile, so it would run out where the river begins */
  RiverCase flat{ground_of([](double x, double y) {
                   return std::min(valley_height(x, y), ((x - 20) * (x - 20) + y * y) / 40 - 3);
                 }),
                 {{"a", -70, 0, 0.75}, {"b", 20, 0, 0.7}}};
  flat.lakes = {{"tarn", 20, 0, 1, 1, 0.8}};
  UT_CHECK(refuses(flat, "water.river: the river begins at x -60 m and y 0 m"));
  UT_CHECK(refuses(flat, "and that isn't above the lake \"tarn\", in which it ends (level 0.8 m)"));

  /* a pond below the river, in its way */
  RiverCase pond{ground_of([](double x, double y) { return std::min(valley_height(x, y), (x * x + y * y) / 10 - 2); }),
                 kMiddle};
  pond.lakes = {{"pond", 0, 0, 1, 1, -1}};
  UT_CHECK(refuses(pond, "water.river: the river and the lake \"pond\" cover the same ground at x "));
}

void test_rivers_refused()
{
  RiverCase c = valley();
  c.second = {{"a", -20, 20, 1.3}, {"b", 0, 0, 1}};
  UT_CHECK(refuses(c, "water.river: the river ends at x 0 m and y 0 m in the river with the id "));
  UT_CHECK(refuses(c, "Two rivers can't meet. Each of them can flow into the same lake"));

  /* two valleys: the shores are 5.9 m apart */
  RiverCase two{ground_of([](double x, double y) { return valley_height(x, std::fabs(y) - 10); }),
                {{"a", -70, 10, 1.7}, {"b", 70, 10, 0.3}}};
  two.second = {{"a", -70, -10, 1.7}, {"b", 70, -10, 0.3}};
  UT_CHECK(refuses(two, " m apart at x "));
  UT_CHECK(refuses(two, "They need about 12 m of land between them, 6 times the distance between two samples"));
}

/* ---- The cover, and a dam ---- */

void test_cover()
{
  const RiverCase c = valley_with_lake();
  RiverBench b(c);
  b.run_ok();
  const Water &w = b.water();
  const Heights cover = metres_of(b.object<Terrain>(6).field()), level = metres_of(w.surface());
  const double gap = c.spacing / kFine;
  int cells = 0;
  for (int row = 0; row + 1 < w.fine_rows(); row++) {
    for (int column = 0; column + 1 < w.fine_columns(); column++) {
      if (!w.cell(row, column)) {
        continue;
      }
      cells++;
      const double x = (column + 0.5 - (w.fine_columns() - 1) / 2.0) * gap;
      const double y = (row + 0.5 - (w.fine_rows() - 1) / 2.0) * gap;
      const double water = surface_at(level, c.spacing, x, y).height, now = surface_at(cover, c.spacing, x, y).height;
      /* the steepest banks rise by 1.1 m from one sample to the next */
      UT_CHECK(now > water - 0.005 && now < std::max(water, surface_at(c.h, c.spacing, x, y).height) + 0.5);
    }
  }
  UT_CHECK(cells > 1000);
  for (int row = 0; row < c.h.rows; row++) {
    for (int column = 0; column < c.h.columns; column++) {
      const double before = c.h.z[size_t(row * c.h.columns + column)];
      const double now = cover.z[size_t(row * c.h.columns + column)];
      UT_CHECK(now > before - 1e-3);
      if (std::abs(row - 30) > 12) {
        /* the lake has a radius of 11 m, and the river is narrower */
        UT_CHECK(std::fabs(now - before) < 1e-3);
      }
    }
  }
}

/* The water and its body are those of the ground without the dam, and the body of the ground has it. */
void test_dam()
{
  RiverCase c{ground_of([](double x, double y) { return y * y / 600 - 0.01 * x; }),
              {{"a", -70, 0, 1.2}, {"b", 70, 0, -0.2}}};
  RiverBench without(c);
  without.run_ok();
  c.dam = {{"a", 6, -70}, {"b", 10, 70}};
  RiverBench b(c);
  b.run_ok();
  const DrawnBody drawn(b.body());
  UT_CHECK(is_good_body(b.body(), drawn, 1) && passes_body_check(b.ground_body()));
  UT_CHECK(b.water().ground() == without.water().ground());
  /* the river has a width of 35 m, and goes on under the dam */
  const Heights ground = metres_of(b.object<Terrain>(9).field());
  for (double y = -15; y <= 15; y += 1.5) {
    const double x = 8 + 2 * y / 70, water = drawn.height(x, y);
    UT_CHECK(std::fabs(water - (0.5 - 0.01 * x)) < 0.02);
    UT_CHECK(surface_at(ground, c.spacing, x, y).height > water + 0.5);
  }
  UT_CHECK(surface_at(ground, c.spacing, 40, 0).height < drawn.height(40, 0) - 0.4);
}

/* ---- Many rivers ---- */

/* Slanting ground with hills, a cross slope and a line with slight bends. */
RiverCase random_case(litestl::test::SplitMix64 &random, int number)
{
  const auto unit = [&](double from, double to) {
    return from + (to - from) * double(random.below(1 << 20)) / (1 << 20);
  };
  const double spacing = std::array{1.0, 2.0, 5.0}[size_t(number % 3)], half = 20 * spacing;
  const double fall = unit(0.005, 0.015), cross = unit(-0.03, 0.03);
  double waves[5][3];
  for (auto &w : waves) {
    const double length = unit(12, 25) * spacing, turn = unit(0, 6.28);
    w[0] = std::cos(turn) * 6.28 / length;
    w[1] = std::sin(turn) * 6.28 / length;
    w[2] = unit(0, 6.28);
  }
  RiverCase c{Heights(41, 41, [&](int row, int column) {
                const double x = (column - 20) * spacing, y = (row - 20) * spacing;
                double z = 60 - fall * x + cross * y;
                for (const auto &w : waves) {
                  z += 0.05 * spacing * std::sin(w[0] * x + w[1] * y + w[2]);
                }
                return z;
              }),
              {}};
  for (int i = 0; i < 5; i++) {
    c.line.push_back({std::string(1, char('a' + i)), (i - 2) * 0.6 * half, unit(-0.02, 0.02) * half});
  }
  c.spacing = spacing;
  c.margin = number % 2 ? 5 : 0;
  c.dug = 5 + 5 * spacing;
  return c;
}

/* A little more than what throwaway programs found on other grounds (stage-3-rivers.md). */
void test_random_rivers()
{
  litestl::test::SplitMix64 random(20261232);
  ShoreGaps gaps[2];
  for (int number = 0; number < 9; number++) {
    RiverCase c = random_case(random, number);
    for (const int64_t steps : {4, 2}) {
      c.steps = steps;
      RiverBench b(c);
      b.run_ok();
      const Water &w = b.water();
      const DrawnBody drawn(b.body());
      UT_CHECK(is_good_body(b.body(), drawn, int(spaces_of(b.body()).size())));
      const Heights level = metres_of(w.surface());
      const double gap = c.spacing / kFine, half = (20 - double(c.margin)) * c.spacing;
      for (int row = 0; row < w.fine_rows(); row++) {
        for (int column = 0; column < w.fine_columns(); column++) {
          const double x = (column - (w.fine_columns() - 1) / 2.0) * gap;
          const double y = (row - (w.fine_rows() - 1) / 2.0) * gap;
          if (std::fabs(x) < half && std::fabs(y) < half && w.node(row, column)) {
            UT_CHECK(std::fabs(drawn.height(x, y) - surface_at(level, c.spacing, x, y).height) < 0.02);
          }
        }
      }
      gaps[steps == 2].add(drawn, DrawnBody(b.ground_body()), half, half);
    }
  }
  for (int i = 0; i < 2; i++) {
    printf("steps %d: %.3g m of %.5g m of the sides can be seen, up to %.3g m high\n", i ? 2 : 4, gaps[i].length,
           gaps[i].all, gaps[i].highest);
    UT_CHECK(gaps[i].all > 500 && gaps[i].length < (i ? 0.03 : 0.01) * gaps[i].all && gaps[i].highest < (i ? 2 : 1));
  }
}

/* ---- The value ---- */

/* A lake that changes far from the river leaves the ids and the shapes of the river's faces. */
void test_ids()
{
  RiverCase c{ground_of([](double x, double y) {
                return std::min(valley_height(x, y), (x * x + (y - 40) * (y - 40)) / 60 + 1);
              }),
              kMiddle};
  c.lakes = {{"mere", 0, 40, 1, 1, 3}};
  RiverBench before(c);
  before.run_ok();
  c.lakes[0].height = 3.5;
  RiverBench after(c);
  after.run_ok();
  const auto old = faces_by_id(before.body()), now = faces_by_id(after.body());
  int of_river = 0;
  for (const auto &[id, text] : old) {
    /* the first corner is `x,y,z` after the class and the material, in steps */
    long long x = 0, y = 0, z = 0;
    UT_CHECK(sscanf(text.c_str(), "%*s %*s %lld,%lld,%lld", &x, &y, &z) == 3);
    if (y < 15 * 8192) {
      of_river++;
      const auto same = now.find(id);
      UT_CHECK(same != now.end() && same->second == text);
    }
  }
  UT_CHECK(of_river > 12 && old != now);
}

void test_threads()
{
  const RiverCase c = valley_with_lake();
  std::array<std::string, 3> wanted;
  for (const int threads : {1, 2, 7}) {
    const litestl::task::ScopedBandCount bands(threads);
    RiverBench b(c);
    b.run_ok();
    const std::array<std::string, 3> got = {hashes_of(b.water(), water::kWaterType)[0],
                                            hashes_of(b.body(), shape::kBodyType)[0],
                                            hashes_of(b.object<Terrain>(6), terrain::kTerrainType)[0]};
    for (size_t i = 0; i < got.size(); i++) {
      wanted[i] = wanted[i].empty() ? got[i] : wanted[i];
      UT_CHECK(is_text(got[i], wanted[i].c_str()));
    }
  }
}

void test_saved()
{
  /* few samples, as each byte is tried */
  RiverCase c{Heights(9, 13,
                      [](int row, int column) {
                        const double x = (column - 6) * 2.0, y = (row - 4) * 2.0;
                        return y * y / 8 - 0.05 * x;
                      }),
              {{"a", -20, 0, 2}, {"b", 20, 0, 0}}};
  c.block = 1;
  RiverBench b(c);
  b.run_ok();
  const SavedForm form(water::kWaterType, product_table());
  UT_CHECK(form.check(b.water(), 1) > 0);
  form.check_rename(b.water());
  UT_CHECK(listed_ids(form.fns, b.water()).elements.size() == 1);
}

} // namespace

int main()
{
  test_straight_river();
  test_narrow_river();
  test_spring();
  test_river_into_lake();
  test_two_rivers_into_lake();
  test_line_refused();
  test_lake_refused();
  test_rivers_refused();
  test_cover();
  test_dam();
  test_random_rivers();
  test_ids();
  test_threads();
  test_saved();
  return ut_test_end();
}
