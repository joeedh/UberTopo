#pragma once

/* Do two closed triangles meet? (plan 2026-12-22-clearance-overlap-
 * thickness, stage 0.)
 *
 * Exact, from the signs of orient3d and orient2d of the input corners, with
 * no perturbation: a touch at one point counts. segment_tri.h perturbs the
 * segment's end, which is right for counting crossings and wrong here.
 *
 * Two closed triangles meet iff an edge of one meets the other. Their
 * intersection is convex: if they aren't coplanar it is a segment whose ends
 * lie on edges of one or the other; if they are, two edges cross or one
 * triangle holds a corner, so an edge, of the other.
 *
 * Degenerate input is allowed: a triangle whose corners are collinear is the
 * union of its three edges, and an edge may be a point. Every test then
 * reduces to closed segments in a plane, projected along an axis that keeps
 * them apart (lexicographic order along a line, if all are collinear). */

#include "ubertopo/geom/predicates.h"

namespace ubertopo::geom {

namespace tri_meet_detail {

/** Are a, b, c collinear (all three projections degenerate)? */
template <CoordType C> bool collinear(const Point<C> &a, const Point<C> &b, const Point<C> &c)
{
  for (int k = 0; k < 3; k++) {
    if (orient2d_proj<C>(a, b, c, k) != 0) {
      return false;
    }
  }
  return true;
}

/** An axis whose projection of non-degenerate triangle abc keeps its area. */
template <CoordType C> int plane_axis(const Point<C> &a, const Point<C> &b, const Point<C> &c)
{
  for (int k = 0; k < 3; k++) {
    if (orient2d_proj<C>(a, b, c, k) != 0) {
      return k;
    }
  }
  return -1;
}

template <CoordType C> bool same(const Point<C> &a, const Point<C> &b)
{
  return lex_compare<C>(a, b) == 0;
}

/** Closed segments [p0, p1] and [q0, q1], coplanar, in projection along
 * @p axis, which must be injective on their span. */
template <CoordType C>
bool segments_meet_2d(const Point<C> &p0, const Point<C> &p1, const Point<C> &q0, const Point<C> &q1, int axis)
{
  const int d1 = orient2d_proj<C>(q0, q1, p0, axis), d2 = orient2d_proj<C>(q0, q1, p1, axis);
  const int d3 = orient2d_proj<C>(p0, p1, q0, axis), d4 = orient2d_proj<C>(p0, p1, q1, axis);
  if (d1 * d2 < 0 && d3 * d4 < 0) {
    return true; /* a proper crossing */
  }
  return (d1 == 0 && on_segment_collinear_proj<C>(p0, q0, q1, axis)) ||
         (d2 == 0 && on_segment_collinear_proj<C>(p1, q0, q1, axis)) ||
         (d3 == 0 && on_segment_collinear_proj<C>(q0, p0, p1, axis)) ||
         (d4 == 0 && on_segment_collinear_proj<C>(q1, p0, p1, axis));
}

/** Closed point p in closed non-degenerate triangle abc, coplanar, along
 * @p axis (which keeps the triangle's area). */
template <CoordType C>
bool point_in_triangle_2d(const Point<C> &p, const Point<C> &a, const Point<C> &b, const Point<C> &c, int axis)
{
  const int o1 = orient2d_proj<C>(a, b, p, axis), o2 = orient2d_proj<C>(b, c, p, axis),
            o3 = orient2d_proj<C>(c, a, p, axis);
  return (o1 >= 0 && o2 >= 0 && o3 >= 0) || (o1 <= 0 && o2 <= 0 && o3 <= 0);
}

} // namespace tri_meet_detail

/** Do closed segments [p0, p1] and [q0, q1] meet? Either may be a point. */
template <CoordType C>
bool segments_meet(const Point<C> &p0, const Point<C> &p1, const Point<C> &q0, const Point<C> &q1)
{
  namespace d = tri_meet_detail;
  if (vol3<C>(p0, p1, q0, q1) != 0) {
    return false;
  }
  /* an axis injective on the plane, if three of the points span one */
  const Point<C> *tr[4][3] = {{&p0, &p1, &q0}, {&p0, &p1, &q1}, {&p0, &q0, &q1}, {&p1, &q0, &q1}};
  for (const auto &t : tr) {
    const int k = d::plane_axis<C>(*t[0], *t[1], *t[2]);
    if (k >= 0) {
      return d::segments_meet_2d<C>(p0, p1, q0, q1, k);
    }
  }
  /* all on one line: an axis that doesn't collapse it */
  const Point<C> *pts[4] = {&p0, &p1, &q0, &q1};
  for (int i = 1; i < 4; i++) {
    for (int c = 0; c < 3; c++) {
      if (CoordTraits<C>::compare(*pts[0], *pts[i], c) != 0) {
        /* projecting along (c + 2) % 3 keeps coordinate c */
        return d::segments_meet_2d<C>(p0, p1, q0, q1, (c + 2) % 3);
      }
    }
  }
  return true; /* four equal points */
}

/** Does closed segment [s0, s1] meet closed triangle abc? Either may be
 * degenerate. */
template <CoordType C>
bool segment_triangle_meet(const Point<C> &s0, const Point<C> &s1, const Point<C> &a, const Point<C> &b,
                           const Point<C> &c)
{
  namespace d = tri_meet_detail;
  const int axis = d::plane_axis<C>(a, b, c);
  if (axis < 0) {
    return segments_meet<C>(s0, s1, a, b) || segments_meet<C>(s0, s1, b, c) || segments_meet<C>(s0, s1, c, a);
  }
  const int o0 = vol3<C>(a, b, c, s0), o1 = vol3<C>(a, b, c, s1);
  if (o0 * o1 > 0) {
    return false;
  }
  if (o0 == 0 && o1 == 0) {
    return d::point_in_triangle_2d<C>(s0, a, b, c, axis) || d::point_in_triangle_2d<C>(s1, a, b, c, axis) ||
           d::segments_meet_2d<C>(s0, s1, a, b, axis) || d::segments_meet_2d<C>(s0, s1, b, c, axis) ||
           d::segments_meet_2d<C>(s0, s1, c, a, axis);
  }
  /* the segment crosses or touches the plane at one point: is it in the
   * closed triangle? The line through s0 s1 passes there iff it is on the
   * same side of the three edges (Plücker signs). */
  const int w1 = vol3<C>(s0, s1, a, b), w2 = vol3<C>(s0, s1, b, c), w3 = vol3<C>(s0, s1, c, a);
  return (w1 >= 0 && w2 >= 0 && w3 >= 0) || (w1 <= 0 && w2 <= 0 && w3 <= 0);
}

/** Do closed triangles (a0, a1, a2) and (b0, b1, b2) meet? Either may be
 * degenerate. */
template <CoordType C> bool triangles_meet(const Point<C> a[3], const Point<C> b[3])
{
  for (int i = 0; i < 3; i++) {
    if (segment_triangle_meet<C>(a[i], a[(i + 1) % 3], b[0], b[1], b[2]) ||
        segment_triangle_meet<C>(b[i], b[(i + 1) % 3], a[0], a[1], a[2]))
    {
      return true;
    }
  }
  return false;
}

} // namespace ubertopo::geom
