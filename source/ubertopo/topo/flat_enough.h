#pragma once

/** \file
 * This file decides whether a face is flat (see the plan docs/plans/2026-12-27-bent-faces.md and DEC-031).
 *
 * Double coordinates end up out of flat by a few rounding steps after a mesh is
 * turned by its corners (or after a point on a slanted face is computed). In a complex with
 * double coordinates such a face counts as flat: all its corners, its holes'
 * included, are within a tolerance of one plane. The tolerance is the larger of
 *
 *  - a millionth of the face's narrow side (its area divided by its length), but
 *    at most kFlatMost, and
 *  - kFlatSteps rounding steps of its largest coordinate.
 *
 * The other coordinate types have larger steps, so a real bend can be as small
 * as their rounding. For them only an exactly planar face is flat.
 *
 * A flat face that is not exactly planar has a projection axis, just as a bent
 * face does (face_geom.h). The axis controls the triangulation of the face and
 * does not show that the face is bent. Code that wants to know whether a face is bent has to ask here. */

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <type_traits>

#include "litestl/math/vector.h"
#include "ubertopo/geom/predicates.h"

namespace ubertopo::topo {

/** True for the coordinate types whose faces have a tolerance. */
template <geom::CoordType C> inline constexpr bool kFlatTolerance = std::is_same_v<C, double>;

/** The tolerance as a part of the face's narrow side. */
inline constexpr double kFlatPart = 1e-6;
/** The most that kFlatPart gives, in units. A square of about 35 reaches it. */
inline constexpr double kFlatMost = 2.5e-5;
/** Rounding steps of the largest coordinate that are always allowed. */
inline constexpr double kFlatSteps = 16;

/** The tolerance of a face with this @p narrow side, whose coordinates are at most @p largest. */
inline double flat_tolerance(double narrow, double largest)
{
  const double step = std::nextafter(largest, std::numeric_limits<double>::infinity()) - largest;
  return std::max(std::min(kFlatPart * narrow, kFlatMost), kFlatSteps * step);
}

/** How far the corners of a face are from one plane, and how far they may be.
 * The plane has the face's Newell normal, which a corner in the middle of a
 * straight side doesn't change. */
struct FaceFlatness {
  /** The face has an area, so the rest is meaningful. */
  bool known = false;
  litestl::math::double3 origin{0, 0, 0}, normal{0, 0, 0};
  /** The corners' heights over the plane through origin. */
  double lo = 0, hi = 0;
  double tolerance = 0;

