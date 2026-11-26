#pragma once

/* Leaf blocks of the box tree (plan 2026-11-24-bvh W5, §4.3).
 *
 * A block holds one or two triangles of one face that share an edge, as up
 * to four points stored exactly (S: int32 for Lattice's raw values, float,
 * double), so a query needs no other memory to test them. A block without
 * triangles is a bad block: a face that has no T(f), kept as its box, so
 * that a query meeting it can say it doesn't know.
 *
 *  - count 1: the triangle (p0, p1, p2);
 *  - count 2: also (p2, p1, p3), across the shared edge p1 p2;
 *  - count 0: the box [p0, p1].
 * Both triangles wind as the face's front. tri[] are their indices in T(f).
 *
 * 64 bytes for 4-byte scalars, 128 (two lines) for doubles; FaceBvh keeps
 * them on those boundaries. */

#include <cstdint>

#if defined(_MSC_VER) && !defined(__clang__) && (defined(_M_X64) || defined(_M_IX86))
#include <xmmintrin.h>
#endif

#include "ubertopo/spatial/box.h"

namespace ubertopo::spatial {

template <typename S> struct Block {
  static constexpr size_t kAlign = sizeof(S) == 8 ? 128 : 64;
  S x[4], y[4], z[4];
  uint32_t face;
  uint32_t tri[2];
  uint8_t count;
  uint8_t pad[kAlign - 12 * sizeof(S) - 13]; /* to a whole line, or two */

  bool bad() const
  {
    return count == 0;
  }
  /** The exact box of the points (in doubles, which hold every S exactly). */
  Box box() const
  {
    Box b;
    const int n = count == 0 ? 2 : count + 2;
    for (int i = 0; i < n; i++) {
      const double p[3] = {double(x[i]), double(y[i]), double(z[i])};
      b.add(p);
    }
    return b;
  }
};
static_assert(sizeof(Block<float>) == 64 && sizeof(Block<int32_t>) == 64 && sizeof(Block<double>) == 128);
static_assert(sizeof(Aligned<Block<double>, 128>) == 128 && sizeof(Aligned<Block<float>, 64>) == 64);

/** A hint to load the line at @p p; does nothing where there is no such
 * instruction. */
inline void prefetch(const void *p)
{
#if defined(__clang__) || defined(__GNUC__)
  __builtin_prefetch(p);
#elif defined(_M_X64) || defined(_M_IX86)
  _mm_prefetch(static_cast<const char *>(p), _MM_HINT_T0);
#else
  (void)p;
#endif
}

} // namespace ubertopo::spatial
