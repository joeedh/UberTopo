#pragma once

/* Do two solids run into each other? (Plan 2026-12-24-overlap.)
 *
 *  - They overlap if a ball of diameter over the tolerance fits inside both. Solids that only touch don't.
 *  - Overlapping is certified by such a ball: its centre is inside both by exact windings, and no triangle of either
 *    is nearer than its radius. The ball is the largest found, not the largest there is.
 *  - NotFound isn't certified: no such ball was found. Undecided: the search was given up (max_grown, max_work), or
 *    a ball looked wide enough and rounding kept it from being certified.
 *  - The solids are what their triangles say, so a round part is its facets.
 *  - Surfaces inside a solid (faces that coincide or cross without being joined) limit the ball.
 *
 * A PlacedSolid is a solid's boundary in the world: place once, compare many times, also from several threads. */

#include <cstdint>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/spatial/tree.h"
#include "ubertopo/topo/query/placed.h"
#include "ubertopo/topo/query/shape.h"

namespace ubertopo::topo {

struct PlacedSolid {
  struct Tri {
    litestl::math::double3 p[3]; /* faces out of the solid */
    uint32_t corner[3] = {};     /* equal for corners at one point */
    uint32_t patch = 0;          /* triangles joined by corners */

    spatial::Box box() const
    {
      spatial::Box b;
      for (int i = 0; i < 3; i++) {
        const double x[3] = {p[i][0], p[i][1], p[i][2]};
        b.add(x);
      }
      return b;
    }
  };
  litestl::util::Vector<Tri> tris;
  spatial::BoxTree tree; /* over tris */
  spatial::Box bounds;
  /** A bound on the rounding of every corner. */
  double eps = 0;
  uint32_t corners = 0, patches = 0;

  /** How many times the solid holds @p p: 0 outside it. Exact. A point on a triangle gives 0 and sets
   * @p boundary. */
  int winding(const litestl::math::double3 &p, bool *boundary = nullptr) const;
  /** Fills in corners and patches, from tris. */
  void join();
};

/** Places the boundary of a solid (surface_of_solid; must be Ok) by @p p. */
template <geom::CoordType C> void place_solid(const SurfaceSet<C> &set, const Placement &p, PlacedSolid &out)
{
  PlacedTree pt;
  placed_triangles<C>(set, PlaceMap::common(p), pt);
  out.tris.clear();
  out.tris.reserve_exact(pt.tris.size());
  for (const PlacedTri &t : pt.tris) {
    /* wound as the face's front, which looks into the solid if that is on side 0 */
    const bool out_already = (t.side & 1u) != 0;
    PlacedSolid::Tri x;
    x.p[0] = t.p[0];
    x.p[1] = out_already ? t.p[1] : t.p[2];
    x.p[2] = out_already ? t.p[2] : t.p[1];
    out.tris.append(x);
  }
  out.tree = pt.tree;
  out.bounds = pt.bounds;
  out.eps = pt.eps;
  out.join();
}

enum class OverlapStatus : uint8_t { NotFound, Overlapping, Undecided };

struct OverlapOptions {
  double tolerance = 1e-6;
  /** Balls grown before a pair without an answer is given up. */
  uint32_t max_grown = 32768;
  /** Balls grown after the answer is known, to find a thicker place. 0: the diameter is only over the tolerance. */
  uint32_t measure = 96;
  /** The same two limits in work, about 0.2 us a unit: a triangle measured, or a part of a search or of a section.
   * The sections that give the balls' starts, and the balls, may each use max_work. */
  uint64_t max_work = 10000000, measure_work = 200000;
};

struct Overlap {
  OverlapStatus status = OverlapStatus::NotFound;
  /** The largest ball found inside both; also if it is within the tolerance. 0: none. */
  double diameter = 0;
  litestl::math::double3 centre;
  double tolerance = 0; /* the one used */
  uint32_t candidates = 0, grown = 0;
  uint64_t work = 0; /* see OverlapOptions::max_work */
};

/** The least tolerance that the rounding of @p a and @p b allows. */
double overlap_slack(const PlacedSolid &a, const PlacedSolid &b);

/** Compares two placed solids (see the header comment). A tolerance under overlap_slack is raised to it. */
Overlap overlap(const PlacedSolid &a, const PlacedSolid &b, const OverlapOptions &opt = {});

} // namespace ubertopo::topo
