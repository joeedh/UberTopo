#pragma once

/* The normals of a curved face's corners, from its surface, so that no line shows where two faces of one smooth surface
 * meet (docs/plans/2026-12-25-terrain-and-road.md, stages 2 and 6).
 *
 * - On ground (a heightfield) x and y are the surface's own coordinates.
 * - On a road or a slope they are the station s and the distance t from the line. A coedge's pcurve gives those of the
 *   first corner, and each further corner's are found from the ones before it. */

#include "ubertopo/curves/surface.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/topo/tess_cache.h"

#include <span>

namespace ubertopo::shape {

/** The surfaces of a body, each prepared once, as preparing one reads all that it is made of. They point into the body.
 * Any number of threads can read them. */
class PreparedSurfaces {
public:
  /** Prepares the surfaces @p refs side by side. Each is there once, and none is the null ref. Called once. */
  void prepare(const Body &body, std::span<const litestl::attr::PoolRef> refs);
  /** The normals of the corners of @p face, each of length 1. @p f is that face of @p body, and @p normal the normal of
   * the whole. If the surface can't tell, they are the means of the triangles' normals around each corner. */
  void normals(const Body &body, topo::FaceRef f, const topo::TessFace<geom::Lattice> &face,
               const litestl::math::double3 &normal, Vector<litestl::math::double3> &out) const;

private:
  struct Prepared {
    litestl::attr::PoolRef ref;
    const curves::SurfaceKindOps *kind = nullptr;
    litestl::util::UniquePtr<curves::SurfaceEval> surface;
  };
  Vector<Prepared, 1> surfaces_;
};

} // namespace ubertopo::shape
