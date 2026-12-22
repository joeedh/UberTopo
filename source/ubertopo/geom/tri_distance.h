#pragma once

/* Closest points of points, segments and triangles in double, with a
 * certified interval of their distance (plan 2026-12-22-clearance-overlap-
 * thickness, stage 0).
 *
 * Each function gives a witness pair p, q (p on the first set, q on the
 * second, up to rounding) and an interval [lo, hi] that holds the exact
 * distance between the two sets, the convex hulls of their points:
 *  - hi: |p - q| plus how far each computed witness can be from its set;
 *  - lo: a separating-axis bound along r = p - q. For any direction r,
 *    (min over A of r.x - max over B of r.y) / |r| is at most the distance
 *    between the hulls, and it equals the distance when r is the direction
 *    of the closest pair. Any r gives a valid bound, so rounding in the
 *    witness only loosens it; the margins below cover the dot products.
 * So the interval doesn't depend on how well conditioned the witness search
 * is: a sliver or nearly parallel edges only make it wider. lo is never
 * below 0. Meeting sets have lo = 0, and hi is whatever the witnesses give.
 *
 * Everything is computed relative to the first corner of the first set, so
 * the error scales with M, the largest coordinate difference from it (the
 * sets' size and their distance), not with their distance from the origin.
 *
 * Witnesses: Ericson, Real-Time Collision Detection, 5.1.5 (point and
 * triangle) and 5.1.9 (two segments). Two triangles: the closest of the six
 * corner-triangle pairs and the nine edge pairs, which holds the closest pair
 * of two disjoint triangles. A triangle whose corners make no area is
 * measured by its edges. Triangles that meet are tri_meet.h's question. */

#include <algorithm>
#include <cmath>

#include "litestl/math/vector.h"

namespace ubertopo::geom {

/** A witness pair and the interval of the distance (see the header comment).
 * p and q are absolute (rounded; for reporting). d is |p - q| as computed. */
struct ClosestPair {
  litestl::math::double3 p, q;
  double d = 0, lo = 0, hi = 0;
};

namespace tri_distance_detail {

inline constexpr double kU = 0x1p-53; /* unit roundoff */

struct V {
  double x[3];
  double operator[](int i) const
  {
    return x[i];
  }
};
inline V sub(const V &a, const V &b)
{
  return {{a.x[0] - b.x[0], a.x[1] - b.x[1], a.x[2] - b.x[2]}};
}
inline V add(const V &a, const V &b)
{
  return {{a.x[0] + b.x[0], a.x[1] + b.x[1], a.x[2] + b.x[2]}};
}
inline V scale(const V &a, double s)
{
  return {{a.x[0] * s, a.x[1] * s, a.x[2] * s}};
}
inline double dot(const V &a, const V &b)
{
  return a.x[0] * b.x[0] + a.x[1] * b.x[1] + a.x[2] * b.x[2];
}
inline double clamp01(double v)
{
  return v < 0 ? 0 : (v > 1 ? 1 : v);
}

/** A candidate pair, relative to the base corner. */
struct Cand {
  V p{{0, 0, 0}}, q{{0, 0, 0}};
  double d2 = INFINITY;
};
inline void keep(Cand &best, const V &p, const V &q)
{
  const V r = sub(p, q);
  const double d2 = dot(r, r);
  if (d2 < best.d2) { /* NaN never wins */
    best = {p, q, d2};
  }
}

/** The point of segment [a, b] nearest to x. */
inline V closest_on_segment(const V &x, const V &a, const V &b)
{
  const V d = sub(b, a);
  const double dd = dot(d, d);
  if (!(dd > 0)) {
    return a;
  }
  return add(a, scale(d, clamp01(dot(sub(x, a), d) / dd)));
}

/** The point of triangle abc nearest to x (Ericson 5.1.5); by its edges if
 * the triangle has no area as computed. */
inline V closest_on_triangle(const V &x, const V &a, const V &b, const V &c)
{
  const V ab = sub(b, a), ac = sub(c, a), ax = sub(x, a);
  const double d1 = dot(ab, ax), d2 = dot(ac, ax);
  if (d1 <= 0 && d2 <= 0) {
    return a;
  }
  const V bx = sub(x, b);
  const double d3 = dot(ab, bx), d4 = dot(ac, bx);
  if (d3 >= 0 && d4 <= d3) {
    return b;
  }
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0 && d1 - d3 > 0) {
    return add(a, scale(ab, clamp01(d1 / (d1 - d3))));
  }
  const V cx = sub(x, c);
  const double d5 = dot(ab, cx), d6 = dot(ac, cx);
  if (d6 >= 0 && d5 <= d6) {
    return c;
  }
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0 && d2 - d6 > 0) {
    return add(a, scale(ac, clamp01(d2 / (d2 - d6))));
  }
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0 && (d4 - d3) + (d5 - d6) > 0) {
    return add(b, scale(sub(c, b), clamp01((d4 - d3) / ((d4 - d3) + (d5 - d6)))));
  }
  const double sum = va + vb + vc;
  if (!(sum > 0) || !std::isfinite(sum)) {
    /* no area as computed: the nearest of the edges */
    Cand best;
    keep(best, x, closest_on_segment(x, a, b));
    keep(best, x, closest_on_segment(x, b, c));
    keep(best, x, closest_on_segment(x, c, a));
    return best.q;
  }
  double v = clamp01(vb / sum), w = clamp01(vc / sum);
  if (v + w > 1) {
    const double s = v + w;
    v /= s;
    w /= s;
  }
  return add(add(a, scale(ab, v)), scale(ac, w));
}

