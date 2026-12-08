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
 *  The renumberings keep each element's persistent ID with keep_ids (W18,
 *  §5.3 v3), else IDs follow the new indices (W3's metric probes); the loop
 *  head rotation always keeps them. The reorderings can return the corner
 *  map (new corner -> old corner).
 * The sensitivity probe: jittered, every coordinate moved by up to eps L.
 *
 * W3 uses them to check that the metrics don't depend on these; the solver's
 * probes (W10 onward) will compare UVs up to the applied similarity. */

#include <array>
#include <cmath>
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

/* the key position @p i or polygon @p i derives its ID from (UvTestMesh's
 * vert_key / face_key; the index when they are empty) */
inline uint32_t key_of(const util::Vector<uint32_t> &keys, uint32_t i)
{
  return keys.size() ? keys[int(i)] : i;
}

/** Position i becomes position perm[i]. With @p keep_ids each position keeps
 * its persistent ID (vert_key), so the built complex is the same: the builder
 * orders rows by ID (topo/builder.h). Without, IDs follow the new indices, so
 * every tie-break by ID can change. Corners keep their order. */
inline UvTestMesh permuted_positions(const UvTestMesh &m, uint64_t seed, bool keep_ids = false)
{
  const util::Vector<uint32_t> perm = permutation(uint32_t(m.positions.size()), seed);
  UvTestMesh o = m;
  if (keep_ids) {
    o.vert_key.resize(m.positions.size());
  }
  else {
    o.vert_key.clear();
  }
  for (uint32_t i = 0; i < uint32_t(m.positions.size()); i++) {
    o.positions[int(perm[int(i)])] = m.positions[int(i)];
    if (keep_ids) {
      o.vert_key[int(perm[int(i)])] = key_of(m.vert_key, i);
    }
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
 * loop's corners in the order @p corner_of(loop, i) gives. With @p keep_ids
 * polygon order[j] keeps its ID (face_key), else IDs follow the new indices.
 * @p corner_src, if given, gets the old corner of each new corner. */
template <typename CornerOf>
UvTestMesh reordered(const UvTestMesh &m, const util::Vector<uint32_t> &order, CornerOf &&corner_of,
                     bool keep_ids = false, util::Vector<uint32_t> *corner_src = nullptr)
{
  UvTestMesh o;
  o.positions = m.positions;
  o.vert_key = m.vert_key;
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
    if (keep_ids) {
      o.face_key.append(key_of(m.face_key, p));
    }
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
  if (corner_src) {
    *corner_src = std::move(src);
  }
  return o;
}

inline UvTestMesh permuted_polygons(const UvTestMesh &m, uint64_t seed, bool keep_ids = false,
                                    util::Vector<uint32_t> *corner_src = nullptr)
{
  const util::Vector<uint32_t> order = permutation(uint32_t(m.polygons.size()), seed);
  return reordered(
      m, order, [&](uint32_t l, uint32_t i) { return m.loop_start[int(l)] + i; }, keep_ids, corner_src);
}

/** Each loop starts at another of its corners; polygons keep their order and
 * their IDs. */
inline UvTestMesh rotated_loop_heads(const UvTestMesh &m, uint64_t seed, util::Vector<uint32_t> *corner_src = nullptr)
{
  util::Vector<uint32_t> order, shift;
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    order.append(p);
  }
  litestl::test::SplitMix64 rng(seed);
  for (uint32_t l = 0; l < m.loop_count(); l++) {
    shift.append(uint32_t(rng.below(m.loop_start[int(l + 1)] - m.loop_start[int(l)])));
  }
  return reordered(
      m, order,
      [&](uint32_t l, uint32_t i) {
        const uint32_t b = m.loop_start[int(l)], n = m.loop_start[int(l + 1)] - b;
        return b + (i + shift[int(l)]) % n;
      },
      true, corner_src);
}

/** The mean length of the loops' edges (each edge once per loop side). */
inline double mean_edge_length(const UvTestMesh &m)
{
  double sum = 0.0;
  uint64_t n = 0;
  for (uint32_t l = 0; l < m.loop_count(); l++) {
    const uint32_t b = m.loop_start[int(l)], e = m.loop_start[int(l + 1)];
    for (uint32_t c = b; c < e; c++) {
      const double3 &p = m.positions[int(m.corner_vert[int(c)])];
      const double3 &q = m.positions[int(m.corner_vert[int(c + 1 < e ? c + 1 : b)])];
      const double dx = p[0] - q[0], dy = p[1] - q[1], dz = p[2] - q[2];
      sum += std::sqrt(dx * dx + dy * dy + dz * dz);
      n++;
    }
  }
  return n ? sum / double(n) : 0.0;
}

/** The sensitivity probe (§5.3): every coordinate moved by up to
 * @p eps * L, L the mean edge length, uniformly and seeded. Not exact: a
 * planar face may become non-planar (the builder projects it). */
inline UvTestMesh jittered(const UvTestMesh &m, double eps, uint64_t seed)
{
  UvTestMesh o = m;
  const double h = eps * mean_edge_length(m);
  litestl::test::SplitMix64 rng(seed);
  for (double3 &p : o.positions) {
    p = double3(p[0] + h * (2.0 * rng.unit() - 1.0), p[1] + h * (2.0 * rng.unit() - 1.0),
                p[2] + h * (2.0 * rng.unit() - 1.0));
  }
  return o;
}

} // namespace ubertopo::test::uvprobe
