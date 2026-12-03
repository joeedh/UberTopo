/* bench_bvh: models and baselines of the face BVH (plan
 * docs/plans/2026-11-24-bvh.md). Reported, not gated. Not in ctest: run by
 * hand. With an argument, only the models whose name starts with it.
 *  - Models: city (1.1 * 10^5 faces), large city (10^6), terrain (projected
 *    quads), hall (a room with 2000 objects).
 *  - Triangles: what a tree would hold, and the time to make them (FaceTess on
 *    every face, one thread).
 *  - Segments from random points to their far points, in +x and +z, by brute
 *    force: the triangle boxes they meet and the triangles they cross. A
 *    traversal can't visit fewer triangles than it crosses.
 *  - FaceBvh (W5): build time at the default band count and at 1 band, size,
 *    and per segment the nodes visited and the blocks in the leaves met.
 *  - locate (W6): time per point on one thread, over 10^4 random points in
 *    the model's box, and how the answers split.
 *  - ordered_hits (W7): time per segment on one thread, between random
 *    points across the model, and a twentieth of that long. */

#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "gen/bench_models.h"
#include "ubertopo/geom/predicates.h"
#include "litestl/util/task.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/query/face_query.h"
#include "ubertopo/topo/face_tess.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bench;

namespace {

using P = geom::Point<double>;

struct Box {
  double lo[3] = {1e300, 1e300, 1e300}, hi[3] = {-1e300, -1e300, -1e300};
  void add(const P &p)
  {
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], p[i]);
      hi[i] = std::max(hi[i], p[i]);
    }
  }
};

struct Tris {
  std::vector<P> pts; /* 3 per triangle */
  std::vector<Box> boxes;
  Box all;
};

bool triangulate(const Complex<double> &k, Tris &out)
{
  Skeleton<double> sk(k);
  FaceTess<double> tess;
  bool ok = true;
  k.faces.for_each_live([&](uint32_t f) {
    ok = tess.build(k, FaceRef(f), sk) == topo::TessStatus::Ok && ok;
    for (const geom::Triangle &x : tess.triangles()) {
      Box b;
      for (int i = 0; i < 3; i++) {
        const P &p = tess.corner(x, i);
        out.pts.push_back(p);
        out.all.add(p);
        b.add(p);
      }
      out.boxes.push_back(b);
    }
  });
  return ok;
}

/* the slab test of segment (p, q), with a little slack at its end */
bool meets(const Box &b, const P &p, const P &q)
{
  double t0 = 0, t1 = 1;
  for (int i = 0; i < 3; i++) {
    const double d = q[i] - p[i];
    double a = (b.lo[i] - p[i]) / d, c = (b.hi[i] - p[i]) / d;
    if (a > c) {
      std::swap(a, c);
    }
    t0 = std::max(t0, a);
    t1 = std::min(t1, c);
  }
  return t0 <= t1 * (1 + 1e-12);
}

