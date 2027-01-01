#pragma once

/* Boxes and segments for the box tree (plan 2026-11-24-bvh W5, §4.4, §4.5).
 *
 * Coordinates are doubles in the units of the blocks' points (geom's
 * to_double), so this layer knows neither topo nor CoordTraits (D1).
 *  - Box: an exact box of points, in doubles.
 *  - Node boxes are floats rounded outward, so they contain the exact box.
 *  - SegmentTest: does a segment meet a closed box? Conservative: a segment
 *    that meets the box always does; one that misses it by a relative 2^-50
 *    of the segment may too. */

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ubertopo::spatial {

/** A closed box; empty while lo > hi. */
struct Box {
  double lo[3] = {INFINITY, INFINITY, INFINITY};
  double hi[3] = {-INFINITY, -INFINITY, -INFINITY};

  bool empty() const
  {
    return lo[0] > hi[0];
  }
  void add(const double p[3])
  {
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], p[i]);
      hi[i] = std::max(hi[i], p[i]);
    }
  }
  void add(const Box &b)
  {
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], b.lo[i]);
      hi[i] = std::max(hi[i], b.hi[i]);
    }
  }
  bool overlaps(const Box &b) const
  {
    for (int i = 0; i < 3; i++) {
      if (lo[i] > b.hi[i] || b.lo[i] > hi[i]) {
        return false;
      }
    }
    return true;
  }
  bool contains(const Box &b) const
  {
    for (int i = 0; i < 3; i++) {
      if (b.lo[i] < lo[i] || b.hi[i] > hi[i]) {
        return false;
      }
    }
    return true;
  }
  /** Half the surface area: the SAH's measure. 0 for an empty box. */
  double half_area() const
  {
    if (empty()) {
      return 0;
    }
    const double x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2];
    return x * y + y * z + z * x;
  }
};

/** T on its own @p A-byte boundary: for shared arrays of cache lines. The
 * types themselves aren't over-aligned, so that ordinary vectors, which align
 * only to the allocator's boundary, can hold them. sizeof(T) must be a
 * multiple of A, so that an array of Aligned is one of T. */
template <typename T, size_t A> struct alignas(A) Aligned {
  T v;
};

/** Returns the largest float at most @p d and the smallest float at least @p d. */
inline float float_below(double d)
{
  const float f = float(d);
  return double(f) > d ? std::nextafter(f, -INFINITY) : f;
}
inline float float_above(double d)
{
  const float f = float(d);
  return double(f) < d ? std::nextafter(f, INFINITY) : f;
}

/** A segment from p to q, for many box tests. */
class SegmentTest {
public:
  SegmentTest(const double p[3], const double q[3])
  {
    for (int i = 0; i < 3; i++) {
      p_[i] = p[i];
      d_[i] = q[i] - p[i];
    }
  }

  /** Does the segment meet the closed box [lo, hi]? The parameters of the
   * slabs, (lo - p) / (q - p), have three roundings each (the difference,
   * q - p and the quotient), so the interval is widened by 8 units of the
   * last place on either side (Ize 2013). A zero component is a test of p.
   * F: float (node boxes) or double (exact boxes). */
  template <typename F> bool meets(const F lo[3], const F hi[3]) const
  {
    double t0;
    return meets_at(lo, hi, t0);
  }
  /** The same, and where: @p t0 is at most the parameter at which the segment
   * enters the box (0 if p is in it). */
  template <typename F> bool meets_at(const F lo[3], const F hi[3], double &t0) const
  {
    constexpr double w = 8 * 0x1p-53;
    double t1 = 1;
    t0 = 0;
    for (int i = 0; i < 3; i++) {
      if (d_[i] == 0) {
        if (p_[i] < double(lo[i]) || p_[i] > double(hi[i])) {
          return false;
        }
        continue;
      }
      double a = (double(lo[i]) - p_[i]) / d_[i], b = (double(hi[i]) - p_[i]) / d_[i];
      if (a > b) {
        std::swap(a, b);
      }
      t0 = std::max(t0, a - std::abs(a) * w);
      t1 = std::min(t1, b + std::abs(b) * w);
      if (t0 > t1) {
        return false;
      }
    }
    return true;
  }

private:
  double p_[3], d_[3];
};

} // namespace ubertopo::spatial
