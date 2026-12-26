/* gen/terrain: where a curve crosses the tile, and the op ground.follow (docs/plans/2026-12-25-terrain-and-road/ops.md),
 * without coredcc.
 *
 *   test_terrain_follow           all tests
 *   test_terrain_follow --hashes  prints what kHashes has to be */

#include "support/shape_lines.h"
#include "support/terrain_ground.h"

#include "ubertopo/gen/terrain/follow.h"

#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

using shape::HeightRow;

/* 41 x 45 samples, 5 m apart. The tile goes to 90 m on both sides along x and to 100 m along y, the samples 10 m more. */
constexpr double kSpacing = 5, kHalfX = 100, kHalfY = 90;
constexpr int64_t kMargin = 2;
Heights ground()
{
  return Heights(41, 45, hill);
}
/* Low hills of 40 m across: a road can follow them. */
Heights gentle()
{
  return Heights(41, 45, [](int row, int column) {
    const auto wave = [](double t) { return 16 * t * t * (1 - t) * (1 - t); };
    return 100 + 3 * wave(double((column + 3) % 16) / 16) + 2 * wave(double((row + 9) % 20) / 20);
  });
}

/* ---- Where a curve crosses the tile ---- */

/* The two places, or the reason. */
std::string crossing_of(const PathPoints &points, bool closed = false)
{
  static const ObjectPtr tile = terrain_of(ground(), kSpacing, kMargin);
  Vector<shape::Waypoint> list;
  for (const PathPoint &p : points) {
    list.append({p.key.c_str(), ident::derive(ident::tag::TestOnly, "point", int(list.size())), p.x, p.y, 0});
  }
  string why, out;
  const ObjectPtr path = shape::make_path(std::move(list), closed, why);
  UT_CHECK(path);
  terrain::Crossing at;
  const Measured along(static_cast<const Path &>(*path));
  if (!terrain::find_crossing(static_cast<const Terrain &>(*tile), along, at, why)) {
    return why.c_str();
  }
  for (const double v : {at.enter, at.leave}) {
    append(out, out.size() > 0 ? " " : "");
    append_float(out, std::floor(v * 1000 + 0.5) / 1000);
  }
  return out.c_str();
}

void test_crossing()
{
  const terrain::HalfTile half =
      terrain::half_tile(static_cast<const Terrain &>(*terrain_of(ground(), kSpacing, kMargin)));
  UT_CHECK(half.x == kHalfX && half.y == kHalfY);
  UT_CHECK(is_text(crossing_of({{"a", -150, 20}, {"b", 130, 20}}), "50 250"));
  UT_CHECK(is_text(crossing_of({{"a", 20, 90.5}, {"b", 20, -400}}), "0.5 180.5"));
  /* from one side to the next, with a corner inside */
  UT_CHECK(is_text(crossing_of({{"a", -150, 0}, {"b", 0, 0}, {"c", 0, 100}}), "50 240"));
  /* it begins and ends on the edge */
  UT_CHECK(is_text(crossing_of({{"a", -100, 20}, {"b", 100, -20}}), "0 203.961"));
  UT_CHECK(is_text(crossing_of({{"a", -100, 90}, {"b", 100, -90}}), "0 269.072"));
  /* through two corners of the tile */
  UT_CHECK(is_text(crossing_of({{"a", -200, -180}, {"b", 200, 180}}), "134.536 403.609"));
  /* a short piece of a corner, and one that is far too small to matter */
  UT_CHECK(is_text(crossing_of({{"a", 80, 109.5}, {"b", 120.5, 69}}), "27.577 28.284"));
  UT_CHECK(is_text(crossing_of({{"a", 80, 110.001}, {"b", 120, 70.001}}), "the curve never enters the tile"));
  /* it comes back to the edge from inside, without leaving */
  UT_CHECK(is_text(crossing_of({{"a", -110, 0}, {"b", 0, 90}, {"c", 110, 0}}), "12.921 271.333"));

  UT_CHECK(is_text(crossing_of({{"a", -99, 0}, {"b", 150, 0}}),
                   "the curve begins inside the tile, 1 m from its edge, but has to do that on the edge or beyond it"));
  UT_CHECK(is_text(crossing_of({{"a", -150, 0}, {"b", 20, 60}}),
                   "the curve ends inside the tile, 30 m from its edge, but has to do that on the edge or beyond it"));
  UT_CHECK(is_text(crossing_of({{"a", -150, 95}, {"b", 150, 91}}), "the curve never enters the tile"));
  /* along the edge, and touching it from outside at one point */
  UT_CHECK(is_text(crossing_of({{"a", -150, 90}, {"b", 150, 90}}), "the curve never enters the tile"));
  UT_CHECK(is_text(crossing_of({{"a", -90, 180}, {"b", 0, 90}, {"c", 90, 180}}), "the curve never enters the tile"));
  UT_CHECK(
      is_text(crossing_of({{"a", -150, 90}, {"b", 20, 90}, {"c", 60, -120}}),
              "the curve runs along the edge of the tile from the distance 50 m to 170.02 m, but has to cross it"));
  UT_CHECK(is_text(crossing_of({{"a", -90, 0}, {"b", 0, 0}}).substr(0, 27), "the curve begins inside the"));
  /* twice */
  UT_CHECK(is_text(crossing_of({{"a", -120, 0}, {"b", 0, 0}, {"c", 0, 110}, {"d", 50, 110}, {"e", 50, -110}}),
                   "the curve enters the tile more than once, at the distances 20 m and 300 m"));
  UT_CHECK(is_text(crossing_of({{"a", 200, 0}, {"b", 200, 200}, {"c", -200, 0}}, true),
                   "the curve is closed, but has to begin and to end outside the tile"));
}

