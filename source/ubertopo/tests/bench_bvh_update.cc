/* bench_bvh_update: what an update of the face BVH costs (plan
 * 2026-11-26-bvh-stage-b W11a). Reported, not gated; run by hand, with an
 * optional model-name prefix. `double`.
 *
 * Per model and treelet size (32, 96, 224 blocks):
 *  - a full build from a built TessCache (W1c), for comparison (the fastest
 *    of 3), and the cache's own build;
 *  - Treelets::update of n faces' blocks, each moved by a quarter unit in x,
 *    for n from 1 to 10^4, the faces clustered (a run in Morton order of
 *    their first block's centre) or scattered (random). The fastest and the
 *    median of several runs, each on a fresh copy of the tree and map (the
 *    copies aren't timed), and what the last one did;
 *  - FaceBvh::update of n faces that didn't change: their blocks from the
 *    cache, and the comparison that drops them;
 *  - drift: 2000 updates of 10 clustered faces each, moved by up to 1 % of
 *    the model's size, one after another on one tree: time per update,
 *    quality against the build's, buffers and compactions. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "gen/bench_models.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bench;
using litestl::test::SplitMix64;
using spatial::OwnerMap;

namespace {

using Bvh = FaceBvh<double>;
using Blk = Bvh::Block;
using Layout = Bvh::Layout;

struct FaceKey {
  uint64_t key;
  uint32_t face;
};

uint64_t spread3(uint64_t v)
{
  v &= 0x1fffff;
  v = (v | v << 32) & 0x1f00000000ffffull;
  v = (v | v << 16) & 0x1f0000ff0000ffull;
  v = (v | v << 8) & 0x100f00f00f00f00full;
  v = (v | v << 4) & 0x10c30c30c30c30c3ull;
  v = (v | v << 2) & 0x1249249249249249ull;
  return v;
}

/* live faces in Morton order of their first block's centre */
std::vector<uint32_t> morton_faces(const Bvh &b)
{
  const spatial::Box all = b.treelets().bounds();
  std::vector<FaceKey> keys;
  std::vector<uint8_t> seen;
  b.for_each_block([&](const Blk &x) {
    if (x.face >= seen.size()) {
      seen.resize(x.face + 1, 0);
    }
    if (seen[x.face]) {
      return;
    }
    seen[x.face] = 1;
    const spatial::Box bx = x.box();
    uint64_t k = 0;
    for (int i = 0; i < 3; i++) {
      const double c = 0.5 * (bx.lo[i] + bx.hi[i]), ext = all.hi[i] - all.lo[i];
      const uint64_t q = ext > 0 ? uint64_t(std::min(2097151.0, (c - all.lo[i]) / ext * 2097151.0)) : 0;
      k |= spread3(q) << i;
    }
    keys.push_back({k, x.face});
  });
  std::sort(keys.begin(), keys.end(), [](const FaceKey &a, const FaceKey &b) {
    return a.key != b.key ? a.key < b.key : a.face < b.face;
  });
  std::vector<uint32_t> out;
  for (const FaceKey &k : keys) {
    out.push_back(k.face);
  }
  return out;
}

/* the faces' blocks moved by (dx, dy, dz) */
struct Moved {
  std::vector<std::vector<Blk>> blocks;
  std::vector<Layout::Change> changes;
};
Moved move_faces(const Bvh &b, const OwnerMap &m, const std::vector<uint32_t> &faces, double dx, double dy, double dz)
{
  Moved out;
  out.blocks.resize(faces.size());
  for (size_t i = 0; i < faces.size(); i++) {
    litestl::util::Vector<Blk> v;
    b.treelets().owner_blocks(faces[i], m, v);
    for (Blk x : v) {
      const int n = x.count == 0 ? 2 : x.count + 2;
      for (int j = 0; j < n; j++) {
        x.x[j] += dx;
        x.y[j] += dy;
        x.z[j] += dz;
      }
      out.blocks[i].push_back(x);
    }
  }
  for (size_t i = 0; i < faces.size(); i++) {
    out.changes.push_back({faces[i], std::span<const Blk>(out.blocks[i].data(), out.blocks[i].size())});
  }
  return out;
}

std::vector<uint32_t> pick(const std::vector<uint32_t> &order, SplitMix64 &r, size_t n, bool clustered)
{
  std::vector<uint32_t> f;
  if (clustered) {
    const size_t at = size_t(r.below(order.size() - std::min(n, order.size()) + 1));
    for (size_t i = 0; i < n && at + i < order.size(); i++) {
      f.push_back(order[at + i]);
    }
  }
  else {
    for (size_t i = 0; i < n; i++) {
      f.push_back(order[size_t(r.below(order.size()))]);
    }
    std::sort(f.begin(), f.end());
    f.erase(std::unique(f.begin(), f.end()), f.end());
  }
  return f;
}

