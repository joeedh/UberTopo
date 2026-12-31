/* gen/water: the type water, and the ops water.lake and water.at (docs/plans/2026-12-30-water.md, stage 1), without
 * coredcc. */

#include "support/splitmix64.h"
#include "support/water_cases.h"

#include "litestl/util/task.h"

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kPi = 3.14159265358979323846;

/* ---- Grounds with known lakes ----
 *
 * 61 x 61 samples, 2 m apart, so 60 m in each direction from the middle. */

Heights ground_of(const std::function<double(double x, double y)> &height)
{
  return Heights(61, 61, [&](int row, int column) { return height((column - 30) * 2.0, (row - 30) * 2.0); });
}

/* A round bowl. The surface goes through squares exactly, but for the outermost cells. At the level L the radius is
 * sqrt(200 L). */
Heights bowl()
{
  return ground_of([](double x, double y) { return (x * x + y * y) / 200; });
}

/* A round trench with an island of 9 m in the middle, lowest at a radius of 30 m. */
Heights trench()
{
  return ground_of([](double x, double y) {
    const double t = x * x + y * y - 900;
    return t * t / 90000;
  });
}

/* Two equal hollows at x = -30 and 30, with a pass of 9 m between them. */
Heights two_hollows()
{
  return ground_of([](double x, double y) {
    const double t = x * x - 900;
    return t * t / 90000 + y * y / 100;
  });
}
constexpr const char *kWest = "west", *kEast = "east";
LevelPlaces hollows(double west, double east)
{
  return {{kWest, -30, 0, 1, 1, west}, {kEast, 30, 0, 1, 1, east}};
}

bool is_near(double got, double wanted, double most)
{
  if (std::fabs(got - wanted) <= most) {
    return true;
  }
  fprintf(stderr, "  got %.9g, wanted %.9g\n", got, wanted);
  return false;
}

/* ---- Lakes with known sizes ---- */

void test_round_lake()
{
  WaterCase c{bowl()};
  c.lakes = {{"pond", 3, -4, 1, 1, 2}};
  c.at = {{"middle", 0, 0}, {"in", 12, 9}, {"near", 0, 21}, {"slant", -24, 32}, {"far", 50, 50}};
  c.farthest = 25;
  WaterBench b(c);
  b.run_ok();
  /* a paraboloid of radius 20 and depth 2 */
  UT_CHECK(is_near(b.areas()[0], 400 * kPi, 0.05));
  UT_CHECK(is_near(b.volumes()[0], 400 * kPi, 0.05));
  UT_CHECK(is_near(b.deepest()[0], 2, 1e-6));
  UT_CHECK(is_near(b.depths()[0], 2, 1e-9) && is_near(b.depths()[1], 2 - 225 / 200.0, 1e-4));
  UT_CHECK(b.distances()[0] == 0 && b.distances()[1] == 0);
  UT_CHECK(is_near(b.distances()[2], 1, 0.002) && is_near(b.distances()[3], 20, 0.002));
  /* what is farther than `farthest` gets the next number */
  UT_CHECK(b.distances()[4] == std::nextafter(25.0, 100.0));
  for (int i = 0; i < 5; i++) {
    UT_CHECK(b.surfaces()[i] == 2);
    UT_CHECK((b.depths()[i] == 0) == (i >= 2));
  }
  /* one level: a level plane, on dry ground too */
  for (const double z : b.water().surface().z) {
    UT_CHECK(z == 2 * terrain::kSteps);
  }
  UT_CHECK(b.water().sources().size() == 1 && b.water().sources()[0].level == 2);
}

void test_island()
{
  WaterCase c{trench()};
  c.lakes = {{"moat", 0, 30, 1, 1, 1}};
  c.at = {{"island", 0, 0}, {"trench", 30, 0}, {"outside", -50, 0}};
  WaterBench b(c);
  b.run_ok();
  /* between the radii whose squares are 600 and 1200 */
  UT_CHECK(is_near(b.areas()[0], 600 * kPi, 6));
  UT_CHECK(is_near(b.volumes()[0], 400 * kPi, 6));
  UT_CHECK(is_near(b.deepest()[0], 1, 0.01));
  UT_CHECK(b.depths()[0] == 0 && is_near(b.depths()[1], 1, 0.01));
  UT_CHECK(is_near(b.distances()[0], std::sqrt(600), 0.02) && b.distances()[1] == 0);
  UT_CHECK(is_near(b.distances()[2], 50 - std::sqrt(1200), 0.02));
  const int middle = (b.water().fine_rows() - 1) / 2;
  UT_CHECK(b.water().node(middle, middle) == 0 && b.water().node(middle, middle + 60) == 1);
  UT_CHECK(b.water().cell(middle, middle) == 0 && b.water().cell(middle, middle + 60) == 1);
}