/* 500 straight lines in all directions, against the exact cut with a rectangle. */
void test_random_crossings()
{
  litestl::test::SplitMix64 random(44);
  int crossed = 0, refused = 0;
  for (int i = 0; i < 500; i++) {
    double at[4];
    for (double &v : at) {
      v = (random.unit() - 0.5) * 700;
    }
    const double x = at[2] - at[0], y = at[3] - at[1], length = std::hypot(x, y);
    double from = 0, to = 1;
    const double halves[2] = {kHalfX, kHalfY}, step[2] = {x, y};
    for (int c = 0; c < 2; c++) {
      const double a = (-halves[c] - at[c]) / step[c], b = (halves[c] - at[c]) / step[c];
      from = std::max(from, std::min(a, b));
      to = std::min(to, std::max(a, b));
    }
    const std::string got = crossing_of({{"a", at[0], at[1]}, {"b", at[2], at[3]}});
    if (to <= from || from == 0 || to == 1) {
      refused++;
      UT_CHECK(is_text(got.substr(0, 16), to <= from ? "the curve never " :
                                          from == 0  ? "the curve begins" :
                                                       "the curve ends i"));
      continue;
    }
    crossed++;
    double enter = 0, leave = 0;
    UT_CHECK(sscanf(got.c_str(), "%lf %lf", &enter, &leave) == 2);
    UT_CHECK(std::fabs(enter - from * length) < 0.002 && std::fabs(leave - to * length) < 0.002);
  }
  UT_CHECK(crossed > 80 && refused > 200);
}

/* ---- ground.follow ---- */

/** The curve on the ground (the output 0), and its stations (1). */
struct FollowBench : RoadBench {
  FollowBench(const Heights &h, const Turns &points, double spacing, double above)
  {
    DefMaker d(*table, "d1");
    GroundOptions o;
    o.spacing = kSpacing;
    o.margin = kMargin;
    const std::string terrain =
        d.add("terrain.grid",
              {{"heights", heights_value(h, *table)}, {"spacing", number(kSpacing)}, {"margin", whole(kMargin)}});
    const std::string curve = d.add(
        "ground.follow",
        {{"terrain", terrain}, {"curve", add_line(d, points)}, {"spacing", number(spacing)}, {"above", number(above)}});
    d.out("curve", curve);
    d.out("coll", add_line_stations(d, curve, 6.5));
    use_defs(*this, {&d});
  }
};
const Turns kRoad = {{"a", -160, -40}, {"b", -30, -30, 70, 20}, {"c", 50, 60, 60, 0}, {"d", 190, 50}};

