#pragma once

/**
 * Whether a shape has a point in a convex region of half-spaces `n.p + w >= 0`
 * (plan 2026-12-03-complex-region §2.2-2.3). The planes needn't be normalised.
 *
 * One tolerance rule throughout, coredcc's `outsidePlane`: a shape is outside a
 * plane when the largest `n.p + w` over its corners is below `-8 eps size`,
 * with `size` sized as `boxOutside` sizes the shape's box. Otherwise it is
 * clipped against the plane moved out by that same amount. Every sum runs in
 * `boxOutside`'s order (w, then x, y, z), so floating-point rounding is
 * monotone between a box and the points in it: a box `boxOutside` rejects has
 * every shape in it rejected (`boxOutside` is in `coredcc/bvh/kernels.h`), and a box `inside_all` accepts has every point in
 * it accepted.
 */

#include "coredcc/bvh/box.h"
#include "coredcc/bvh/ray.h"

#include "litestl/math/vector.h"

#include <cmath>
#include <limits>
#include <span>

namespace ubertopo::dcc::region {

using d3 = litestl::math::double3;
using Planes = std::span<const coredcc::BvhPlane>;

/** `n.p + w`, in `boxOutside`'s order. */
inline double side(const coredcc::BvhPlane &pl, const d3 &p)
{
  double s = pl.w;
  for (int a = 0; a < 3; a++) {
    s += pl.n[a] * p[a];
  }
  return s;
}

inline bool finite(const d3 &p)
{
  return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

/** The slack `outsidePlane` allows a shape with these corners against @p pl. */
inline double slack(const coredcc::BvhPlane &pl, const d3 *p, int n)
{
  double size = std::fabs(pl.w);
  for (int a = 0; a < 3; a++) {
    double m = 0;
    for (int i = 0; i < n; i++) {
      m = std::fmax(m, std::fabs(pl.n[a] * p[i][a]));
    }
    size += m;
  }
  return size * (8.0 * std::numeric_limits<double>::epsilon());
}

/** Whether every point of the non-empty box @p b is inside every plane. */
inline bool inside_all(Planes planes, const coredcc::Box3d &b)
{
  if (b.empty()) {
    return false;
  }
  for (const coredcc::BvhPlane &pl : planes) {
    double low = pl.w;
    for (int a = 0; a < 3; a++) {
      const double x = pl.n[a] * b.min[a], y = pl.n[a] * b.max[a];
      low += x < y ? x : y;
    }
    if (!(low >= 0)) {
      return false;
    }
  }
  return true;
}

/** Whether point @p p is in the region. */
inline bool point_in(Planes planes, const d3 &p)
{
  if (!finite(p)) {
    return false;
  }
  for (const coredcc::BvhPlane &pl : planes) {
    if (side(pl, p) < -slack(pl, &p, 1)) {
      return false;
    }
  }
  return true;
}

/** Whether segment [a, b] has a point in the region (Cyrus-Beck). */
inline bool segment_in(Planes planes, const d3 &a, const d3 &b)
{
  if (!finite(a) || !finite(b)) {
    return false;
  }
  const d3 ends[2] = {a, b};
  double t0 = 0, t1 = 1;
  for (const coredcc::BvhPlane &pl : planes) {
    const double t = slack(pl, ends, 2);
    const double da = side(pl, a) + t, db = side(pl, b) + t;
    if (da < 0 && db < 0) {
      return false;
    }
    if (da >= 0 && db >= 0) {
      continue;
    }
    /* opposite sides: the crossing, where the moved plane's value is 0 */
    const double c = da / (da - db);
    if (da < 0) {
      t0 = std::fmax(t0, c);
    }
    else {
      t1 = std::fmin(t1, c);
    }
    if (t0 > t1) {
      return false;
    }
  }
  return true;
}

/** Whether triangle (a, b, c) has a point in the region (Sutherland-Hodgman). */
inline bool triangle_in(Planes planes, const d3 &a, const d3 &b, const d3 &c)
{
  if (!finite(a) || !finite(b) || !finite(c)) {
    return false;
  }
  const d3 corners[3] = {a, b, c};
  /* each plane adds at most one vertex: room for a region's six planes and
   * one more (past that, a crossing that doesn't fit is dropped) */
  constexpr int kMax = 3 + 7;
  d3 buf[2][kMax];
  int n = 3;
  buf[0][0] = a;
  buf[0][1] = b;
  buf[0][2] = c;
  int cur = 0;
  for (const coredcc::BvhPlane &pl : planes) {
    const double t = slack(pl, corners, 3);
    const d3 *in = buf[cur];
    d3 *out = buf[cur ^ 1];
    int m = 0;
    for (int i = 0; i < n; i++) {
      const d3 &p = in[i], &q = in[(i + 1) % n];
      const double dp = side(pl, p) + t, dq = side(pl, q) + t;
      if (dp >= 0) {
        out[m++] = p;
      }
      if ((dp >= 0) != (dq >= 0) && m < kMax) {
        const double s = dp / (dp - dq);
        out[m++] = d3(p[0] + s * (q[0] - p[0]), p[1] + s * (q[1] - p[1]), p[2] + s * (q[2] - p[2]));
      }
    }
    if (m == 0) {
      return false;
    }
    n = m;
    cur ^= 1;
  }
  return true;
}

} // namespace ubertopo::dcc::region
