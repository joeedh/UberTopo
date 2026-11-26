#pragma once

/* Exact segment-box test on integers, an oracle for the box tree's
 * conservative one (test_bvh, test_locate). */

#include <cstdint>

#include "litestl/math/wideint.h"

namespace ubertopo::test {

/** a * b < c * d, exactly. */
inline bool less_product(int64_t a, int64_t b, int64_t c, int64_t d)
{
  using litestl::math::Int128;
  return Int128::from(a) * Int128::from(b) < Int128::from(c) * Int128::from(d);
}

/** Does segment (p, q) meet the closed box [lo, hi]? Exactly, on integers
 * (|q - p| and the box's distances below 2^62): the slab parameters are
 * compared as fractions. */
inline bool segment_meets_box(const int64_t p[3], const int64_t q[3], const int64_t lo[3], const int64_t hi[3])
{
  int64_t n0 = 0, d0 = 1, n1 = 1, d1 = 1;
  for (int i = 0; i < 3; i++) {
    const int64_t d = q[i] - p[i];
    if (d == 0) {
      if (p[i] < lo[i] || p[i] > hi[i]) {
        return false;
      }
      continue;
    }
    const int64_t s = d > 0 ? 1 : -1;
    const int64_t a = s * ((d > 0 ? lo[i] : hi[i]) - p[i]), b = s * ((d > 0 ? hi[i] : lo[i]) - p[i]);
    if (less_product(n0, s * d, a, d0)) {
      n0 = a;
      d0 = s * d;
    }
    if (less_product(b, d1, n1, s * d)) {
      n1 = b;
      d1 = s * d;
    }
  }
  return !less_product(n1, d0, n0, d1);
}

} // namespace ubertopo::test