void report(const char *name, const Complex<double> &k)
{
  TessCache<double> tc;
  double cache = INFINITY;
  for (int rep = 0; rep < 3; rep++) {
    const auto t0 = Clock::now();
    tc.build(k);
    cache = std::min(cache, ms_since(t0));
  }
  printf("%s: %u faces; TessCache build %.0f ms\n", name, k.faces.live_count(), cache);
  for (const uint32_t size : {32u, 96u, 224u}) {
    Bvh bvh;
    OwnerMap map;
    double build = INFINITY;
    for (int rep = 0; rep < 3; rep++) {
      const auto t0 = Clock::now();
      bvh.build(k, tc, size, map);
      build = std::min(build, ms_since(t0));
    }
    printf("  %u blocks: %u treelets, full build %.0f ms\n", size, bvh.treelets().treelet_count(), build);
    const std::vector<uint32_t> order = morton_faces(bvh);
    SplitMix64 r(size);
    for (const size_t n : {size_t(1), size_t(10), size_t(100), size_t(1000), size_t(10000)}) {
      for (const bool clustered : {true, false}) {
        const int reps = n <= 100 ? 21 : 5;
        std::vector<double> t;
        spatial::TreeletUpdate last;
        for (int rep = 0; rep < reps; rep++) {
          const std::vector<uint32_t> f = pick(order, r, n, clustered);
          const Moved mv = move_faces(bvh, map, f, 0.25, 0, 0);
          Layout tl = bvh.treelets();
          OwnerMap m = map;
          const auto t0 = Clock::now();
          last = tl.update(std::span<const Layout::Change>(mv.changes.data(), mv.changes.size()), m, size);
          t.push_back(ms_since(t0));
        }
        std::sort(t.begin(), t.end());
        printf("    %5zu faces %-9s %8.3f ms (median %8.3f): %u rebuilt, %u splits, %u merges, %s\n", n,
               clustered ? "clustered" : "scattered", t[0], t[t.size() / 2], last.rebuilt, last.splits, last.merges,
               last.refit ? "refit" : "top rebuilt");
      }
    }
    /* unchanged faces through FaceBvh::update: T(f) and the comparison */
    for (const size_t n : {size_t(10), size_t(1000)}) {
      double best = INFINITY;
      for (int rep = 0; rep < 5; rep++) {
        const std::vector<uint32_t> f = pick(order, r, n, false);
        Bvh b = bvh;
        OwnerMap m = map;
        BvhUpdateOptions opt;
        opt.full_above = 2.0;
        const auto t0 = Clock::now();
        b.update(k, tc, std::span<const uint32_t>(f.data(), f.size()), m, opt);
        best = std::min(best, ms_since(t0));
      }
      printf("    %5zu unchanged faces through FaceBvh::update: %.3f ms\n", n, best);
    }
    /* drift */
    {
      Layout tl = bvh.treelets();
      OwnerMap m = map;
      const spatial::Box all = tl.bounds();
      double ext = 0;
      for (int i = 0; i < 3; i++) {
        ext = std::max(ext, all.hi[i] - all.lo[i]);
      }
      uint32_t compactions = 0;
      double moved_ms = 0;
      for (int s = 0; s < 2000; s++) {
        const std::vector<uint32_t> f = pick(order, r, 10, true);
        /* the faces' blocks as tl holds them now */
        Moved mv;
        mv.blocks.resize(f.size());
        const double dx = (double(r.below(2001)) / 1000 - 1) * 0.01 * ext, dy = (double(r.below(2001)) / 1000 - 1) * 0.01 * ext;
        for (size_t i = 0; i < f.size(); i++) {
          litestl::util::Vector<Blk> v;
          tl.owner_blocks(f[i], m, v);
          for (Blk x : v) {
            const int np = x.count == 0 ? 2 : x.count + 2;
            for (int j = 0; j < np; j++) {
              x.x[j] += dx;
              x.y[j] += dy;
            }
            mv.blocks[i].push_back(x);
          }
          mv.changes.push_back({f[i], std::span<const Blk>(mv.blocks[i].data(), mv.blocks[i].size())});
        }
        const auto t1 = Clock::now();
        compactions += tl.update(std::span<const Layout::Change>(mv.changes.data(), mv.changes.size()), m, size).compacted;
        moved_ms += ms_since(t1);
      }
      printf("    drift, 2000 updates of 10 clustered faces: %.3f ms each; quality %.3f of the build's (degraded %d); "
             "%u treelets, %u buffers, %u compactions, %.1f MB\n",
             moved_ms / 2000, tl.quality() / tl.quality_at_build(), int(tl.degraded()), tl.treelet_count(),
             tl.buffer_count(), compactions, double(tl.bytes()) / (1 << 20));
    }
  }
  fflush(stdout);
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  const char *only = argc > 1 ? argv[1] : "";
  const auto run = [&](const char *name, auto &&build) {
    if (strncmp(name, only, strlen(only)) != 0) {
      return;
    }
    Complex<double> k;
    if (!build(k)) {
      printf("%s: build failed\n", name);
      return;
    }
    report(name, k);
  };
  run("city", [](Complex<double> &k) { return build_city(k, 126); });
  run("large city", [](Complex<double> &k) { return build_city(k, 378); });
  return 0;
}
