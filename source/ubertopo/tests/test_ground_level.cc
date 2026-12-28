/* gen/terrain: the op terrain.level (docs/plans/2026-12-28-small-site/ops.md), without coredcc.
 *
 *   test_ground_level           all tests
 *   test_ground_level --hashes  prints what kHashes has to be
 *   test_ground_level --times   how long it takes on a tile of 2 km (not a test) */

#include "support/ground_level.h"
#include "support/splitmix64.h"

#include "ubertopo/gen/terrain/level.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;

namespace {

/* The surface is worked out from equal samples with an error of rounding: metres. */
constexpr double kRounding = 1e-11;

bool same_bits(const Heights &a, const Heights &b)
{
  return a.z.size() == b.z.size() && !memcmp(a.z.data(), b.z.data(), a.z.size() * sizeof(double));
}

/* ---- Level ground under one place ---- */

/* Every angle, spacings of 1, 2 and 5 m, and places from 1 cm to 30 m. */
void test_level()
{
  int case_number = 0;
  for (const double spacing : {1.0, 2.0, 5.0}) {
    for (int turn = 0; turn < 27; turn++, case_number++) {
      const int count = spacing == 5 ? 25 : 41;
      LevelPlace p{"store", 3.7 - turn * 0.31, -2.2 + turn * 0.17, 0, 0, 0, turn * 13.7};
      const double sizes[][2] = {{12, 9}, {0.01, 0.01}, {30, 0.3}, {2, 17}};
      p.width = sizes[turn % 4][0];
      p.depth = sizes[turn % 4][1];
      p.height = 1.3 + 0.37 * (turn % 5);
      const LevelCase c{hills(count, count + 3, 6, 11), spacing, 1, {p}, 0.6};
      LevelBench b(c);
      b.run_ok();
      const Heights got = b.heights();
      const FixedHeights fixed = level_samples(c);
      for (const auto &[sample, height] : fixed) {
        UT_CHECK(got.z[sample] == height);
      }
      UT_CHECK(unevenness(b.terrain(), p, 200) < kRounding);
      /* everything else too, to the last bit */
      UT_CHECK(same_bits(got, second_ground(c.h, spacing, fixed, c.slope)));
    }
  }
}

/* A sample that only touches the place from outside has no weight there, and stays. */
void test_only_what_is_needed()
{
  /* the walls are on samples */
  const LevelCase c{Heights(15, 15, [](int row, int column) { return 3.0 * ((row + column) % 2); }),
                    2,
                    0,
                    {{"a", 0, 0, 4, 8, 1}},
                    1000};
  LevelBench b(c);
  b.run_ok();
  Heights was = c.h, got = b.heights();
  for (int row = 0; row < 15; row++) {
    for (int column = 0; column < 15; column++) {
      const bool inside = std::abs(column - 7) <= 2 && std::abs(row - 7) <= 3;
      UT_CHECK(got.at(row, column) == (inside ? 1 : was.at(row, column)));
    }
  }
  UT_CHECK(b.cut() == 2 && b.fill() == 1);
}

/* ---- The ground around ---- */

struct Random {
  litestl::test::SplitMix64 bits;
  double from(double least, double most)
  {
    return least + (most - least) * bits.unit();
  }
};

LevelPlaces random_places(Random &random, int count, double half, double heights)
{
  LevelPlaces out;
  for (int i = 0; i < count; i++) {
    out.push_back({"p" + std::to_string(i), random.from(-half, half), random.from(-half, half), random.from(1, 14),
                   random.from(1, 14), random.from(0, heights), random.from(0, 360)});
  }
  return out;
}

/* Several places on hills of 5 and 40 m with slopes from 0.05 to 2: the ground of the second way or an error, and the
 * same with the rows in another order. The slope of the error is enough, and a smaller one isn't. */
void test_random()
{
  Random random{litestl::test::SplitMix64(90)};
  int good = 0, steep = 0, shared = 0;
  LevelBench b;
  for (int i = 0; i < 160; i++) {
    const double height = i % 2 ? 40 : 5, slope = std::array{0.05, 0.2, 0.5, 1.0, 2.0}[i % 5];
    LevelCase c{hills(44 + i % 7, 40, height, 19), i % 3 ? 2.0 : 5.0, i % 4, {}, slope};
    c.places = random_places(random, 1 + i % 4, i % 3 ? 38 : 95, height * (i % 7 == 0 ? 0 : 0.5));
    b.use_case(c);
    const bool runs = b.attempt();
    LevelCase other = c;
    std::reverse(other.places.begin(), other.places.end());
    std::rotate(other.places.begin(), other.places.begin() + other.places.size() / 2, other.places.end());
    LevelBench turned(other);
    UT_CHECK(turned.attempt() == runs);
    if (runs) {
      good++;
      const Heights got = b.heights();
      UT_CHECK(same_bits(got, second_ground(c.h, c.spacing, level_samples(c), slope)));
      UT_CHECK(keeps_slope(c.h, got, c.spacing, slope));
      UT_CHECK(b.r.outputs[0].content_hash() == turned.r.outputs[0].content_hash());
      UT_CHECK(b.cut() == turned.cut() && b.fill() == turned.fill());
      double cut = 0, fill = 0;
      for (size_t k = 0; k < got.z.size(); k++) {
        cut = std::max(cut, c.h.z[k] - got.z[k]);
        fill = std::max(fill, got.z[k] - c.h.z[k]);
      }
      UT_CHECK(b.cut() == cut && b.fill() == fill);
      for (const LevelPlace &p : c.places) {
        UT_CHECK(unevenness(b.terrain(), p, 21) < kRounding);
      }
      continue;
    }
    const std::string error = b.error();
    UT_CHECK(is_text(turned.error(), error.c_str()));
    const size_t at = error.find("A slope of ");
    if (at == std::string::npos) {
      shared++;
      UT_CHECK(error.find("need the same ground, but at different heights") != std::string::npos);
      continue;
    }
    steep++;
    const double enough = atof(error.c_str() + at + 11);
    UT_CHECK(enough > slope);
    c.slope = enough;
    b.use_case(c);
    UT_CHECK(b.attempt());
    c.slope = enough - 0.011;
    if (c.slope > slope) {
      b.use_case(c);
      UT_CHECK(!b.attempt());
    }
  }
  printf("random places: %d fit, %d are too close for the slope, %d share samples\n", good, steep, shared);
  UT_CHECK(good > 80 && steep > 20 && shared > 15);
}

/* A gentle slope on a high hill goes on for hundreds of metres. The prototype stopped after 60 m, with a cliff. */
void test_far_slopes()
{
  /* 600 m across, with a side of 1 in 5 */
  const Heights hill(61, 61, [](int row, int) { return 2.0 * row; });
  const LevelCase c{hill, 10, 0, {{"low", 0, -240, 20, 20, 0}}, 0.1};
  LevelBench b(c);
  b.run_ok();
  const Heights got = b.heights();
  UT_CHECK(same_bits(got, second_ground(hill, 10, level_samples(c), 0.1)));
  /* The last row was at 120 m. It is 52 rows from the nearest fixed sample, so now it is at 52 m. */
  UT_CHECK(std::fabs(got.z[60 * 61 + 30] - 52) < 1e-9 && std::fabs(b.cut() - 68) < 1 && b.fill() == 0);
}

/* ---- Places that don't fit together ---- */

void test_too_close()
{
  const Heights flat(31, 31, [](int, int) { return 0; });
  LevelCase c{flat, 2, 0, {{"store", -8, 0, 10, 8, 0}, {"pump", 12, 0, 6, 6, 5}}, 0.5};
  LevelBench b(c);
  UT_CHECK(
      b.fails(ErrorCode::OpFailed,
              "terrain.level: the places \"store\" and \"pump\" are too close together for a slope of 0.5: there are "
              "5 m of height to climb within 6 m. A slope of 0.84 would do"));
  /* a slope that just fits isn't refused for its rounding */
  c.slope = 5.0 / 6;
  UT_CHECK(LevelBench(c).attempt());
  c.slope = 0.5;
  c.places[1].x = 4;
  UT_CHECK(LevelBench(c).fails(
      ErrorCode::OpFailed, "terrain.level: the places \"store\" and \"pump\" need the same ground, but at different "
                           "heights: 0 m and 5 m. No slope would do. With a sample every 2 m, the samples up to 4 m "
                           "beside a place have its height"));
  /* at one height they may overlap */
  c.places[0].height = 5;
  UT_CHECK(LevelBench(c).attempt());
  c.places[1].x = -6;
  b.use_case(c);
  b.run_ok();
  UT_CHECK(unevenness(b.terrain(), c.places[0], 50) < kRounding &&
           unevenness(b.terrain(), c.places[1], 50) < kRounding);
  /* of three places, the two that need the largest slope */
  c.places = {{"a", -20, 0, 4, 4, 0}, {"b", 0, 0, 4, 4, 9}, {"c", 20, 0, 4, 4, 1}};
  c.slope = 0.3;
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed, "the places \"a\" and \"b\" are too close"));
  c.places[2].height = -1;
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed, "the places \"c\" and \"b\" are too close"));
  /* of two equal places, the message doesn't name the one that comes first in the table */
  c.places = {{"a", 0, 0, 4, 4, 0}, {"b", 1, 0, 4, 4, 0}, {"c", 2, 0, 4, 4, 9}};
  b.use_case(c);
  UT_CHECK(!b.attempt());
  const std::string error = b.error();
  std::swap(c.places[0], c.places[1]);
  b.use_case(c);
  UT_CHECK(!b.attempt() && b.error() == error);
}

