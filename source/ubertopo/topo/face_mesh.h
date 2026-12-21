#pragma once

/* FaceMesh: how the drawn faces of a TessCache lie in one vertex and one index
 * array (plan 2026-12-20-b3-render-geometry), for a renderer.
 *
 *  - A face is drawn if it has triangles and a finite normal that isn't zero.
 *    The others are skipped, and counted.
 *  - Faces come in row order. Each has its own vertices: every corner of its
 *    entry, in the entry's order. No two faces share one.
 *  - TessCache::numbering isn't this: it also counts the corners of faces
 *    without triangles, and in 32 bits. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/tess_cache.h"

namespace ubertopo::topo {

/** @p v at length 1. False, with @p out unset, if it is zero or not finite. */
inline bool unit_normal(const litestl::math::double3 &v, litestl::math::double3 &out)
{
  /* scaled first: the squares of a tiny face's normal can underflow */
  const double m = std::max({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])});
  if (!(m > 0.0) || !std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
    return false;
  }
  const double x = v[0] / m, y = v[1] / m, z = v[2] / m;
  const double len = std::sqrt(x * x + y * y + z * z);
  out = litestl::math::double3(x / len, y / len, z / len);
  return true;
}

/** One drawn face's place. */
struct FaceMeshPart {
  uint32_t face = NONE;
  /** Meaningful only while the totals fit in 32 bits (FaceMesh). */
  uint32_t first_vertex = 0, first_index = 0;
  /** The entry's normal, at length 1. */
  litestl::math::double3 normal{0, 0, 0};
};

struct FaceMesh {
  litestl::util::Vector<FaceMeshPart> parts;
  /** The arrays' sizes; three indices per triangle. */
  uint64_t vertices = 0, indices = 0;
  /** Live faces that aren't drawn. */
  uint32_t skipped = 0;
  /** Drawn faces that T(f) only stands in for: Curved (any curved edge, also
   * of a flat face) and Surfaced. */
  uint32_t approximated = 0;
};

template <geom::CoordType C> void face_mesh(const TessCache<C> &cache, FaceMesh &out)
{
  out = FaceMesh();
  for (uint32_t f = 0; f < cache.rows(); f++) {
    const TessFace<C> e = cache.face(f);
    if (e.status == TessFaceStatus::Unbuilt) {
      continue;
    }
    FaceMeshPart p;
    if (e.tris.empty() || !unit_normal(e.normal, p.normal)) {
      out.skipped++;
      continue;
    }
    p.face = f;
    p.first_vertex = uint32_t(out.vertices);
    p.first_index = uint32_t(out.indices);
    out.vertices += e.pts.size();
    out.indices += uint64_t(3) * e.tris.size();
    out.approximated += e.status != TessFaceStatus::Ok ? 1 : 0;
    out.parts.append(p);
  }
}

/** A normal of length 1 for each corner of @p e: the sum over its triangles,
 * weighted by area, from the points' doubles. A corner whose sum is zero gets
 * @p face_normal. For faces with a surface, which bend inside. */
template <geom::CoordType C>
void corner_normals(const TessFace<C> &e,
                    const litestl::math::double3 &face_normal,
                    litestl::util::Vector<litestl::math::double3> &out)
{
  using litestl::math::double3;
  out.clear();
  for (size_t i = 0; i < e.pts.size(); i++) {
    out.append(double3(0, 0, 0));
  }
  for (const geom::Triangle &t : e.tris) {
    const double3 a = geom::to_double3<C>(e.pts[t[0]]);
    const double3 b = geom::to_double3<C>(e.pts[t[1]]);
    const double3 c = geom::to_double3<C>(e.pts[t[2]]);
    const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    for (int i = 0; i < 3; i++) {
      double3 &s = out[t[i]];
      for (int j = 0; j < 3; j++) {
        s[j] += n[j];
      }
    }
  }
  for (double3 &n : out) {
    double3 unit;
    n = unit_normal(n, unit) ? unit : face_normal;
  }
}

} // namespace ubertopo::topo
