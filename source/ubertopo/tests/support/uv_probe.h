#pragma once

/* The transforms of §5.3's invariance probes (plan 2026-12-02-uv-generation),
 * on a UvTestMesh. Each returns a new mesh with its layouts carried along:
 * corner UVs and pins move with their corners, seams with their positions.
 *
 * Exact transforms, which don't change which faces are planar:
 *  - scaled_pow2: positions times 2^k;
 *  - permuted_axes: an axis permutation with sign changes;
 *  - translated: by a vector the caller picks representable (multiples of a
 *    power of two coarse enough for every coordinate).
 * Order changes:
 *  - permuted_positions: the positions renumbered;
 *  - permuted_polygons: the polygons reordered;
 *  - rotated_loop_heads: each loop starts at another of its corners.
 *
 * W3 uses them to check that the metrics don't depend on these; the solver's
 * probes (W10 onward) will compare UVs up to the applied similarity. */

#include <array>
#include <cstdint>

#include "litestl/util/vector.h"
#include "splitmix64.h"
#include "uv_mesh.h"

namespace ubertopo::test::uvprobe {

namespace util = litestl::util;
using litestl::math::double3;

inline UvTestMesh scaled_pow2(const UvTestMesh &m, int k)
{
  UvTestMesh o = m;
  for (double3 &p : o.positions) {
    p = double3(std::ldexp(p[0], k), std::ldexp(p[1], k), std::ldexp(p[2], k));
  }
  return o;
}

/** out[i] = sign[i] * in[axis[i]] */
inline UvTestMesh permuted_axes(const UvTestMesh &m, std::array<int, 3> axis, std::array<int, 3> sign)
{
  UvTestMesh o = m;
  for (double3 &p : o.positions) {
    const double3 q = p;
    p = double3(sign[0] * q[axis[0]], sign[1] * q[axis[1]], sign[2] * q[axis[2]]);
  }
  return o;
}

inline UvTestMesh translated(const UvTestMesh &m, const double3 &t)
{
  UvTestMesh o = m;
  for (double3 &p : o.positions) {
    p = double3(p[0] + t[0], p[1] + t[1], p[2] + t[2]);
  }
  return o;
}

/* a random permutation of 0..n-1 (Fisher-Yates) */
inline util::Vector<uint32_t> permutation(uint32_t n, uint64_t seed)
{
  util::Vector<uint32_t> p;
  p.resize(int(n));
  for (uint32_t i = 0; i < n; i++) {
    p[int(i)] = i;
  }
  litestl::test::SplitMix64 rng(seed);
  for (uint32_t i = n; i > 1; i--) {
    const uint32_t j = uint32_t(rng.below(i));
    std::swap(p[int(i - 1)], p[int(j)]);
  }
  return p;
}

/** Position i becomes position perm[i]. */
inline UvTestMesh permuted_positions(const UvTestMesh &m, uint64_t seed)
{
  const util::Vector<uint32_t> perm = permutation(uint32_t(m.positions.size()), seed);
  UvTestMesh o = m;
  for (uint32_t i = 0; i < uint32_t(m.positions.size()); i++) {
    o.positions[int(perm[int(i)])] = m.positions[int(i)];
  }
  for (uint32_t &v : o.corner_vert) {
    v = perm[int(v)];
  }
  for (UvTestLayout &l : o.layouts) {
    for (auto &s : l.seams) {
      s = {perm[int(s[0])], perm[int(s[1])]};
    }
  }
  return o;
}

/* rebuilds @p m's corners polygon by polygon in the order @p order, each
 * loop's corners in the order @p corner_of(loop, i) gives */
template <typename CornerOf>
UvTestMesh reordered(const UvTestMesh &m, const util::Vector<uint32_t> &order, CornerOf &&corner_of)
{
  UvTestMesh o;
  o.positions = m.positions;
  o.loop_start.clear();
  o.loop_start.append(0u);
  util::Vector<uint32_t> src; /* new corner -> old corner */
  for (const uint32_t p : order) {
    UvTestPolygon poly = m.polygons[int(p)];
    const uint32_t first = poly.first_loop;
    poly.first_loop = o.loop_count();
    for (uint32_t l = first; l < first + poly.loop_count; l++) {
      const uint32_t n = m.loop_start[int(l + 1)] - m.loop_start[int(l)];
      for (uint32_t i = 0; i < n; i++) {
        const uint32_t c = corner_of(l, i);
        o.corner_vert.append(m.corner_vert[int(c)]);
        src.append(c);
      }
      o.loop_start.append(o.corner_count());
    }
    o.polygons.append(poly);
  }
  for (const UvTestLayout &l : m.layouts) {
    UvTestLayout n;
    n.name = l.name;
    n.seams = l.seams;
    if (l.uv.size()) {
      for (const uint32_t c : src) {
        n.uv.append(l.uv[int(c)]);
      }
    }
    if (l.pin.size()) {
      for (const uint32_t c : src) {
        n.pin.append(l.pin[int(c)]);
      }
    }
    o.layouts.append(std::move(n));
  }
  return o;
}

inline UvTestMesh permuted_polygons(const UvTestMesh &m, uint64_t seed)
{
  const util::Vector<uint32_t> order = permutation(uint32_t(m.polygons.size()), seed);
  return reordered(m, order, [&](uint32_t l, uint32_t i) { return m.loop_start[int(l)] + i; });
}

inline UvTestMesh rotated_loop_heads(const UvTestMesh &m, uint64_t seed)
{
  util::Vector<uint32_t> order, shift;
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    order.append(p);
  }
  litestl::test::SplitMix64 rng(seed);
  for (uint32_t l = 0; l < m.loop_count(); l++) {
    shift.append(uint32_t(rng.below(m.loop_start[int(l + 1)] - m.loop_start[int(l)])));
  }
  return reordered(m, order, [&](uint32_t l, uint32_t i) {
    const uint32_t b = m.loop_start[int(l)], n = m.loop_start[int(l + 1)] - b;
    return b + (i + shift[int(l)]) % n;
  });
}

} // namespace ubertopo::test::uvprobe