  /** The largest distance of a corner from the plane midway between them. */
  double off() const
  {
    return (hi - lo) / 2;
  }
  bool flat() const
  {
    return known && off() <= tolerance;
  }
  /** Height of @p p over the plane midway between the corners. */
  double height(const litestl::math::double3 &p) const
  {
    const double x = p[0] - origin[0], y = p[1] - origin[1], z = p[2] - origin[2];
    return x * normal[0] + y * normal[1] + z * normal[2] - (lo + hi) / 2;
  }
  /** The face would still be flat with @p p as one more corner. */
  bool takes(const litestl::math::double3 &p) const
  {
    return known && off() + std::fabs(height(p)) <= 2 * tolerance;
  }
};

/** The flatness of the face with the loops @p view, for any coordinate type. */
template <geom::CoordType C> FaceFlatness face_flatness(const geom::PolyView<C> &view)
{
  using litestl::math::double3;
  FaceFlatness out;
  if (view.pts.size() < 3) {
    return out;
  }
  out.origin = geom::to_double3<C>(view.pts[0]);
  const auto rel = [&](const geom::Point<C> &p) {
    const double3 q = geom::to_double3<C>(p);
    return double3(q[0] - out.origin[0], q[1] - out.origin[1], q[2] - out.origin[2]);
  };
  const auto cross = [](const double3 &a, const double3 &b) {
    return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
  };
  const auto dot = [](const double3 &a, const double3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto each_side = [&](auto &&fn) {
    for (uint32_t l = 0; l < view.loop_count(); l++) {
      const auto pts = view.loop(l);
      for (size_t i = 0; i < pts.size(); i++) {
        fn(rel(pts[i]), rel(pts[i + 1 < pts.size() ? i + 1 : 0]));
      }
    }
  };
  double3 n(0, 0, 0);
  each_side([&](const double3 &a, const double3 &b) {
    const double3 c = cross(a, b);
    n = double3(n[0] + c[0], n[1] + c[1], n[2] + c[2]);
  });
  const double twice_area = std::sqrt(dot(n, n));
  if (!(twice_area > 0) || !std::isfinite(twice_area)) {
    return out;
  }
  out.normal = double3(n[0] / twice_area, n[1] / twice_area, n[2] / twice_area);
  double3 c(0, 0, 0); /* the center of the area: corners on a straight side don't move it */
  each_side([&](const double3 &a, const double3 &b) {
    const double w = dot(cross(a, b), out.normal) / twice_area / 3;
    for (int i = 0; i < 3; i++) {
      c[i] += w * (a[i] + b[i]);
    }
  });
  double reach = 0, largest = 0;
  for (const geom::Point<C> &p : view.pts) {
    const double3 q = geom::to_double3<C>(p), r = rel(p);
    const double3 d(r[0] - c[0], r[1] - c[1], r[2] - c[2]);
    const double h = dot(r, out.normal);
    out.lo = std::min(out.lo, h);
    out.hi = std::max(out.hi, h);
    reach = std::max(reach, dot(d, d));
    largest = std::max({largest, std::fabs(q[0]), std::fabs(q[1]), std::fabs(q[2])});
  }
  const double length = 2 * std::sqrt(reach);
  out.tolerance = flat_tolerance((twice_area / 2) / length, largest);
  out.known = std::isfinite(out.tolerance);
  return out;
}

/** The flatness of points in any order, such as the corners of several faces.
 * The plane goes across @p across if it is given, a vector of any length, and
 * else through three points that are far apart. The narrow side is the largest
 * distance of a point from the line between two such points.
 *
 * The answer doesn't depend on the order, and points between others don't
 * change it: each of the three points is the farthest from something, and of
 * two that are equally far the first by coordinates is taken. */
inline FaceFlatness points_flatness(std::span<const litestl::math::double3> pts,
                                    const litestl::math::double3 *across = nullptr)
{
  using litestl::math::double3;
  FaceFlatness out;
  if (pts.size() < 3) {
    return out;
  }
  const auto sub = [](const double3 &a, const double3 &b) { return double3(a[0] - b[0], a[1] - b[1], a[2] - b[2]); };
  const auto dot = [](const double3 &a, const double3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto cross = [](const double3 &a, const double3 &b) {
    return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
  };
  double largest = 0;
  double3 lo = pts[0], hi = pts[0];
  for (const double3 &p : pts) {
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], p[i]);
      hi[i] = std::max(hi[i], p[i]);
      largest = std::max(largest, std::fabs(p[i]));
    }
  }
  /* the point where size_of is largest */
  const auto farthest = [&](auto &&size_of) {
    const double3 *best = &pts[0];
    double most = -1;
    for (const double3 &p : pts) {
      const double s = size_of(p);
      if (s > most || (s == most && geom::lex_compare<double>(p, *best) < 0)) {
        most = s, best = &p;
      }
    }
    return *best;
  };
  const double3 middle((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2);
  const auto from = [&](const double3 &c) {
    return [&, c](const double3 &p) { return dot(sub(p, c), sub(p, c)); };
  };
  out.origin = farthest(from(middle));
  const double3 ab = sub(farthest(from(out.origin)), out.origin);
  const auto across_ab = [&](const double3 &p) { return cross(ab, sub(p, out.origin)); };
  double3 n = across_ab(farthest([&](const double3 &p) { return dot(across_ab(p), across_ab(p)); }));
  const double longest = dot(ab, ab), widest = dot(n, n);
  const double narrow = std::sqrt(widest) / std::sqrt(longest);
  n = across ? *across : n;
  const double size = std::sqrt(dot(n, n));
  if (!(size > 0) || !(narrow > 0) || !std::isfinite(size)) {
    return out;
  }
  out.normal = double3(n[0] / size, n[1] / size, n[2] / size);
  for (const double3 &p : pts) {
    const double h = dot(sub(p, out.origin), out.normal);
    out.lo = std::min(out.lo, h);
    out.hi = std::max(out.hi, h);
  }
  out.tolerance = flat_tolerance(narrow, largest);
  out.known = std::isfinite(out.tolerance);
  return out;
}

} // namespace ubertopo::topo
