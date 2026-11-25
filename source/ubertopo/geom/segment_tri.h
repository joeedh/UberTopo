#pragma once

/* Exact crossings of a segment with triangles, without degenerate cases (plan
 * 2026-11-24-bvh W2, §4.1).
 *
 * The segment (p, q) is perturbed symbolically: q stands for
 * q + (e, e^2, e^3) with e > 0 infinitely small; p isn't moved.
 *  - What it guarantees: every triangle sees the same perturbed segment, and
 *    that segment meets no edge and no vertex (unless p does, which is
 *    Boundary). So a segment through an edge or a vertex crosses the
 *    triangles around it as one slightly beside it would: crossings of a
 *    closed surface alternate and are never lost or counted twice.
 *  - What it doesn't: the perturbation is fixed in space, not relative to the
 *    direction. Reversing the segment can give other crossings where the
 *    segment is degenerate, and the crossing sum ends at the perturbed q, not
 *    on q if q is on a triangle (at_end says so).
 *  - Boxes stay conservative: a crossing of the perturbed segment is also a
 *    point where the closed segment meets the closed triangle.
 *
 * ray_segment_winding (predicates.h) is the form without perturbation: it
 * reports degenerate contacts instead, for callers that can try another q. */

#include <cstdint>

#include "ubertopo/geom/coord.h"
#include "ubertopo/geom/predicates.h"

namespace ubertopo::geom {

enum class SegTriKind : uint8_t {
  Miss,
  Boundary, /* p lies on the closed triangle */
  Cross,
};

struct SegTri {
  SegTriKind kind = SegTriKind::Miss;
  /** Cross: +1 if the segment ends in front of the triangle (on the side
   * (b - a) x (c - a) points to), -1 if behind. */
  int8_t sign = 0;
  /** Cross: the unperturbed q lies in the triangle's plane, so on the closed
   * triangle: the crossing is at the very end of the segment. */
  bool at_end = false;
};

/** p in the closed triangle (a, b, c), all four coplanar. The triangle must
 * not be degenerate. Points may be constructed (vol3_ext's range). */
template <CoordType C>
bool in_coplanar_triangle_ext(const Point<C> &p, const Point<C> &a, const Point<C> &b, const Point<C> &c)
{
  for (int k = 0; k < 3; k++) {
    const int o = orient2d_proj_ext<C>(a, b, c, k);
    if (o != 0) {
      return orient2d_proj_ext<C>(a, b, p, k) * o >= 0 && orient2d_proj_ext<C>(b, c, p, k) * o >= 0 &&
             orient2d_proj_ext<C>(c, a, p, k) * o >= 0;
    }
  }
  return false;
}

namespace detail {
/** The sign of n . (e, e^2, e^3), n the normal of the triangle (a, b, c); 0
 * only if it is degenerate. */
template <CoordType C> int perturbed_sign(const Point<C> &a, const Point<C> &b, const Point<C> &c)
{
  for (int k = 0; k < 3; k++) {
    if (const int s = orient2d_proj_ext<C>(a, b, c, k)) {
      return s;
    }
  }
  return 0;
}
} // namespace detail

/** The perturbed segment (p, q) against triangle (a, b, c), which must not be
 * degenerate. All five points may be constructed ones, within the range of
 * vol3_ext (CoordTraits::ext_ok), and must be scaled alike. */
template <CoordType C>
SegTri segment_tri(const Point<C> &p, const Point<C> &q, const Point<C> &a, const Point<C> &b, const Point<C> &c)
{
  SegTri r;
  const int sp = vol3_ext<C>(a, b, c, p);
  if (sp == 0) {
    /* the perturbed segment leaves the plane at p */
    r.kind = in_coplanar_triangle_ext<C>(p, a, b, c) ? SegTriKind::Boundary : SegTriKind::Miss;
    return r;
  }
  const int sq = vol3_ext<C>(a, b, c, q);
  if (sq == sp) {
    return r;
  }
  const int end = sq ? sq : detail::perturbed_sign<C>(a, b, c);
  if (end == sp) {
    return r;
  }
  /* det[q - p, x - p, y - p] is linear in q; it is zero for the perturbed q
   * only if p, x and y are collinear, and then p is in the plane */
  const auto side = [&](const Point<C> &x, const Point<C> &y) {
    const int s = vol3_ext<C>(p, q, x, y);
    return s ? s : detail::perturbed_sign<C>(p, x, y);
  };
  const int s1 = side(a, b);
  if (side(b, c) != s1 || side(c, a) != s1) {
    return r;
  }
  r.kind = SegTriKind::Cross;
  r.sign = int8_t(end);
  r.at_end = sq == 0;
  return r;
}

} // namespace ubertopo::geom