/* One fixed sample is higher than all others around it. They fit only if the slope allows that too. */
void test_uneven_block()
{
  const terrain::SampleGrid grid{9, 9, 1};
  litestl::util::Vector<terrain::FixedSample> fixed;
  for (int i = 0; i < grid.size(); i++) {
    const int row = i / 9, column = i % 9;
    if (row >= 2 && row <= 6 && column >= 2 && column <= 6) {
      fixed.append({i, i == 40 ? 1.0 : 0.0});
    }
  }
  litestl::util::Vector<double> heights;
  heights.resize(grid.size());
  std::fill(heights.begin(), heights.end(), 0.0);
  terrain::SteepPair steep;
  UT_CHECK(!terrain::lead_to_fixed(grid, fixed, 0.6, heights, steep) && steep.high == 40 && steep.slope == 1);
  UT_CHECK(terrain::lead_to_fixed(grid, fixed, 1, heights, steep) && heights[40] == 1);
}

/* ---- The edge, and nothing to do ---- */

void test_edges()
{
  /* the samples go to 30 m on both sides, the tile to 26 m */
  const Heights h = hills(31, 31, 5, 9);
  LevelCase c{h, 2, 2, {}, 0.5};
  LevelBench b(c);
  b.run_ok();
  UT_CHECK(b.cut() == 0 && b.fill() == 0);
  LevelBench plain(LevelCase{h, 2, 2, {}, 0.5, {}, true, false});
  plain.run_ok();
  UT_CHECK(b.r.outputs[0].content_hash() == plain.r.outputs[0].content_hash());
  /* across a side and across a corner, in the margin, and larger than the tile */
  for (const LevelPlace &p : LevelPlaces{{"side", 29, 3, 12, 6, 2, 20},
                                         {"corner", -30, 30, 9, 9, 3, 45},
                                         {"margin", 0, 29.5, 3, 0.5, 1, 0},
                                         {"all", 5, -5, 300, 200, 2, 10},
                                         {"corner itself", 33, 33, 6.001, 6.001, 2, 0}})
  {
    c.places = {p};
    b.use_case(c);
    b.run_ok();
    UT_CHECK(unevenness(b.terrain(), p, 200) < kRounding);
    UT_CHECK(same_bits(b.heights(), second_ground(h, 2, level_samples(c), c.slope)));
  }
  c.places = {{"in", 0, 0}, {"far", 40, 0, 10, 10}};
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed, "terrain.level: the place \"far\" is outside the samples of the "
                                                    "terrain, which go to 30 and 30 m on both sides of the middle"));
  c.places[1].x = 1e300;
  UT_CHECK(LevelBench(c).fails(ErrorCode::OpFailed, "the place \"far\" is outside"));
  c.places[1] = {"huge", 0, 0, 1e300, 1e300, 0};
  UT_CHECK(LevelBench(c).attempt());
}