/* The water doesn't jump over a pass, although the other hollow is as low. */
void test_other_hollow()
{
  WaterCase c{two_hollows()};
  c.lakes = {{kWest, -30, 0, 1, 1, 2}};
  c.at = {{"west", -30, 0}, {"east", 30, 0}};
  WaterBench b(c);
  b.run_ok();
  UT_CHECK(is_near(b.depths()[0], 2, 0.01) && b.depths()[1] == 0);
  UT_CHECK(b.distances()[0] == 0 && b.distances()[1] > 30);
  const Water &water = b.water();
  for (int row = 0; row < water.fine_rows(); row++) {
    for (int column = water.fine_columns() / 2; column < water.fine_columns(); column++) {
      UT_CHECK(water.node(row, column) == 0);
    }
  }
  /* above the pass there is one lake */
  c.lakes[0].height = 9.5;
  WaterBench high(c);
  high.run_ok();
  UT_CHECK(is_near(high.depths()[0], 9.5, 0.01) && is_near(high.depths()[1], 9.5, 0.01));
}

/* ---- Several lakes ---- */

/* Every dry sample has the level of a nearest wet node. */
void check_dry_samples(const Water &water)
{
  for (int row = 0; row < water.rows(); row++) {
    for (int column = 0; column < water.columns(); column++) {
      int64_t least = INT64_MAX;
      std::set<double> levels;
      for (int r = 0; r < water.fine_rows(); r++) {
        for (int c = 0; c < water.fine_columns(); c++) {
          if (const int lake = water.node(r, c)) {
            const int64_t dr = r - row * kFine, dc = c - column * kFine, square = dr * dr + dc * dc;
            if (square < least) {
              least = square;
              levels.clear();
            }
            if (square == least) {
              levels.insert(water.sources()[lake - 1].level * terrain::kSteps);
            }
          }
        }
      }
      UT_CHECK(levels.count(water.surface().at(uint32_t(column), uint32_t(row))) == 1);
    }
  }
}

bool same_water(const WaterBench &a, const WaterBench &b)
{
  const Water &x = a.water(), &y = b.water();
  UT_CHECK(x.marks().size() == y.marks().size());
  for (int i = 0; i < int(x.marks().size()); i++) {
    const int p = x.marks()[i], q = y.marks()[i];
    if ((p == 0) != (q == 0) || (p && view(x.sources()[p - 1].key) != view(y.sources()[q - 1].key))) {
      return false;
    }
  }
  return a.depths() == b.depths() && a.distances() == b.distances() && a.surfaces() == b.surfaces() &&
         !memcmp(x.surface().z.data(), y.surface().z.data(), x.surface().z.size() * sizeof(double));
}

void test_two_lakes()
{
  WaterCase c{two_hollows()};
  c.lakes = hollows(2, 3);
  c.at = {{"west", -30, 5}, {"east", 30, -5}, {"west shore", -50, 0}, {"east shore", 50, 0}};
  WaterBench b(c);
  b.run_ok();
  UT_CHECK(is_near(b.depths()[0], 1.75, 0.01) && is_near(b.depths()[1], 2.75, 0.01));
  UT_CHECK(b.surfaces() == (std::vector<double>{2, 3, 2, 3}));
  UT_CHECK(b.areas()[0] < b.areas()[1] && b.volumes()[0] < b.volumes()[1]);
  check_dry_samples(b.water());

  /* the order of the rows changes nothing in the water, and the sizes go with their rows */
  WaterCase turned = c;
  std::swap(turned.lakes[0], turned.lakes[1]);
  WaterBench t(turned);
  t.run_ok();
  UT_CHECK(same_water(b, t) && t.areas()[0] == b.areas()[1] && t.volumes()[1] == b.volumes()[0]);

  /* one after the other */
  WaterCase later = c;
  later.lakes.resize(1);
  later.more = {c.lakes[1]};
  WaterBench l(later);
  l.run_ok();
  UT_CHECK(same_water(b, l) && l.areas() == std::vector<double>{b.areas()[1]});
  UT_CHECK(l.numbers(8) == std::vector<double>{b.areas()[0]});
  UT_CHECK(l.lake(kWest) == 1 && l.lake(kEast) == 2);

  /* equal levels may have any land between them */
  c.lakes = hollows(8.99, 8.99);
  WaterBench equal(c);
  equal.run_ok();
  UT_CHECK(equal.water().sources().size() == 2);
}

