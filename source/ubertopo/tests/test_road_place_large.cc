/* A road on a tile of 2 km, with 421 x 421 samples and blocks of 50 m (docs/plans/2026-12-25-terrain-and-road/proof.md,
 * P1 and P3).
 *
 *   test_road_place_large              the full check, one solid space, saved, loaded, and with other ids and back
 *   test_road_place_large --times      prints how long each step takes, on smooth hills and on bumpy ground
 *   test_road_place_large --bumpy      the test on bumpy ground */

#include "support/placed_ids.h"
#include "support/random_roads.h"

#include "ubertopo/shape/draw/placed_mesh.h"

#include <chrono>
#include <cstring>

using namespace ubertopo;
using namespace ubertopo::proc;
using namespace ubertopo::test;
using Clock = std::chrono::steady_clock;

namespace {

double ms_since(Clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

/* Four bends, 2.2 km long. hill() has bumps of up to 0.6 m between neighbours. */
PlaceCase large_road(bool bumpy)
{
  PlaceCase c;
  c.road.ground = Heights(421, 421, bumpy ? hill : wide_hills);
  c.road.points = {{"a", -1060, -300},      {"b", -600, -250, 250, 60}, {"c", -150, 200, 200, 60},
                   {"d", 350, 50, 220, 60}, {"e", 650, 420, 180, 50},   {"f", 1060, 460}};
  c.block = 10;
  c.depth = bumpy ? 40 : 100;
  return c;
}

void test_large(bool bumpy)
{
  PlacedBench b(large_road(bumpy));
  b.run_ok();
  PlacedFacts facts;
  UT_CHECK(is_text(check_placed(b.body(2), b.corridor(), b.body(), facts), ""));
  const auto start = Clock::now();
  UT_CHECK(passes_body_check(b.body()));
  printf("%d pieces of road, %d blocks stay, %d are gone; the full check took %.0f s\n", facts.pieces, facts.blocks,
         facts.removed, ms_since(start) / 1000);
  const SavedForm form(shape::kBodyType, line_table());
  string why;
  const std::string saved = form.bytes(b.body());
  const ObjectPtr again = form.read(saved, why);
  UT_CHECK(again && form.hash(*again) == form.hash(b.body()) && form.bytes(*again) == saved);
  form.check_rename(b.body());
}

/* ---- Times ---- */

/* The steps of the graph, each run with everything before it in the cache. */
void print_times(const char *name, bool bumpy)
{
  constexpr int kRounds = 5;
  const char *const kNames[] = {"terrain.grid", "terrain.body",   "the curve and lanes",
                                "corridor.fit", "corridor.place", "triangles, normals",
                                "saving",       "loading",        "the hash"};
  constexpr int kCount = int(sizeof kNames / sizeof *kNames);
  std::vector<double> times[kCount];
  const PlaceCase c = large_road(bumpy);
  double bytes = 0, triangles = 0, vertices = 0, memory = 0;
  int faces = 0;
  for (int round = 0; round < kRounds; round++) {
    RoadBench b;
    for (int step = 0; step < 5; step++) {
      DefMaker d(*b.table, "d1");
      const RoadNodes road = add_road(d, c.road);
      const std::string ground = add_ground_for(d, road.terrain, c);
      const std::string placed = add_place(d, ground, road.corridor);
      d.out("terrain", road.terrain);
      if (step >= 1) {
        d.out("body", ground);
      }
      if (step >= 2) {
        d.out("curve", road.curve);
        d.out("lanes", road.lanes);
      }
      if (step >= 3) {
        d.out("corridor", road.corridor);
      }
      if (step >= 4) {
        d.out("body", placed);
      }
      use_defs(b, {&d});
      const auto start = Clock::now();
      b.run_ok();
      times[step].push_back(ms_since(start));
      UT_CHECK(step == 2 || b.r.stats.op_runs == 1);
    }
    const ObjectPtr body = b.r.outputs[5].shared_object();
    shape::PlacedBody one;
    one.body = body;
    shape::PlacedMesh mesh;
    string why;
    auto start = Clock::now();
    UT_CHECK(shape::build_placed_mesh(std::span(&one, 1), {}, mesh, why));
    times[5].push_back(ms_since(start));
    triangles = double(mesh.indices.size()) / 3;
    vertices = double(mesh.vertex_count());
    memory = double(mesh.bytes() - shape::body_fns().bytes(*body));
    faces = static_cast<const Body &>(*body).k.faces.live_count();
    const SavedForm form(shape::kBodyType, line_table());
    start = Clock::now();
    const std::string saved = form.bytes(*body);
    times[6].push_back(ms_since(start));
    bytes = double(saved.size());
    start = Clock::now();
    UT_CHECK(form.read(saved, why));
    times[7].push_back(ms_since(start));
    start = Clock::now();
    form.hash(*body);
    times[8].push_back(ms_since(start));
  }
  printf("%s, medians of %d rounds\n", name, kRounds);
  double sum = 0;
  for (int i = 0; i < kCount; i++) {
    std::sort(times[i].begin(), times[i].end());
    const double median = times[i][kRounds / 2];
    sum += i < 6 ? median : 0;
    printf("  %-20s %7.0f ms, %7.0f to %.0f\n", kNames[i], median, times[i].front(), times[i].back());
  }
  printf("  the first six        %7.0f ms\n  %d faces, %.2f MB saved; %.0f triangles, %.0f vertices, %.1f MB\n", sum,
         faces, bytes * 1e-6, triangles, vertices, memory * 1e-6);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 2 && !strcmp(argv[1], "--times")) {
    print_times("smooth hills", false);
    print_times("bumps of up to 0.6 m between neighbours", true);
    return ut_test_end();
  }
  test_large(argc == 2 && !strcmp(argv[1], "--bumpy"));
  return ut_test_end();
}
