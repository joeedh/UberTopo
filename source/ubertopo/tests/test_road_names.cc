/* gen/road: the names of a road's stations after its line has changed (docs/plans/2026-12-25-terrain-and-road/ops.md,
 * "corridor.fit: stations and their names"; claim 18 of the plan). 300 random lines of about 2 km with two bends get
 * each change of the table in ops.md once. A name that appears or disappears gives a face another id.
 *
 *   test_road_names                  the lines on level ground, without a fit; two are compared with corridor.fit
 *   test_road_names --fit FIRST END  prints the table for these lines with corridor.fit, over random hills */

#include "support/random_roads.h"

#include "ubertopo/gen/road/fit/crossings.h"
#include "ubertopo/gen/road/fit/stations.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

constexpr double kHalf = 1000, kSteps = terrain::kSteps;
/* The road goes to 5.5 m on both sides and is 15 cm below the ground there, and the slope is a little wider than its
 * verge. */
const double kFoot = 5.5 + std::sqrt(1 + 0.225 * 0.225);

using Names = std::set<std::string>;

/* The line from the west to the east. False if it can't be made; then the next one can be tried. */
struct Line {
  Turns points;
  double turn = 0;
};
Line random_line_of(litestl::test::SplitMix64 &random)
{
  const auto between = [&](double a, double b) { return a + (b - a) * random.unit(); };
  Line out;
  Turns &p = out.points;
  p = {{"start", -kHalf - 30, 0}, {"b", 0, 0}, {"c", 0, 0}, {"end", kHalf + 30, 0}};
  p[0].y = between(-600, 600);
  p[1].x = between(-600, -150);
  p[1].y = between(-500, 500);
  p[2].x = between(150, 600);
  p[2].y = between(-500, 500);
  p[3].y = between(-600, 600);
  for (int i = 1; i < 3; i++) {
    p[size_t(i)].radius = std::round(between(100, 500));
    p[size_t(i)].transition = std::round(0.2 * p[size_t(i)].radius);
  }
  out.turn = between(0, 2 * kPi);
  return out;
}

/* ---- The changes ---- */

struct Change {
  const char *name;
  void (*change)(Line &);
  /* the share of the lines that may have other names, and how many names at most */
  double share;
  int most;
};
template <int Centimetres> void move_point(Line &line)
{
  line.points[1].x += Centimetres * 0.01 * std::cos(line.turn);
  line.points[1].y += Centimetres * 0.01 * std::sin(line.turn);
}
void shift(Line &line, double x, double y)
{
  for (Turn &p : line.points) {
    p.x += x;
    p.y += y;
  }
}
/* The shares are what was measured, with some room, as the lines come from the sines of libm. */
const Change kChanges[] = {
    {"a point moved 10 cm", move_point<10>, 0.015, 1},
    {"a point moved 1 m", move_point<100>, 0.05, 1},
    {"a point moved 20 m", move_point<2000>, 0.5, 2},
    {"a point moved 20 m to the side", [](Line &l) { l.points[1].y += 20; }, 0.36, 2},
    {"a radius 5% larger", [](Line &l) { l.points[1].radius *= 1.05; }, 0.12, 2},
    {"the first point 1 m further out",
     [](Line &l) {
       const double x = l.points[0].x - l.points[1].x, y = l.points[0].y - l.points[1].y, length = std::hypot(x, y);
       l.points[0].x += x / length;
       l.points[0].y += y / length;
     },
     0, 0},
    {"the road 1 m to the side", [](Line &l) { shift(l, 0, 1); }, 0, 0},
    {"the road 20 m to the side", [](Line &l) { shift(l, 0, 20); }, 0, 0},
    {"the road 37 m along itself", [](Line &l) { shift(l, -29, 0); }, 1, 5},
};
constexpr int kChangeCount = int(sizeof kChanges / sizeof *kChanges);

/* ---- The names ---- */

Names names_of(const Vector<road::Station> &stations)
{
  Names out;
  for (const road::Station &station : stations) {
    out.insert(station_name(station));
  }
  UT_CHECK(out.size() == stations.size());
  return out;
}

/* On level ground the feet are at one offset, so the stations need no fit. The first and the last place are those where
 * the last foot has entered and where the first one leaves. */
struct LevelGround {
  LineBench bench;
  /* where the curve itself begins on the last line */
  double begin = 0;

  bool stations(const Line &line, Vector<road::Station> &out)
  {
    bench.give(line.points);
    if (!bench.attempt()) {
      return false;
    }
    string why;
    shape::RoadLine made;
    UT_CHECK(shape::make_road_line(bench.path(0), 300, kSteps, made, why));
    begin = made.begin;
    const road::RoadFrame frame(made.plan);
    const road::TileEdge tile(kHalf * kSteps, kHalf * kSteps);
    double first = 0, last = made.plan.length();
    for (const double side : {-1.0, 1.0}) {
      const auto place = [&](double s) { return frame.place(s, side * kFoot * kSteps); };
      const int count = int(made.plan.length() / kSteps);
      const road::InTile in = road::places_in_tile(tile, count, [&](int i) { return place(i * kSteps); });
      if (in.first <= 0 || in.last >= count - 1 || in.left_at >= 0) {
        return false;
      }
      first = std::max(first, road::cross_edge(tile, in.first * kSteps, (in.first - 1) * kSteps, place));
      last = std::min(last, road::cross_edge(tile, in.last * kSteps, (in.last + 1) * kSteps, place));
    }
    out = road::make_stations(made.bends, first, last, 50 * kSteps);
    return true;
  }
};

