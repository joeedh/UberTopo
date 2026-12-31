/* gen/terrain: ground.descend and terrain.basin (docs/plans/2026-12-30-water/stage-3-rivers.md), without coredcc. */

#include "support/ground_level.h"

#include "ubertopo/shape/path/measured.h"

#include <optional>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using Height = std::function<double(double x, double y)>;

/* 41 x 41 samples, 2 m apart, so 40 m in each direction from the middle. */
constexpr int kSamples = 41;
constexpr double kSpacing = 2, kHalf = 40;
Heights ground_of(const Height &height)
{
  return Heights(kSamples, kSamples, [&](int row, int column) {
    return height(sample_at(column, kSamples, kSpacing), sample_at(row, kSamples, kSpacing));
  });
}

/* ---- ground.descend ---- */

struct DescendCase {
  Heights h;
  PathPoints line = {{"a", -50, 0}, {"b", 50, 0}};
  double width = 10, spacing = 50, below = 0.5, least_fall = 0.0005;
  /** The input's default without it. */
  std::optional<double> lowest = {};
};

/* The output is the line with its new heights. */
struct DescendBench : Bench {
  explicit DescendBench(const DescendCase &c)
  {
    table = &product_table();
    options.tier = RunTier::Strict;
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = kSpacing;
    std::map<std::string, From> given = {{"terrain", add_terrain(d, c.h, o)},
                                         {"curve", add_straight_line(d, c.line)},
                                         {"width", number(c.width)},
                                         {"spacing", number(c.spacing)},
                                         {"below", number(c.below)},
                                         {"least_fall", number(c.least_fall)}};
    if (c.lowest) {
      given.emplace("lowest", number(*c.lowest));
    }
    d.out("curve", d.add("ground.descend", given));
    use_defs(*this, {&d});
  }
  /* Calls visit(x, y, height) every half metre on the samples. */
  template <typename Visit> void each_place(Visit &&visit) const
  {
    const shape::Measured line(static_cast<const shape::Path &>(*r.outputs[0].object()));
    for (double at = 0; at <= line.length(); at += 0.5) {
      const Frame frame = line.at_distance(at);
      if (std::fabs(frame.at[0]) <= kHalf && std::fabs(frame.at[1]) <= kHalf) {
        visit(frame.at[0], frame.at[1], frame.at[2]);
      }
    }
  }
};

bool descend_refuses(const DescendCase &c, const char *part)
{
  return DescendBench(c).fails(ErrorCode::OpFailed, part);
}

void test_descend_on_slope()
{
  /* the lowest ground within 5 m of the line is 0.15 m below that on it */
  DescendCase c{ground_of([](double x, double y) { return 10 - 0.02 * x + 0.03 * y; })};
  DescendBench b(c);
  b.run_ok();
  int places = 0;
  b.each_place([&](double x, double, double z) {
    places++;
    UT_CHECK(std::fabs(z - (10 - 0.02 * x - 0.15 - 0.5)) < 0.01);
  });
  UT_CHECK(places > 150);
}

void test_descend_never_rises()
{
  /* level ground, and the same with a hill in the way */
  for (const double hill : {0.0, 3.0}) {
    DescendCase c{ground_of([&](double x, double) { return 5 + hill * std::max(0.0, 1 - x * x / 100); })};
    c.least_fall = 0.002;
    c.spacing = 10;
    DescendBench b(c);
    b.run_ok();
    double last = HUGE_VAL, first = -HUGE_VAL;
    b.each_place([&](double, double, double z) {
      first = std::max(first, z);
      UT_CHECK(z <= 4.5 + 0.01 && z <= last - 0.5 * 0.002 + 1e-6);
      last = z;
    });
    UT_CHECK(first > 4.4 && last > 4);
  }
}

void test_descend_on_hills()
{
  /* a hillside with waves. Every place is below the lowest ground on both sides, but for a little between the rows */
  const auto height = [](double x, double y) {
    return 30 - 0.03 * x + 0.05 * y + 0.8 * std::sin(x / 9 + y / 14) + 0.3 * std::cos(x / 5 - y / 6);
  };
  DescendCase c{ground_of(height)};
  c.line = {{"a", -50, -12}, {"b", -10, 6}, {"c", 20, -4}, {"d", 50, 8}};
  c.spacing = 10;
  DescendBench b(c);
  b.run_ok();
  double last = HUGE_VAL;
  b.each_place([&](double x, double y, double z) {
    UT_CHECK(z <= surface_at(c.h, kSpacing, x, y).height - c.below + 0.25 && z < last);
    last = z;
  });
}

/* Ground that falls by `drop` metres in the 10 m after x = 10, and hardly at all elsewhere. */
DescendCase before_hollow(double drop)
{
  DescendCase c{ground_of([=](double x, double) { return 5 - 0.02 * x - drop * std::clamp((x - 10) / 10, 0.0, 1.0); })};
  c.spacing = 10;
  return c;
}

void test_descend_lowest()
{
  const auto height_at = [](const DescendCase &c, double place) {
    DescendBench b(c);
    b.run_ok();
    double last = HUGE_VAL, found = HUGE_VAL;
    b.each_place([&](double x, double y, double z) {
      UT_CHECK(z <= last + 1e-6 && (z <= surface_at(c.h, kSpacing, x, y).height - c.below + 0.01 || c.lowest));
      UT_CHECK(z >= c.lowest.value_or(-HUGE_VAL) - 1e-6);
      last = z;
      found = std::fabs(x - place) < 0.3 ? z : found;
    });
    return found;
  };
  DescendCase c = before_hollow(3);
  const double without = height_at(c, 30), before = height_at(c, -30);
  UT_CHECK(without < 1.5);
  c.lowest = 3;
  UT_CHECK(std::fabs(height_at(c, 20) - 3) < 1e-6 && std::fabs(height_at(c, 38) - 3) < 1e-6);
  UT_CHECK(height_at(c, -30) >= before - 2e-3);
  /* one that the line never gets down to changes nothing */
  c.lowest = -20;
  UT_CHECK(height_at(c, 30) == without && height_at(c, -30) == before);
}