void report(const char *name, const Complex<double> &k)
{
  Tris t;
  const auto t0 = Clock::now();
  const bool ok = triangulate(k, t);
  const double ms = ms_since(t0);
  printf("%s: %u faces, %u regions, %zu triangles (FaceTess %.1f ms)%s\n", name, k.faces.live_count(),
         k.regions.live_count(), t.boxes.size(), ms, ok ? "" : ", A FACE FAILED");
  litestl::test::SplitMix64 r(5);
  std::vector<P> pts;
  for (int n = 0; n < 100; n++) {
    P p;
    for (int i = 0; i < 3; i++) {
      p[i] = t.all.lo[i] + (t.all.hi[i] - t.all.lo[i]) * (double(r.below(1 << 20)) + 0.5) / (1 << 20);
    }
    pts.push_back(p);
  }
  /* the tree */
  FaceBvh<double> bvh;
  std::vector<double> tb, tb1;
  for (int i = 0; i < 5; i++) {
    auto t1 = Clock::now();
    bvh.build(k);
    tb.push_back(ms_since(t1));
  }
  for (int i = 0; i < 3; i++) {
    litestl::task::ScopedBandCount one(1);
    FaceBvh<double> b1;
    auto t1 = Clock::now();
    b1.build(k);
    tb1.push_back(ms_since(t1));
  }
  printf("  FaceBvh: %u blocks, %u treelets, %.1f MB: build %.1f ms (1 band %.1f ms)\n", bvh.block_count(),
         bvh.treelets().treelet_count(), double(bvh.bytes()) / (1 << 20), median(tb), median(tb1));
  for (const int d : {0, 3}) { /* kRayDirs: +x and +z */
    uint64_t met = 0, crossed = 0, nodes = 0, blocks = 0;
    int cast = 0;
    for (const P &p : pts) {
      P q;
      const P lo(t.all.lo[0], t.all.lo[1], t.all.lo[2]), hi(t.all.hi[0], t.all.hi[1], t.all.hi[2]);
      if (!geom::detail::far_point<double>(p, lo, hi, geom::detail::kRayDirs[d], q)) {
        continue;
      }
      cast++;
      const double pd[3] = {p[0], p[1], p[2]}, qd[3] = {q[0], q[1], q[2]};
      const spatial::SegmentTest st(pd, qd);
      nodes += bvh.treelets().traverse(
          [&](const spatial::Node &n, int c) {
            const spatial::Box b = n.box(c);
            const float lo[3] = {float(b.lo[0]), float(b.lo[1]), float(b.lo[2])},
                        hi[3] = {float(b.hi[0]), float(b.hi[1]), float(b.hi[2])};
            return st.meets(lo, hi);
          },
          [&](const FaceBvh<double>::Block *, uint32_t count) { blocks += count; });
      for (size_t i = 0; i < t.boxes.size(); i++) {
        if (!meets(t.boxes[i], p, q)) {
          continue;
        }
        met++;
        int w = 0;
        geom::ray_segment_winding<double>(p, q, std::span<const P>(&t.pts[3 * i], 3), w);
        crossed += w != 0;
      }
    }
    printf("  %s: %.1f boxes met, %.1f crossings; tree: %.1f nodes, %.1f blocks (%d segments)\n",
           d == 0 ? "+x" : "+z", double(met) / cast, double(crossed) / cast, double(nodes) / cast,
           double(blocks) / cast, cast);
  }
  /* locate */
  {
    std::vector<P> lp;
    for (int n = 0; n < 10000; n++) {
      P p;
      for (int i = 0; i < 3; i++) {
        p[i] = t.all.lo[i] + (t.all.hi[i] - t.all.lo[i]) * (double(r.below(1 << 20)) + 0.5) / (1 << 20);
      }
      lp.push_back(p);
    }
    const FaceQuery<double> fq(k, bvh);
    int status[8] = {}, bounded = 0;
    std::vector<double> tl;
    for (int rep = 0; rep < 3; rep++) {
      const auto t1 = Clock::now();
      for (const P &p : lp) {
        const Located l = fq.locate(p);
        if (rep == 0) {
          status[int(l.status)]++;
          bounded += l.status == LocateStatus::InRegion && l.region.i != 0;
        }
      }
      tl.push_back(ms_since(t1) * 1000 / double(lp.size()));
    }
    printf("  locate: %.2f us per point; %d in bounded regions, %d in region 0, %d on faces, %d other\n", median(tl),
           bounded, status[int(LocateStatus::InRegion)] - bounded, status[int(LocateStatus::OnBoundary)],
           int(lp.size()) - status[int(LocateStatus::InRegion)] - status[int(LocateStatus::OnBoundary)]);
    /* ordered hits: segments between random points, across the model and a
     * twentieth of it long */
    for (const double frac : {1.0, 0.05}) {
      std::vector<std::pair<P, P>> segs;
      for (size_t i = 0; i + 1 < lp.size(); i += 2) {
        P q;
        for (int j = 0; j < 3; j++) {
          q[j] = lp[i][j] + frac * (lp[i + 1][j] - lp[i][j]);
        }
        segs.emplace_back(lp[i], q);
      }
      litestl::util::Vector<Hit, 16> hs;
      uint64_t hits = 0;
      int ok = 0;
      std::vector<double> th;
      for (int rep = 0; rep < 3; rep++) {
        const auto t1 = Clock::now();
        for (const auto &[a, b] : segs) {
          const SegmentResult sr = fq.ordered_hits(a, b, RegionRef(), hs);
          if (rep == 0) {
            ok += sr.status == SegmentStatus::Ok;
            hits += hs.size();
          }
        }
        th.push_back(ms_since(t1) * 1000 / double(segs.size()));
      }
      printf("  ordered_hits, %s: %.2f us per segment, %.1f hits; %d of %zu Ok\n", frac == 1.0 ? "across" : "1/20",
             median(th), double(hits) / double(segs.size()), ok, segs.size());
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
  run("terrain", [](Complex<double> &k) { return build_terrain(k, 320); });
  run("hall", [](Complex<double> &k) { return build_hall(k, 40); });
  return 0;
}
