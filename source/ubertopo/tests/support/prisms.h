#pragma once

/* Prisms over random polygons with holes, sheared by integer matrices, and an
 * exact oracle for points, on the integers. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

#include "splitmix64.h"
#include "topo_fixtures.h"

namespace ubertopo::test::prisms {

using litestl::test::SplitMix64;
using UV = std::array<int64_t, 2>;

inline std::vector<UV> star(SplitMix64 &r, int n, int64_t cx, int64_t cy, int64_t lo, int64_t hi)
{
  std::vector<UV> out;
  for (int i = 0; i < n; i++) {
    const double a = 2 * std::numbers::pi * (i + 0.4 * double(r.below(1000)) / 1000) / n;
    const double rad = double(r.range(lo, hi));
    out.push_back({cx + std::lround(rad * std::cos(a)), cy + std::lround(rad * std::sin(a))});
  }
  return out;
}

/* a prism over a polygon with holes, loops counter-clockwise (holes
 * clockwise), z in [0, h], mapped by x -> M x + o */
struct Prism {
  std::vector<std::vector<UV>> loops;
  int64_t h = 0;
  int64_t m[3][3];
  I3 o{0, 0, 0};

  I3 map(int64_t x, int64_t y, int64_t z, int64_t k = 1) const
  {
    I3 r;
    for (int i = 0; i < 3; i++) {
      r[i] = m[i][0] * x + m[i][1] * y + m[i][2] * z + k * o[i];
    }
    return r;
  }
};

inline Prism random_prism(SplitMix64 &r, int64_t offset)
{
  Prism p;
  p.loops.push_back(star(r, int(r.range(5, 12)), 0, 0, 20, 30));
  const int holes = int(r.below(3));
  for (int h = 0; h < holes; h++) {
    auto l = star(r, int(r.range(3, 5)), h ? 5 : -5, 0, 3, 4);
    std::reverse(l.begin(), l.end());
    p.loops.push_back(l);
  }
  p.h = r.range(1, 12);
  for (;;) {
    for (auto &row : p.m) {
      for (int64_t &x : row) {
        x = r.range(-1, 2);
      }
    }
    const auto &m = p.m;
    const int64_t det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                        m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                        m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (det > 0) {
      break;
    }
  }
  for (int i = 0; i < 3; i++) {
    p.o[i] = offset + r.range(-5, 5);
  }
  return p;
}

/* where the point (x, y, z) / 4 is: 1 inside, 0 outside, -1 on the boundary */
inline int locate(const Prism &p, int64_t x, int64_t y, int64_t z)
{
  if (z < 0 || z > 4 * p.h) {
    return 0;
  }
  bool inside = false, edge = false;
  for (const auto &l : p.loops) {
    for (size_t i = 0; i < l.size(); i++) {
      const UV a = {4 * l[i][0], 4 * l[i][1]}, b = {4 * l[(i + 1) % l.size()][0], 4 * l[(i + 1) % l.size()][1]};
      const int64_t cr = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
      edge = edge || (cr == 0 && std::min(a[0], b[0]) <= x && x <= std::max(a[0], b[0]) && std::min(a[1], b[1]) <= y &&
                      y <= std::max(a[1], b[1]));
      if ((a[1] <= y) != (b[1] <= y) && (b[1] > a[1] ? cr > 0 : cr < 0)) {
        inside = !inside;
      }
    }
  }
  if (edge) {
    return -1;
  }
  return !inside ? 0 : z == 0 || z == 4 * p.h ? -1 : 1;
}

/** The faces of a prism, fronts out: the sides loop by loop, then the top and
 * the bottom. Returns their keys. */
template <geom::CoordType C>
std::vector<uint32_t> add_prism(GridBuilder<C> &g, const Prism &p, ident::PersistentId front = {}, ident::PersistentId back = {})
{
  std::vector<uint32_t> keys;
  std::vector<std::vector<I3>> top, bottom;
  for (const auto &l : p.loops) {
    top.emplace_back();
    bottom.emplace_back();
    for (const UV &q : l) {
      top.back().push_back(p.map(q[0], q[1], p.h));
      bottom.back().push_back(p.map(q[0], q[1], 0));
    }
    std::reverse(bottom.back().begin(), bottom.back().end());
    for (size_t i = 0; i < l.size(); i++) {
      const UV a = l[i], b = l[(i + 1) % l.size()];
      keys.push_back(g.face({{p.map(a[0], a[1], 0), p.map(b[0], b[1], 0), p.map(b[0], b[1], p.h), p.map(a[0], a[1], p.h)}},
                            front, back));
    }
  }
  keys.push_back(g.face(top, front, back));
  keys.push_back(g.face(bottom, front, back));
  return keys;
}

template <geom::CoordType C> bool build_prism(const Prism &p, topo::Complex<C> &k)
{
  GridBuilder<C> g;
  add_prism<C>(g, p);
  topo::BuildReport br;
  return g.b.build(k, br);
}

} // namespace ubertopo::test::prisms