/* The line is lower before a place where the ground is steeper than a river may be. */
void test_descend_before_steep_ground()
{
  const DescendCase c = before_hollow(4);
  DescendBench b(c);
  b.run_ok();
  double last = HUGE_VAL, deepest = 0;
  b.each_place([&](double x, double y, double z) {
    UT_CHECK(last == HUGE_VAL || (z < last && last - z <= 0.5 * 0.25 + 1e-6));
    deepest = std::max(deepest, surface_at(c.h, kSpacing, x, y).height - z);
    last = z;
  });
  UT_CHECK(deepest > 1 && deepest < 5.5);
  UT_CHECK(descend_refuses(before_hollow(25), "ground.descend: the ground falls too steeply for a river after the "));
}

void test_descend_refused()
{
  DescendCase c{ground_of([](double, double) { return 5; })};
  c.width = -1;
  UT_CHECK(descend_refuses(c, "ground.descend: the width is -1, but has to be at least 0"));
  c.width = 10;
  c.spacing = 0;
  UT_CHECK(descend_refuses(c, "ground.descend: the spacing is 0, but has to be at least "));
  c.spacing = 50;
  c.least_fall = -0.5;
  UT_CHECK(descend_refuses(c, "ground.descend: the least fall is -0.5, but has to be at least 0"));
  DescendCase steep{ground_of([](double x, double) { return 100 - 0.6 * x; })};
  UT_CHECK(descend_refuses(steep, "ground.descend: the ground falls too steeply for a river"));
  DescendCase beside{ground_of([](double, double) { return 5; })};
  beside.line = {{"a", -50, 100}, {"b", 50, 100}};
  UT_CHECK(descend_refuses(beside, "ground.descend: the curve never enters the samples of the terrain"));
}

/* ---- terrain.basin ---- */

struct BasinCase {
  Heights h;
  /** The outline begins at this corner. */
  double x = -20, y = -15, width = 40, depth_of_area = 30;
  Value z_axis = vector_value(0, 0, 1);
  double depth = 3, slope = 0.5;
};

/* The output is the ground. */
struct BasinBench : Bench {
  explicit BasinBench(const BasinCase &c)
  {
    table = &product_table();
    options.tier = RunTier::Strict;
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = kSpacing;
    const std::string area =
        d.add("profile.rect", {{"width", number(c.width)}, {"depth", number(c.depth_of_area)}});
    const std::string frame = d.add("frame.make", {{"at", vector_value(c.x, c.y, 0)}, {"z", c.z_axis}});
    d.out("terrain", d.add("terrain.basin", {{"terrain", add_terrain(d, c.h, o)},
                                             {"area", area},
                                             {"frame", frame},
                                             {"depth", number(c.depth)},
                                             {"slope", number(c.slope)}}));
    use_defs(*this, {&d});
  }
};

bool basin_refuses(const BasinCase &c, const char *part)
{
  return BasinBench(c).fails(ErrorCode::OpFailed, part);
}

void test_basin()
{
  BasinCase c{ground_of([](double, double) { return 7; })};
  BasinBench b(c);
  b.run_ok();
  const Terrain &made = static_cast<const Terrain &>(*b.r.outputs[0].object());
  UT_CHECK(made.rows() == kSamples && made.columns() == kSamples && made.spacing() == kSpacing);
  for (int row = 0; row < kSamples; row++) {
    for (int column = 0; column < kSamples; column++) {
      const double x = sample_at(column, kSamples, kSpacing), y = sample_at(row, kSamples, kSpacing);
      /* how far it is to the outline, which goes through samples */
      const double far = std::min({x + 20, 20 - x, y + 15, 15 - y});
      const double wanted = 7 - std::clamp(0.5 * far, 0.0, 3.0);
      UT_CHECK(std::fabs(made.field().z[row * kSamples + column] / terrain::kSteps - wanted) < 1e-3);
    }
  }
}

void test_basin_refused()
{
  const Heights flat = ground_of([](double, double) { return 7; });
  BasinCase c{flat};
  c.depth = 0;
  UT_CHECK(basin_refuses(c, "terrain.basin: the depth is 0, but has to be more than 0"));
  c.depth = 3;
  c.slope = -0.5;
  UT_CHECK(basin_refuses(c, "terrain.basin: the slope is -0.5, but has to be more than 0"));
  c = BasinCase{flat};
  c.z_axis = vector_value(0, 0.25, 1);
  UT_CHECK(basin_refuses(c, "terrain.basin: the frame is tilted"));
  c = BasinCase{flat};
  c.x = 100;
  UT_CHECK(basin_refuses(c, "outside the samples of the terrain"));
  c = BasinCase{flat};
  c.x = c.y = 0.5;
  c.width = c.depth_of_area = 0.5;
  UT_CHECK(basin_refuses(c, "terrain.basin: no sample of the terrain lies in the area"));
}

} // namespace

int main()
{
  test_descend_on_slope();
  test_descend_never_rises();
  test_descend_on_hills();
  test_descend_lowest();
  test_descend_before_steep_ground();
  test_descend_refused();
  test_basin();
  test_basin_refused();
  return ut_test_end();
}
