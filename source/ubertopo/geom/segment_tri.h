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
 * reports degenerate contacts instead. Tests use it as an oracle. */

#include <algorithm>
#include <cmath>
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

namespace detail {
/** A coordinate beyond @p v, on its side @p sign, by about span / 16 and at
 * least by the smallest step. */
template <CoordType C> C beyond(C v, int sign, double span)
{
  if constexpr (ExactCoord<C>) {
    return v + CoordTraits<C>::from_int(sign * (1 + int64_t(span / 16)));
  }
  else {
    const C w = C(double(v) + sign * span / 16);
    return (sign > 0 ? w > v : w < v) ? w : C(std::nextafter(v, C(sign * INFINITY)));
  }
}
/** A coordinate a little above @p v, unless that rounds to v. */
template <CoordType C> C nudged(C v, double d)
{
  if constexpr (ExactCoord<C>) {
    return v + CoordTraits<C>::from_int(1 + int64_t(d));
  }
  else {
    return C(double(v) + d);
  }
}
} // namespace detail

/** The end of a segment from @p p, in the box [lo, hi], that leaves the box
 * by its nearest side: for crossings with anything closed in that box. The
 * segment ends just outside the box, so the segment is short. A slight skew
 * makes hits on edges and vertices rare (such hits cost time but give correct
 * results). False if the end would leave the range of vol3_ext. */
template <CoordType C> bool exit_point(const Point<C> &p, const Point<C> &lo, const Point<C> &hi, Point<C> &q)
{
  using T = CoordTraits<C>;
  int axis = 0, sign = 0;
  double best = INFINITY, span = 0;
  for (int i = 0; i < 3; i++) {
    const double v = T::to_double(p[i]), up = T::to_double(hi[i]) - v, down = v - T::to_double(lo[i]);
    span = std::max(span, up + down);
    if (up < best) {
      best = up;
      axis = i;
      sign = 1;
    }
    if (down < best) {
      best = down;
      axis = i;
      sign = -1;
    }
  }
  q[axis] = detail::beyond<C>(sign > 0 ? hi[axis] : lo[axis], sign, span);
  const double len = std::abs(T::to_double(q[axis]) - T::to_double(p[axis]));
  q[(axis + 1) % 3] = detail::nudged<C>(p[(axis + 1) % 3], len / 1021);
  q[(axis + 2) % 3] = detail::nudged<C>(p[(axis + 2) % 3], len / 1531);
  return T::ext_ok(q);
}

} // namespace ubertopo::geom
