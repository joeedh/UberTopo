#pragma once

/* The closest point of a surface set to a point (plan 2026-12-22-clearance-
 * overlap-thickness, stage 0): with its face side and triangle, and an
 * interval that holds the distance from the point to the set's T(f).
 *
 *  - best_first(src, lower, cutoff, leaf) visits the leaves of one node
 *    source (spatial/near_pairs.h: a BoxTree or a FaceBvh's treelets) in the
 *    order of lower(box), a lower bound of whatever the caller measures (the
 *    distance from a point: point_box_below), ties in the order they were
 *    found. A leaf whose bound is above cutoff() is skipped; cutoff() is
 *    read at every step, so leaf() may lower it. The least bound of the
 *    leaves it didn't visit is reported. Box distances are rounded down.
 *  - nearest_in(side, x, max_distance, keep) is the nearest triangle of a
 *    side (topo/query/sides.h) that keep(tri) accepts. Its interval:
 *    - high is the least high of the triangles measured
 *      (geom/tri_distance.h), plus the side's place_eps;
 *    - low is the least low of every triangle measured and every leaf
 *      skipped, less place_eps. So the distance to every accepted
 *      triangle within max_distance is at least low.
 *  - nearest(set, bvh, x) works in the complex's own frame (tile-local
 *    metres), over its face BVH filtered to the set; nearest(set, placed, x)
 *    in the frame of a PlacedTree.
 *
 * The interval is on T(f): surface gaps (the plan's "Accuracy") aren't in it;
 * the set's gap of the face found is SurfaceSet::gap. */

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/tri_distance.h"
#include "ubertopo/spatial/near_pairs.h"
#include "ubertopo/topo/query/sides.h"

namespace ubertopo::topo {

/** What best_first did. */
struct BestFirst {
  /** The least lower bound of the leaves not visited (skipped, or left when
   * leaf() stopped); infinite if there were none. */
  double unvisited = INFINITY;
  bool stopped = false;
  uint32_t leaves = 0;
};

namespace nearest_detail {

using litestl::math::double3;

/** A lower bound of the distance from @p x to closed box @p b. */
inline double point_box_below(const double3 &x, const spatial::Box &b)
{
  double s = 0;
  for (int i = 0; i < 3; i++) {
    const double g = std::max({0.0, b.lo[i] - x[i], x[i] - b.hi[i]});
    s += g * g;
  }
  return std::sqrt(s) * (1 - 0x1p-49);
}

} // namespace nearest_detail

/** Leaves of @p src by @p lower (const spatial::Box &) -> double, least
 * first (see the header comment): leaf(const NearItem &, double lower)
 * returns false to stop. */
template <spatial::NodeSource S, typename Lower, typename Cutoff, typename Leaf>
BestFirst best_first(const S &src, Lower &&lower_of, Cutoff &&cutoff, Leaf &&leaf)
{
  struct Item {
    double lower;
    uint32_t seq;
    spatial::NearItem it;
  };
  BestFirst out;
  spatial::NearItem root;
  if (!src.root(root)) {
    return out;
  }
  litestl::util::Vector<Item, 64> heap;
  uint32_t seq = 0;
  const auto later = [](const Item &p, const Item &q) {
    return p.lower > q.lower || (p.lower == q.lower && p.seq > q.seq);
  };
  const auto push = [&](const spatial::NearItem &it) {
    const double lower = lower_of(it.box);
    if (!(lower <= cutoff())) {
      out.unvisited = std::min(out.unvisited, lower);
      return;
    }
    heap.append({lower, seq++, it});
    std::push_heap(heap.begin(), heap.end(), later);
  };
  push(root);
  while (!heap.isEmpty()) {
    std::pop_heap(heap.begin(), heap.end(), later);
    const Item top = heap.pop_back();
    if (!(top.lower <= cutoff())) {
      out.unvisited = std::min(out.unvisited, top.lower);
      break;
    }
    if (top.it.leaf()) {
      out.leaves++;
      if (!leaf(top.it, top.lower)) {
        out.stopped = true;
        if (!heap.isEmpty()) {
          out.unvisited = std::min(out.unvisited, heap[0].lower);
        }
        break;
      }
      continue;
    }
    src.expand(top.it, push);
  }
  return out;
}

/** The nearest point found, in the side's work frame. */
struct NearestPoint {
  bool found = false;
  litestl::math::double3 point;
  uint32_t side = 0; /* 2 f + s */
  uint32_t tri = 0;  /* in T(f) */
  /** |x - point| as computed, and the interval of the distance to T(f). */
  double distance = INFINITY;
  double low = 0, high = INFINITY;
  uint32_t triangles = 0; /* measured */

  FaceRef face() const
  {
    return FaceRef(side / 2);
  }
};

/** The nearest triangle of @p side to @p x that @p keep (const sides::Tri &)
 * accepts, within @p max_distance (see the header comment). */
template <typename Side, typename Keep>
NearestPoint nearest_in(const Side &side, const litestl::math::double3 &x, double max_distance, Keep &&keep)
{
  constexpr double u = 0x1p-53;
  NearestPoint out;
  double skipped = INFINITY;
  const double eps = side.eps;
  /* a leaf further than this can't hold a point nearer than the best high */
  const auto cutoff = [&]() { return std::min(max_distance, out.high + eps) * (1 + 4 * u); };
  const auto lower = [&](const spatial::Box &b) { return nearest_detail::point_box_below(x, b); };
  const BestFirst bf = best_first(side.src, lower, cutoff, [&](const spatial::NearItem &leaf, double) {
    side.tris(leaf, [&](const sides::Tri &t) {
      if (!keep(t)) {
        return;
      }
      const geom::ClosestPair cp = geom::point_triangle(x, t.p[0], t.p[1], t.p[2]);
      out.triangles++;
      skipped = std::min(skipped, cp.lo);
      if (cp.hi < out.high && cp.lo - eps <= max_distance) {
        out.found = true;
        out.high = cp.hi;
        out.distance = cp.d;
        out.point = cp.q;
        out.side = t.side;
        out.tri = t.tri;
      }
    });
    return true;
  });
  skipped = std::min(skipped, bf.unvisited);
  if (!out.found) {
    out.high = INFINITY;
    out.low = std::max(0.0, (skipped - eps) * (1 - 2 * u));
    return out;
  }
  out.high = (out.high + eps) * (1 + 2 * u);
  out.low = std::max(0.0, (skipped - eps) * (1 - 2 * u));
  return out;
}

/** The nearest point of @p set to @p x (tile-local metres of its complex),
 * through @p bvh, a face BVH of the set's complex, current for it. */
template <geom::CoordType C>
NearestPoint nearest(const SurfaceSet<C> &set, const FaceBvh<C> &bvh, const litestl::math::double3 &x,
                     double max_distance = INFINITY)
{
  const sides::BvhSide<C> s(set, bvh);
  return nearest_in(s, x, max_distance, [](const sides::Tri &) { return true; });
}

/** The nearest point of @p set, placed as @p placed (placed_triangles), to
 * @p x in the placed frame. */
template <geom::CoordType C>
NearestPoint nearest(const SurfaceSet<C> &set, const PlacedTree &placed, const litestl::math::double3 &x,
                     double max_distance = INFINITY)
{
  const sides::PlacedSide<C> s(set, placed);
  return nearest_in(s, x, max_distance, [](const sides::Tri &) { return true; });
}

} // namespace ubertopo::topo