/** The closest points of segments [p0, p1] and [q0, q1] (Ericson 5.1.9). */
inline void closest_segments(const V &p0, const V &p1, const V &q0, const V &q1, V &pa, V &pb)
{
  const V d1 = sub(p1, p0), d2 = sub(q1, q0), r = sub(p0, q0);
  const double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r);
  double s = 0, t = 0;
  if (!(a > 0) && !(e > 0)) {
    s = t = 0;
  }
  else if (!(a > 0)) {
    t = clamp01(f / e);
  }
  else {
    const double c = dot(d1, r);
    if (!(e > 0)) {
      s = clamp01(-c / a);
    }
    else {
      const double b = dot(d1, d2);
      const double denom = a * e - b * b;
      s = denom > 0 ? clamp01((b * f - c * e) / denom) : 0;
      t = (b * s + f) / e;
      if (t < 0) {
        t = 0;
        s = clamp01(-c / a);
      }
      else if (t > 1) {
        t = 1;
        s = clamp01((b - c) / a);
      }
    }
  }
  pa = add(p0, scale(d1, s));
  pb = add(q0, scale(d2, t));
}

/** The interval for witness @p best between the hulls of @p a (na points)
 * and @p b (nb), all relative to the base corner @p o, @p m the largest
 * magnitude of their coordinates. */
inline ClosestPair finish(const Cand &best, const V *a, int na, const V *b, int nb, const V &o, double m)
{
  using litestl::math::double3;
  ClosestPair out;
  bool finite = std::isfinite(m);
  for (int i = 0; i < na + nb + 2; i++) {
    const V &x = i < na ? a[i] : (i < na + nb ? b[i - na] : (i == na + nb ? best.p : best.q));
    finite = finite && std::isfinite(x[0]) && std::isfinite(x[1]) && std::isfinite(x[2]);
  }
  if (!finite) {
    /* non-finite input: no witness, nothing certified */
    out.p = out.q = double3(o[0], o[1], o[2]);
    out.d = NAN;
    out.lo = 0;
    out.hi = INFINITY;
    return out;
  }
  out.p = double3(best.p[0] + o[0], best.p[1] + o[1], best.p[2] + o[2]);
  out.q = double3(best.q[0] + o[0], best.q[1] + o[1], best.q[2] + o[2]);
  const V r = sub(best.p, best.q);
  const double rr = dot(r, r);
  const double n = std::sqrt(rr);
  out.d = n;
  /* each witness is within 32 u m of its set per coordinate (the translation,
   * an edge difference, two products and two sums), so within 64 u m */
  out.hi = (n * (1 + 8 * kU) + 128 * kU * m) * (1 + 2 * kU);
  if (!(n > 0)) {
    out.lo = 0;
    return out;
  }
  double amin = INFINITY, bmax = -INFINITY;
  for (int i = 0; i < na; i++) {
    amin = std::min(amin, dot(r, a[i]));
  }
  for (int j = 0; j < nb; j++) {
    bmax = std::max(bmax, dot(r, b[j]));
  }
  const double r1 = std::fabs(r[0]) + std::fabs(r[1]) + std::fabs(r[2]);
  /* per dot product: u |r|_1 m for the translation, gamma_3 |r|_1 m for the
   * sum; 4u |delta| for the difference and the margins' own rounding */
  const double delta = amin - bmax;
  const double num = delta - 4 * kU * std::fabs(delta) - 12 * kU * r1 * m;
  out.lo = num > 0 ? num / (n * (1 + 3 * kU)) * (1 - 8 * kU) : 0;
  return out;
}