void test_no_lakes()
{
  WaterCase c{bowl()};
  WaterBench b(c);
  b.run_ok();
  UT_CHECK(b.water().sources().size() == 0 && b.areas().empty() && b.depths()[0] == 0 && b.surfaces()[0] == 0);
  UT_CHECK(b.distances()[0] == std::nextafter(50.0, 100.0));
}

/* ---- Errors ---- */

bool refuses(const WaterCase &c, const char *part)
{
  WaterBench b(c);
  return b.fails(ErrorCode::OpFailed, part);
}

void test_refused()
{
  WaterCase c{bowl()};
  c.lakes = {{"pond", 30, 0, 1, 1, 2}};
  UT_CHECK(refuses(c, "water.lake: the lake \"pond\" begins on dry ground: at x 30 m and y 0 m the ground is 4.5 m high, "
                      "and the lake's level is 2 m"));
  c.lakes = {{"pond", 61, 0, 1, 1, 2}};
  UT_CHECK(refuses(c, "water.lake: the lake \"pond\" is at x 61 and y 0 m, outside the samples of the terrain"));
  c.lakes = {{"pond", 0, 0, 1, 1, 8193}};
  UT_CHECK(refuses(c, "has a level of 8193 m, and only -8192 to 8192 m are possible"));
  /* between the nodes of the fine grid, which are 0.5 m apart */
  WaterCase puddle{
      ground_of([](double x, double y) { return ((x - 0.25) * (x - 0.25) + (y - 0.25) * (y - 0.25)) / 200; })};
  puddle.lakes = {{"puddle", 0.25, 0.25, 1, 1, 0.0003}};
  UT_CHECK(refuses(puddle, "the lake \"puddle\" is too small for the samples"));

  WaterCase two{two_hollows()};
  two.lakes = hollows(9.5, 9.5);
  UT_CHECK(refuses(two, "the lakes \"east\" and \"west\" are the same one: both have the level 9.5 m"));
  two.lakes = hollows(9.5, 3);
  UT_CHECK(refuses(two, "the lakes \"east\" (level 3 m) and \"west\" (level 9.5 m) cover the same ground"));
  /* only the nodes in the middle of the pass are dry, and those 0.5 m west and east of it are wet */
  two.lakes = hollows(8.998, 8.999);
  UT_CHECK(refuses(two, "the lakes \"west\" (level 8.998 m) and \"east\" (level 8.999 m) are only about 1 m apart"));
  /* the same with an earlier water */
  two.lakes = {hollows(9.5, 3)[1]};
  two.more = {hollows(9.5, 3)[0]};
  UT_CHECK(refuses(two, "the lakes \"east\" (level 3 m) and \"west\" (level 9.5 m) cover the same ground"));

  WaterCase other{two_hollows()};
  other.lakes = {hollows(2, 2)[0]};
  other.other_ground = true;
  UT_CHECK(refuses(other, "water.at: the water was made for another terrain"));
  other.more = {hollows(2, 2)[1]};
  UT_CHECK(refuses(other, "water.lake: the water was made for another terrain"));

  WaterCase asks{bowl()};
  asks.lakes = {{"pond", 0, 0, 1, 1, 2}};
  asks.at = {{"jetty", 0, -60.5}};
  UT_CHECK(refuses(asks, "water.at: the place \"jetty\" is at x 0 and y -60.5 m, outside the samples of the terrain"));
  asks.at = {{"jetty", 0, 0}};
  asks.farthest = 0;
  UT_CHECK(refuses(asks, "water.at: farthest is 0 m"));
}

/* ---- The edge of the tile ---- */