void test_refused()
{
  LevelCase c{hills(21, 21, 5, 9), 2, 0, {{"a", 0, 0}, {"store", 9, 9}}, 0.5};
  const auto refuses = [&](const char *part) { return LevelBench(c).fails(ErrorCode::OpFailed, part); };
  c.slope = 0;
  UT_CHECK(refuses("terrain.level: the slope is 0, but has to be more than 0"));
  c.slope = -1;
  UT_CHECK(refuses("terrain.level: the slope is -1"));
  c.slope = 0.5;
  c.places[1].width = 0;
  UT_CHECK(refuses("terrain.level: the place \"store\" has the width 0, but it has to be more than 0"));
  c.places[1].width = 3;
  c.places[1].depth = -2;
  UT_CHECK(refuses("terrain.level: the place \"store\" has the depth -2, but it has to be more than 0"));
  c.places[1].depth = 3;

  /* frames that lean, rows without keys, and columns that don't fit */
  const auto run = [&](const std::function<PlaceNodes(DefMaker &, PlaceNodes)> &change, const char *part) {
    LevelBench b;
    DefMaker d(*b.table, "d1");
    const std::string ground = add_terrain(d, c.h, {2, 0});
    d.out("terrain", add_level(d, ground, change(d, add_places(d, c.places)), 0.5));
    use_defs(b, {&d});
    return part ? b.fails(ErrorCode::OpFailed, part) : b.attempt();
  };
  const auto turned = [](double x, double y, double z) {
    return [=](DefMaker &d, PlaceNodes p) {
      const std::string frame = d.add("frame.make", {{"z", vector_value(x, y, z)}, {"x", vector_value(0, 0.6, 0.8)}});
      p.places = d.add("place.turn", {{"items", p.places}, {"by", frame}});
      return p;
    };
  };
  UT_CHECK(run(turned(0.01, 0, 1), "terrain.level: the place \"a\" isn't level: its frame leans"));
  UT_CHECK(run(turned(0, 0, -1), "terrain.level: the place \"a\" isn't level: its frame leans"));
  UT_CHECK(run(turned(0, 0, 1), nullptr));
  const auto without_keys = [](DefMaker &d, PlaceNodes p) {
    const TypeId type = product_table().find_type("column_name");
    ListBuilder b(product_table().type(type)->list);
    const Value v[1] = {text_value("key")};
    b.append(v);
    p.places = d.add("attr.remove", {{"items", p.places}, {"names", list_value(type, b.finish())}});
    return p;
  };
  c.places[1].width = 0;
  UT_CHECK(run(without_keys, "terrain.level: the place row 1 (id "));
}