/* With corridor.fit. */
struct Fitted {
  RoadCase road;
  double begin = 0;
  std::string error;

  explicit Fitted(int seed)
  {
    if (seed < 0) {
      road.ground = Heights(11, 11, [](int, int) { return 0.0; });
      road.spacing = 250;
      road.margin = 1;
      return;
    }
    RandomRoads of;
    of.tile = 2 * kHalf;
    litestl::test::SplitMix64 random(uint64_t(seed) * 977 + 5);
    road.ground = random_ground(of, random);
  }
  bool stations(const Line &line, Vector<road::Station> &out)
  {
    road.points = line.points;
    if (road.spacing == 250) {
      const double length = SecondLine(line.points).length;
      road.heights = {{0, 0}, {length, 0}};
    }
    CorridorBench b(road);
    if (!b.attempt()) {
      error = b.r.error.describe().c_str();
      return false;
    }
    out = b.corridor().stations;
    begin = b.corridor().begin;
    return true;
  }
};

/* ---- The table ---- */

struct Counts {
  int lines = 0, changed[kChangeCount] = {}, most[kChangeCount] = {}, tried[kChangeCount] = {};
};

/* Compares the names for each change. Those of the section between the bends stay when the road is moved. */
template <typename Ground> bool compare(Ground &ground, const Line &line, Counts &counts)
{
  Vector<road::Station> before;
  if (!ground.stations(line, before)) {
    return false;
  }
  const Names was = names_of(before);
  counts.lines++;
  for (int i = 0; i < kChangeCount; i++) {
    Line other = line;
    kChanges[i].change(other);
    Vector<road::Station> after;
    if (!ground.stations(other, after)) {
      continue;
    }
    const Names now = names_of(after);
    std::vector<std::string> changed;
    std::set_symmetric_difference(was.begin(), was.end(), now.begin(), now.end(), std::back_inserter(changed));
    counts.tried[i]++;
    counts.changed[i] += !changed.empty();
    counts.most[i] = std::max(counts.most[i], int(changed.size()));
    if (i == kChangeCount - 1) {
      for (const std::string &name : changed) {
        UT_CHECK(name.substr(0, 5) == "start" || name.substr(0, 7) == "after c");
      }
    }
  }
  return true;
}

void print(const Counts &counts)
{
  printf("%d lines\n", counts.lines);
  for (int i = 0; i < kChangeCount; i++) {
    printf("  %-34s %3d of %3d lines (%.1f%%), at most %d names\n", kChanges[i].name, counts.changed[i],
           counts.tried[i], 100.0 * counts.changed[i] / std::max(counts.tried[i], 1), counts.most[i]);
  }
}

Line line_with(int seed)
{
  litestl::test::SplitMix64 random(uint64_t(seed) * 7919 + 1);
  return random_line_of(random);
}

void test_changes()
{
  constexpr int kLines = 300;
  LevelGround level;
  Fitted fitted(-1);
  Counts counts;
  int seed = 0;
  for (; counts.lines < kLines && seed < 4 * kLines; seed++) {
    const Line line = line_with(seed);
    if (!compare(level, line, counts) || counts.lines > 2) {
      continue;
    }
    Vector<road::Station> quick, real;
    UT_CHECK(level.stations(line, quick) && fitted.stations(line, real) && quick.size() == real.size());
    for (int i = 0; i < int(std::min(quick.size(), real.size())); i++) {
      UT_CHECK(station_name(quick[i]) == station_name(real[i]));
      UT_CHECK(std::fabs((quick[i].at - level.begin) - (real[i].at - fitted.begin)) < 0.01 * kSteps);
    }
  }
  print(counts);
  UT_CHECK(counts.lines == kLines);
  for (int i = 0; i < kChangeCount; i++) {
    UT_CHECK(counts.tried[i] > kLines * 9 / 10 && counts.most[i] <= kChanges[i].most);
    UT_CHECK(counts.changed[i] <= kChanges[i].share * counts.tried[i]);
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 4 && !strcmp(argv[1], "--fit")) {
    Counts counts;
    for (int seed = atoi(argv[2]); seed < atoi(argv[3]); seed++) {
      Fitted fitted(seed);
      if (!compare(fitted, line_with(seed), counts)) {
        printf("line %d: %s\n", seed, fitted.error.c_str());
      }
    }
    print(counts);
    return ut_test_end();
  }
  test_changes();
  return ut_test_end();
}