void test_closed()
{
  /* the lowest places of the rim are in the middle of the sides, at 60^2 / 200 = 18 m */
  WaterCase c{bowl()};
  c.lakes = {{"pond", 0, 0, 1, 1, 20}};
  UT_CHECK(refuses(c, "the lake \"pond\", with a level of 20 m, runs out over the edge of the tile. It stays inside up to a "
                      "level of 18 m"));
  c.lakes[0].height = 18;
  WaterBench full(c);
  full.run_ok();
  UT_CHECK(is_near(full.deepest()[0], 18, 1e-6));
  c.lakes[0].height = 20;
  c.closed = false;
  c.at = {{"side", 60, 0}, {"corner", 60, 60}};
  WaterBench open(c);
  open.run_ok();
  UT_CHECK(is_near(open.depths()[0], 2, 1e-9) && open.depths()[1] == 0);
  UT_CHECK(open.areas()[0] > full.areas()[0] && open.areas()[0] < 120 * 120);

  /* with a margin of 5 samples the tile ends at 50 m: its rim is at 12.5 m, and the sizes end there too */
  c.margin = 5;
  WaterBench margin(c);
  margin.run_ok();
  UT_CHECK(margin.areas()[0] < 100 * 100 + 1e-6 && margin.areas()[0] < open.areas()[0]);
  c.closed = true;
  UT_CHECK(refuses(c, "up to a level of 12.5 m"));

  WaterCase slope{ground_of([](double x, double) { return x / 10; })};
  slope.lakes = {{"pond", 0, 0, 1, 1, 1}};
  UT_CHECK(refuses(slope, "x 0 m and y 0 m isn't in a hollow of the tile"));
  slope.closed = false;
  WaterBench b(slope);
  b.run_ok();
  /* up to x = 10 */
  UT_CHECK(is_near(b.areas()[0], 70 * 120, 0.01) && is_near(b.deepest()[0], 7, 1e-9));
}

/* ---- Against the slow way ---- */

/* Hills with hollows of many sizes. */
Heights random_ground(litestl::test::SplitMix64 &random, int count, double height)
{
  const auto unit = [&] { return double(random.below(1 << 20)) / (1 << 20); };
  double waves[14][4];
  for (auto &w : waves) {
    const double length = 6 + 24 * unit(), turn = 2 * kPi * unit();
    w[0] = height * length / 30;
    w[1] = std::cos(turn) * 2 * kPi / length;
    w[2] = std::sin(turn) * 2 * kPi / length;
    w[3] = 2 * kPi * unit();
  }
  return Heights(count, count + 5, [&](int row, int column) {
    double z = 0;
    for (const auto &w : waves) {
      z += w[0] * std::sin(w[1] * column + w[2] * row + w[3]);
    }
    return z;
  });
}

struct PlanPlace {
  double x = 0, y = 0;
};

void check_against_slow(const WaterCase &c, litestl::test::SplitMix64 &random)
{
  const LevelPlace &place = c.lakes[0];
  const SlowLake slow = slow_lake(c.h, c.spacing, place, true);
  WaterCase asks = c;
  asks.at.clear();
  asks.farthest = 1e6;
  for (int i = 0; i < 60; i++) {
    const double u = double(random.below(10000)) / 10000 - 0.5, v = double(random.below(10000)) / 10000 - 0.5;
    asks.at.push_back({"at " + std::to_string(i), 1.99 * u * -slow.x(0), 1.99 * v * -slow.y(0)});
  }
  WaterBench b(asks);
  b.run_ok();
  const Water &water = b.water();
  UT_CHECK(water.fine_rows() == slow.rows && water.fine_columns() == slow.columns);
  int different = 0;
  for (int i = 0; i < int(slow.wet.size()); i++) {
    different += water.marks()[i] != slow.wet[size_t(i)];
  }
  UT_CHECK(different == 0);
  if (has_rival(slow, place.height)) {
    return;
  }

  const double side = slow.gap / SlowLake::kPoints;
  double area = 0, volume = 0, deepest = 0;
  std::vector<PlanPlace> wet;
  for (int row = 0; row < slow.point_rows(); row++) {
    for (int column = 0; column < slow.point_columns(); column++) {
      if (slow.points[size_t(row) * size_t(slow.point_columns()) + size_t(column)]) {
        const double x = slow.point_x(column), y = slow.point_y(row);
        const double depth = place.height - surface_at(c.h, c.spacing, x, y).height;
        area += side * side;
        volume += side * side * depth;
        deepest = std::max(deepest, depth);
        wet.push_back({x, y});
      }
    }
  }
  UT_CHECK(is_near(b.areas()[0], area, 1.5 * (std::sqrt(area) * side + side * side)));
  UT_CHECK(is_near(b.volumes()[0], volume, 0.05 * volume + 0.01));
  UT_CHECK(b.deepest()[0] > deepest - 0.01 && b.deepest()[0] < deepest + 0.1 * (1 + deepest));
  for (size_t i = 0; i < asks.at.size(); i++) {
    const LevelPlace &p = asks.at[i];
    double least = HUGE_VAL;
    for (const PlanPlace &w : wet) {
      least = std::min(least, std::hypot(w.x - p.x, w.y - p.y));
    }
    const double got = b.distances()[i], depth = place.height - surface_at(c.h, c.spacing, p.x, p.y).height;
    UT_CHECK(b.surfaces()[i] == place.height);
    /* the points are in the water, and one of them is about as near as the shore. A narrow end of the lake can lie
     * between them. */
    UT_CHECK(got <= least + 0.01 * c.spacing && got >= least - 0.25 * c.spacing);
    UT_CHECK(got > 0 ? b.depths()[i] == 0 : is_near(b.depths()[i], std::max(depth, 0.0), 1e-6));
  }
}