/* ---- Every compiler ---- */

const char *const kHashes[] = {
    "82b74188bae8b4713abb5eaefff56daa",
};
std::vector<std::string> all_hashes()
{
  Hasher128 h(ident::tag::TestOnly);
  for (const double slope : {0.3, 0.71}) {
    LevelBench b(LevelCase{hills(61, 71, 9, 23),
                           2,
                           5,
                           {{"store", -31, 12, 22, 13, 4, 31},
                            {"hut", 40, -20, 5, 4, 1.1, 90},
                            {"pump", 12, 33, 9, 3, 6.7, 217.3},
                            {"side", 60, 40, 18, 11, 3, 3}},
                           slope});
    b.run_ok();
    h.h128(b.r.outputs[0].content_hash()).f64_bits(b.cut()).f64_bits(b.fill());
  }
  return {hash_text(h.finish())};
}

/* ---- Measurements ---- */

void print_times()
{
  const Heights h(401, 401, wide_hills);
  for (const double slope : {0.5, 0.1, 0.01}) {
    for (const int count : {1, 12, 100}) {
      Vector<terrain::FixedSample> fixed;
      const terrain::SampleGrid grid{401, 401, 5};
      std::map<int, double> heights;
      const int across = int(std::ceil(std::sqrt(double(count))));
      for (int i = 0; i < count; i++) {
        /* as high as the ground, so that they fit together, and 2 m off */
        const int row = 401 * (2 * (i / across) + 1) / (2 * across),
                  column = 401 * (2 * (i % across) + 1) / (2 * across);
        const terrain::Rectangle r{grid.x(column), grid.y(row), 0.8, 0.6, 15, 10};
        const double height = slope < 0.3 ? 200 + 2 * (i % 2) : wide_hills(row, column) + 2 * (i % 3 - 1);
        const terrain::SampleRange near = terrain::samples_near(grid, r);
        for (int y = near.row0; y <= near.row1; y++) {
          for (int x = near.column0; x <= near.column1; x++) {
            if (terrain::sample_touches(grid, r, y, x)) {
              heights[y * 401 + x] = height;
            }
          }
        }
      }
      for (const auto &[sample, height] : heights) {
        fixed.append({sample, height});
      }
      double best = HUGE_VAL;
      bool fits = false;
      int moved = 0;
      for (int k = 0; k < 5; k++) {
        Vector<double> z;
        for (const double v : h.z) {
          z.append(v);
        }
        terrain::SteepPair steep;
        const auto start = std::chrono::steady_clock::now();
        fits = terrain::lead_to_fixed(grid, fixed, slope, z, steep);
        best =
            std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        moved = 0;
        for (size_t i = 0; i < h.z.size(); i++) {
          moved += z[i] != h.z[i];
        }
      }
      printf("slope %.2f, %3d places, %4d fixed samples, %6d moved: %7.2f ms%s\n", slope, count, int(fixed.size()),
             moved, best, fits ? "" : " (an error)");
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
  test_level();
  test_only_what_is_needed();
  test_random();
  test_far_slopes();
  test_too_close();
  test_uneven_block();
  test_edges();
  test_refused();
  UT_CHECK(is_text(got[0], kHashes[0]));
  return ut_test_end();
}
