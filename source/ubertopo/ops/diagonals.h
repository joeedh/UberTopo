#pragma once

/** \file
 * Which diagonals a flat face is split along (triangulate.h). Included by
 * triangulate.cc, and by shape/deform/ for faces that aren't in an editor. */

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <span>
#include <utility>
#include <vector>

#include "litestl/math/vector.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::ops {

/** The direction that space is stretched along, a unit vector. No edge at a
 * common angle is square to it, or at the same angle to it as another edge of
 * a rectangle. */
inline constexpr double kStretchAlong[3] = {0.7845, 0.5217, 0.3352};
/** By how much. */
inline constexpr double kStretch = 0.05;

namespace diagonals_detail {

using d3 = litestl::math::double3;

inline double dot(const d3 &a, const d3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
/** The cotangent of the angle at @p at between @p a and @p b. */
inline double cotangent(const d3 &at, const d3 &a, const d3 &b)
{
  const d3 u(a[0] - at[0], a[1] - at[1], a[2] - at[2]), v(b[0] - at[0], b[1] - at[1], b[2] - at[2]);
  const d3 x(u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]);
  return dot(u, v) / std::max(std::sqrt(dot(x, x)), 1e-300);
}

} // namespace diagonals_detail

/**
 * The face's constrained Delaunay triangulation in the stretched space, made
 * from T(f) by flipping edges: @p tris holds T(f)'s triangles, as indices into
 * @p pts, and then the result. @p axis is the one along which T(f) was made
 * (geom::triangulate_poly). In a stretched rectangle the two
 * diagonals differ, so the answer is the same for every parallel copy of a
 * face. Whether a flip is possible is decided exactly, in projection.
 */
template <geom::CoordType C>
void set_diagonals(std::span<const geom::Point<C>> pts, int axis, std::vector<geom::Triangle> &tris)
{
  using namespace diagonals_detail;
  using Side = std::pair<uint32_t, uint32_t>;
  const uint32_t n = uint32_t(pts.size());
  const d3 w(kStretchAlong[0], kStretchAlong[1], kStretchAlong[2]), o = geom::to_double3<C>(pts[0]);
  std::vector<d3> q(n);
  for (uint32_t i = 0; i < n; i++) {
    const d3 p = geom::to_double3<C>(pts[i]), r(p[0] - o[0], p[1] - o[1], p[2] - o[2]);
    const double s = kStretch * dot(r, w);
    q[i] = d3(r[0] + s * w[0], r[1] + s * w[1], r[2] + s * w[2]);
  }
  const auto side = [](uint32_t a, uint32_t b) { return a < b ? Side(a, b) : Side(b, a); };
  std::map<Side, std::array<int, 2>> at; /* the triangles at each side; -1: none */
  for (int t = 0; t < int(tris.size()); t++) {
    for (int i = 0; i < 3; i++) {
      std::array<int, 2> &ts =
          at.try_emplace(side(tris[t][i], tris[t][(i + 1) % 3]), std::array<int, 2>{-1, -1}).first->second;
      ts[ts[0] >= 0 ? 1 : 0] = t;
    }
  }
  std::vector<Side> todo;
  for (const auto &[s, ts] : at) {
    if (ts[1] >= 0) {
      todo.push_back(s);
    }
  }
  /* each flip improves the angles by more than rounding, so this ends; the limit is a safeguard */
  for (size_t left = 64 * size_t(n) * n + 1000; !todo.empty() && left > 0; left--) {
    const Side s = todo.back();
    todo.pop_back();
    const auto it = at.find(s);
    if (it == at.end() || it->second[1] < 0) {
      continue;
    }
    const int t0 = it->second[0], t1 = it->second[1];
    int i = 0; /* t0 = (a, b, c), t1 = (b, a, d) */
    while (side(tris[t0][i], tris[t0][(i + 1) % 3]) != s) {
      i++;
    }
    const uint32_t a = tris[t0][i], b = tris[t0][(i + 1) % 3], c = tris[t0][(i + 2) % 3];
    uint32_t d = 0;
    for (const uint32_t x : tris[t1]) {
      d = x != a && x != b ? x : d;
    }
    if (cotangent(q[c], q[a], q[b]) + cotangent(q[d], q[a], q[b]) >= -1e-10) {
      continue; /* the angles at c and d are 180 degrees or less together */
    }
    const int up = geom::orient2d_proj<C>(pts[a], pts[b], pts[c], axis);
    if (geom::orient2d_proj<C>(pts[a], pts[d], pts[c], axis) != up ||
        geom::orient2d_proj<C>(pts[d], pts[b], pts[c], axis) != up)
    {
      continue; /* a, d, b, c isn't convex */
    }
    const auto moved = [&](const Side &e, int from, int to) {
      std::array<int, 2> &ts = at[e];
      ts[ts[0] == from ? 0 : 1] = to;
    };
    at.erase(it);
    at[side(c, d)] = {t0, t1};
    tris[t0] = {a, d, c};
    tris[t1] = {d, b, c};
    moved(side(a, d), t1, t0);
    moved(side(b, c), t0, t1);
    for (const Side &e : {side(a, d), side(d, b), side(b, c), side(c, a)}) {
      todo.push_back(e);
    }
  }
}

/** The same for a face of a complex. */
template <geom::CoordType C> void set_diagonals(const topo::FaceTess<C> &tess, std::vector<geom::Triangle> &tris)
{
  const auto &pts = tess.points().pts;
  set_diagonals<C>(std::span<const geom::Point<C>>(pts.data(), pts.size()), tess.axis(), tris);
}

} // namespace ubertopo::ops