inline double magnitude(const V *a, int na, const V *b, int nb)
{
  double m = 0;
  for (int i = 0; i < na; i++) {
    m = std::max({m, std::fabs(a[i][0]), std::fabs(a[i][1]), std::fabs(a[i][2])});
  }
  for (int j = 0; j < nb; j++) {
    m = std::max({m, std::fabs(b[j][0]), std::fabs(b[j][1]), std::fabs(b[j][2])});
  }
  return m * (1 + 4 * kU);
}

inline V rel(const litestl::math::double3 &p, const V &o)
{
  return {{p[0] - o[0], p[1] - o[1], p[2] - o[2]}};
}

} // namespace tri_distance_detail

/** Point @p x and triangle (@p a, @p b, @p c), which may have no area. */
inline ClosestPair point_triangle(const litestl::math::double3 &x,
                                  const litestl::math::double3 &a,
                                  const litestl::math::double3 &b,
                                  const litestl::math::double3 &c)
{
  namespace d = tri_distance_detail;
  const d::V o{{a[0], a[1], a[2]}};
  const d::V t[3] = {d::rel(a, o), d::rel(b, o), d::rel(c, o)}, xs[1] = {d::rel(x, o)};
  d::Cand best;
  best.p = xs[0];
  best.q = d::closest_on_triangle(xs[0], t[0], t[1], t[2]);
  return d::finish(best, xs, 1, t, 3, o, d::magnitude(t, 3, xs, 1));
}

/** Segments [@p p0, @p p1] and [@p q0, @p q1], either of which may be a point. */
inline ClosestPair segment_segment(const litestl::math::double3 &p0,
                                   const litestl::math::double3 &p1,
                                   const litestl::math::double3 &q0,
                                   const litestl::math::double3 &q1)
{
  namespace d = tri_distance_detail;
  const d::V o{{p0[0], p0[1], p0[2]}};
  const d::V s[2] = {d::rel(p0, o), d::rel(p1, o)}, t[2] = {d::rel(q0, o), d::rel(q1, o)};
  d::Cand best;
  d::closest_segments(s[0], s[1], t[0], t[1], best.p, best.q);
  return d::finish(best, s, 2, t, 2, o, d::magnitude(s, 2, t, 2));
}

/** Triangles @p a and @p b (three corners each; either may have no area).
 * For triangles that meet, lo is 0 and the witnesses are only a pair of
 * nearby points. */
inline ClosestPair triangle_triangle(const litestl::math::double3 a[3], const litestl::math::double3 b[3])
{
  namespace d = tri_distance_detail;
  const d::V o{{a[0][0], a[0][1], a[0][2]}};
  const d::V s[3] = {d::rel(a[0], o), d::rel(a[1], o), d::rel(a[2], o)};
  const d::V t[3] = {d::rel(b[0], o), d::rel(b[1], o), d::rel(b[2], o)};
  d::Cand best;
  for (int i = 0; i < 3; i++) {
    d::keep(best, s[i], d::closest_on_triangle(s[i], t[0], t[1], t[2]));
    d::keep(best, d::closest_on_triangle(t[i], s[0], s[1], s[2]), t[i]);
  }
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      d::V p, q;
      d::closest_segments(s[i], s[(i + 1) % 3], t[j], t[(j + 1) % 3], p, q);
      d::keep(best, p, q);
    }
  }
  return d::finish(best, s, 3, t, 3, o, d::magnitude(s, 3, t, 3));
}

} // namespace ubertopo::geom