void test_random()
{
  litestl::test::SplitMix64 random(20261230);
  for (int number = 0; number < 12; number++) {
    const double spacing = 1 + number % 4 * 1.5;
    WaterCase c{random_ground(random, 18, number % 3 == 0 ? 0.3 : 2)};
    c.spacing = spacing;
    c.closed = false;
    /* the lowest sample that has others on all sides */
    int row = 1, column = 1;
    for (int j = 1; j + 1 < c.h.rows; j++) {
      for (int i = 1; i + 1 < c.h.columns; i++) {
        if (c.h.at(j, i) < c.h.at(row, column)) {
          row = j;
          column = i;
        }
      }
    }
    const double rise = (number % 3 == 0 ? 0.1 : 0.6) * (1 + number % 5);
    c.lakes = {{"lake", (column - (c.h.columns - 1) / 2.0) * spacing, (row - (c.h.rows - 1) / 2.0) * spacing, 1, 1,
                c.h.at(row, column) + rise}};
    check_against_slow(c, random);
  }
}

/* ---- The value ---- */

void test_threads()
{
  WaterCase c{two_hollows()};
  c.lakes = hollows(2, 3);
  const SavedForm form(water::kWaterType, product_table());
  std::string wanted;
  for (const int threads : {1, 2, 7}) {
    const litestl::task::ScopedBandCount bands(threads);
    WaterBench b(c);
    b.run_ok();
    const std::string got = hash_text(form.hash(b.water()));
    wanted = wanted.empty() ? got : wanted;
    UT_CHECK(is_text(got, wanted.c_str()));
  }
}

void test_saved()
{
  /* few samples, as each byte is tried */
  WaterCase c{Heights(9, 13, [](int row, int column) {
    const int east = column - 9, west = column - 3, y = row - 4;
    return std::min(east * east, west * west) + y * y * 0.5;
  })};
  c.lakes = {{"west", -6, 0, 1, 1, 1}, {"east", 6, 0, 1, 1, 1.25}};
  WaterBench b(c);
  b.run_ok();
  const SavedForm form(water::kWaterType, product_table());
  UT_CHECK(form.check(b.water(), 1) > 0);
  form.check_rename(b.water());
  UT_CHECK(listed_ids(form.fns, b.water()).elements.size() == 2);

  const std::string all = form.bytes(b.water());
  const int64_t before = allocated_bytes();
  string why;
  const ObjectPtr again = form.read(all, why);
  UT_CHECK(again);
  if (again) {
    UT_CHECK(good_size("a water", Size{form.fns.bytes(*again), allocated_bytes() - before}));
  }
}

} // namespace

int main()
{
  test_round_lake();
  test_island();
  test_other_hollow();
  test_two_lakes();
  test_no_lakes();
  test_refused();
  test_closed();
  test_random();
  test_threads();
  test_saved();
  return ut_test_end();
}
