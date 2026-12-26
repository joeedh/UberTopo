/* bench_terrain_tile (plan 2026-12-25-terrain-and-road, stage 1): reported,
 * not gated. Not in ctest: run by hand.
 *
 *   bench_terrain_tile [blocks] [runs] [bands]
 *
 * Builds a tile of ground with a road and slopes (gen/terrain_tile.h)
 * directly: 40 blocks of 50 m on each side unless changed, which is 2 km with
 * 401 x 401 samples. Prints, as the median of 5 runs unless changed:
 *  - the build: the bulk Builder, the surfaces, curves and tolerances, the
 *    spaces (build_regions) and freeze, and their sum. The plan's goal for
 *    the sum is 1 s;
 *  - the triangles of every face (TessCache::build).
 * The plan of the tile (the fit of the slopes) is timed once and isn't part
 * of the build. Bands limits the threads. The two digests, of the saved
 * complex and of the triangles, are for comparing two builds of the code. */

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

#include "gen/terrain_tile.h"
#include "litestl/util/task.h"
#include "support/tess_cache_check.h"
#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/tess_cache.h"

using namespace ubertopo;
using namespace ubertopo::topo;
namespace tile = ubertopo::test::gen::tile;

namespace {

using Clock = std::chrono::steady_clock;

double lap(Clock::time_point &t0)
{
  const auto t = Clock::now();
  const double ms = std::chrono::duration<double, std::milli>(t - t0).count();
  t0 = t;
  return ms;
}

double median(std::vector<double> t)
{
  std::sort(t.begin(), t.end());
  return t[t.size() / 2];
}

} // namespace

int main(int argc, char **argv)
{
  register_column_types();
  tile::TileOptions opt;
  opt.blocks = argc > 1 ? atoi(argv[1]) : 40;
  const int runs = std::max(1, argc > 2 ? atoi(argv[2]) : 5);
  std::optional<litestl::task::ScopedBandCount> bands;
  if (argc > 3) {
    bands.emplace(atoi(argv[3]));
  }
  auto t0 = Clock::now();
  tile::TilePlan plan;
  if (const char *e = tile::plan_tile(opt, plan)) {
    printf("the tile can't be planned: %s\n", e);
    return 1;
  }
  printf("%g km tile: %zu faces, %zu edges, %d stations; planned in %.0f ms\n", opt.blocks * tile::kBlock / 1000,
         plan.faces.size(), plan.edges.size(), plan.stations, lap(t0));
  std::vector<double> t[5];
  size_t tris = 0;
  uint64_t saved = 1469598103934665603ull, drawn = 0; /* FNV-1a */
  for (int r = 0; r < runs; r++) {
    Complex<tile::L> k;
    RegionReport rep;
    t0 = Clock::now();
    if (const char *e = tile::build_tile(plan, k)) {
      printf("the tile can't be built: %s\n", e);
      return 1;
    }
    const double build = lap(t0);
    if (!build_regions(k, rep)) {
      printf("the spaces can't be found\n");
      return 1;
    }
    const double regions = lap(t0);
    if (freeze(k) != FreezeResult::Ok) {
      printf("the tile can't be frozen\n");
      return 1;
    }
    const double frozen = lap(t0);
    TessCache<tile::L> tc;
    tc.build(k);
    const double all[5] = {build, regions, frozen, build + regions + frozen, lap(t0)};
    for (int i = 0; i < 5; i++) {
      t[i].push_back(all[i]);
    }
    if (r == 0) {
      litestl::io::ByteWriter w;
      write(k, w);
      for (size_t i = 0; i < size_t(w.size()); i++) {
        saved = (saved ^ uint8_t(w.data()[i])) * 1099511628211ull;
      }
      drawn = test::cache_digest(tc);
    }
    tris = 0;
    k.faces.for_each_live([&](uint32_t f) { tris += tc.triangles(f).size(); });
  }
  printf("median of %d: build %.0f ms (complex %.0f, spaces %.0f, freeze %.0f); %zu triangles in %.0f ms\n", runs,
         median(t[3]), median(t[0]), median(t[1]), median(t[2]), tris, median(t[4]));
  printf("digests: saved %016llx, triangles %016llx\n", (unsigned long long)saved, (unsigned long long)drawn);
  return 0;
}