void test_follow()
{
  const Heights h = gentle();
  constexpr double kWanted = 40, kAbove = 0.4;
  FollowBench b(h, kRoad, kWanted, kAbove);
  b.run_ok();
  const Path &path = b.path(0);
  const SecondLine second(kRoad);
  const Measured along(path);
  UT_CHECK(is_text(keys_text(path), "a b/in b/out c/in c/out d"));
  const auto inside = [&](double s) {
    const Spot at = second.at(s);
    return std::fabs(at.x) < kHalfX && std::fabs(at.y) < kHalfY;
  };
  const auto height = [&](double s) {
    const Spot at = second.at(s);
    return surface_at(h, kSpacing, at.x, at.y).height;
  };
  const shape::HeightLine &line = path.heights();
  const int last = line.size() - 1;
  const double enter = line.row(1).distance, leave = line.row(last - 1).distance;
  UT_CHECK(inside(enter + 1e-6) && !inside(enter - 1e-6) && inside(leave - 1e-6) && !inside(leave + 1e-6));
  /* equal gaps of at most what was asked for */
  const int gaps = last - 2;
  const double gap = (leave - enter) / gaps;
  UT_CHECK(gaps == int(std::ceil((leave - enter) / kWanted)) && gaps > 4);
  for (int i = 0; i <= gaps; i++) {
    const HeightRow row = line.row(i + 1);
    UT_CHECK(std::fabs(row.distance - enter - gap * i) < 1e-9);
    UT_CHECK(std::fabs(row.height - height(row.distance) - kAbove) < 1e-6);
    const double from = std::max(row.distance - gap / 2, enter), to = std::min(row.distance + gap / 2, leave);
    UT_CHECK(std::fabs(row.grade - (height(to) - height(from)) / (to - from)) < 1e-7);
  }
  /* beyond the tile one grade */
  UT_CHECK(line.row(0).grade == line.row(1).grade && line.row(last).grade == line.row(last - 1).grade);
  UT_CHECK(std::fabs(line.at(enter / 2) - line.row(1).height + line.row(1).grade * enter / 2) < 1e-10);
  UT_CHECK(line.row(0).distance == 0 && line.row(last).distance == along.length());
  /* the stations are on it, and not far from the ground */
  const Collection &stations = b.coll(1);
  double furthest = 0;
  for (int row = 0; row < stations.size(); row++) {
    const double s = stations.find("distance")->number(row), z = station_frame(stations, row).at[2];
    UT_CHECK(std::fabs(z - line.at(s)) < 1e-9);
    furthest = s > enter && s < leave ? std::max(furthest, std::fabs(z - kAbove - height(s))) : furthest;
  }
  UT_CHECK(furthest > 0.05 && furthest < 4);

  /* one gap that is longer than the tile, and a line that begins and ends on the edge */
  FollowBench one(h, {{"a", -kHalfX, 10}, {"b", kHalfX, 10}}, 1000, 0);
  one.run_ok();
  UT_CHECK(one.path(0).heights().size() == 2);
  UT_CHECK(std::fabs(one.path(0).z(0) - surface_at(h, kSpacing, -kHalfX, 10).height) < 1e-11);
  UT_CHECK(std::fabs(one.path(0).z(1) - surface_at(h, kSpacing, kHalfX, 10).height) < 1e-11);
}

void test_refused()
{
  const Turns straight = {{"a", -150, 0}, {"b", 150, 0}};
  const auto refuses = [&](const Heights &h, const Turns &points, double spacing, const char *part) {
    return FollowBench(h, points, spacing, 0.3).fails(ErrorCode::OpFailed, part);
  };
  UT_CHECK(refuses(gentle(), straight, 0.5, "ground.follow: the spacing is 0.5 m, but has to be at least 1 m"));
  UT_CHECK(
      refuses(gentle(), {{"a", 0, 0}, {"b", 150, 0}}, 50, "ground.follow: the curve begins inside the tile, 90 m"));
  UT_CHECK(refuses(gentle(), {{"a", -150, 95}, {"b", 150, 95}}, 50, "ground.follow: the curve never enters the tile"));
  UT_CHECK(refuses(gentle(), {{"a", 80, 109.5}, {"b", 120.5, 69}}, 50,
                   "ground.follow: the curve is in the tile for only 0.71 m"));
  /* steps of 20 m */
  const Heights steps(41, 45, [](int, int column) { return column < 20 ? 100 : 120; });
  UT_CHECK(refuses(steps, straight, 50, "ground.follow: the ground is too steep to follow: the grade is "));
  UT_CHECK(refuses(steps, straight, 50, "% at the distance 1"));
  FollowBench many(gentle(), straight, 1, 0.3);
  many.options.limits.max_ids = 100;
  UT_CHECK(!many.attempt());
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "d04472cca5ca7efe28600dfa03e9b288",
};
std::vector<std::string> all_hashes()
{
  FollowBench b(gentle(), kRoad, 30, 0.3);
  b.run_ok();
  Hasher128 h(ident::tag::TestOnly);
  h.str(SavedForm(shape::kCurveType, line_table()).bytes(b.path(0))).h128(b.r.outputs[1].content_hash());
  return {hash_text(h.finish())};
}

} // namespace

int main(int argc, char **argv)
{
  const std::vector<std::string> got = all_hashes();
  if (argc == 2 && !strcmp(argv[1], "--hashes")) {
    printf("    \"%s\",\n", got[0].c_str());
    return 0;
  }
  test_crossing();
  test_random_crossings();
  test_follow();
  test_refused();
  UT_CHECK(is_text(got[0], kHashes[0]));
  return ut_test_end();
}
