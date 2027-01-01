#pragma once

/** \file
 * Whether two triangles of different faces meet away from the vertices and
 * edges that the faces share: the pair test of the filtered global layer
 * (validate_grid.cc). Not a public API.
 *
 * Most pairs that the grid finds are neighbours with a corner or an edge in
 * common, and the full test is slowest for them. So a cheap test comes first.
 * The cheap test is as exact as the full test but can report only one result:
 * the two triangles have nothing in common beyond their shared corners. */

#include <cmath>

#include "ubertopo/topo/validate_detail.h"

namespace ubertopo::topo::vdetail {

/** A triangle of some T(f), as skeleton ids. */
using SkelTri = std::array<uint32_t, 3>;

inline bool has_corner(const SkelTri &t, uint32_t v)
{
  return v == t[0] || v == t[1] || v == t[2];
}

/** The axis along which @p t looks largest, but for rounding. It decides only
 * what is tried first, never an answer. */
template <geom::CoordType C> int widest_axis(const Skeleton<C> &sk, const SkelTri &t)
{
  const auto a = geom::to_double3<C>(sk.pos(t[0])), b = geom::to_double3<C>(sk.pos(t[1])),
             c = geom::to_double3<C>(sk.pos(t[2]));
  const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
  const double n[3] = {std::fabs(u[1] * v[2] - u[2] * v[1]), std::fabs(u[2] * v[0] - u[0] * v[2]),
                       std::fabs(u[0] * v[1] - u[1] * v[0])};
  return n[0] >= n[1] && n[0] >= n[2] ? 0 : n[1] >= n[2] ? 1 : 2;
}

/** Whether, seen along @p axis, the line through some edge of @p p separates
 * the two: p is on one side, and every corner of @p q that isn't an end of the
 * edge is strictly on the other. False if q has no such corner. */
template <geom::CoordType C> bool line_separates(const Skeleton<C> &sk, const SkelTri &p, const SkelTri &q, int axis)
{
  const int side = geom::orient2d_proj<C>(sk.pos(p[0]), sk.pos(p[1]), sk.pos(p[2]), axis);
  if (side == 0) {
    return false; /* seen from its edge, or without area */
  }
  for (int i = 0; i < 3; i++) {
    const uint32_t a = p[size_t(i)], b = p[size_t((i + 1) % 3)], c = p[size_t((i + 2) % 3)];
    bool beyond = false;
    for (const uint32_t v : q) {
      if (v == a || v == b) {
        continue;
      }
      beyond = v != c && geom::orient2d_proj<C>(sk.pos(a), sk.pos(b), sk.pos(v), axis) == -side;
      if (!beyond) {
        break;
      }
    }
    if (beyond) {
      return true;
    }
  }
  return false;
}

/** Whether the corners of @p q that @p p doesn't have are all strictly on one
 * side of p's plane. False if q has no such corner, or p has no plane. */
template <geom::CoordType C> bool plane_separates(const Skeleton<C> &sk, const SkelTri &p, const SkelTri &q)
{
  int side = 0;
  for (const uint32_t v : q) {
    if (has_corner(p, v)) {
      continue;
    }
    const int s = geom::vol3<C>(sk.pos(p[0]), sk.pos(p[1]), sk.pos(p[2]), sk.pos(v));
    if (s == 0 || s == -side) {
      return false;
    }
    side = s;
  }
  return side != 0;
}

/** The cheap test. True: @p x and @p y have no point in common but the corner
 * they share, or the edge between the two corners they share. A false result
 * settles nothing, and the caller must run the full test. */
template <geom::CoordType C> bool triangles_apart(const Skeleton<C> &sk, const SkelTri &x, const SkelTri &y)
{
  const int first = widest_axis<C>(sk, y), second = widest_axis<C>(sk, x);
  if (line_separates<C>(sk, y, x, first) || line_separates<C>(sk, x, y, first)) {
    return true;
  }
  if (second != first && (line_separates<C>(sk, y, x, second) || line_separates<C>(sk, x, y, second))) {
    return true;
  }
  return plane_separates<C>(sk, y, x) || plane_separates<C>(sk, x, y);
}

/** Whether triangle @p tf of face @p f meets triangle @p tg of face @p g away
 * from vertices and edges that both faces have. The order of the two doesn't
 * matter. */
template <geom::CoordType C>
bool triangles_cross(const Complex<C> &k,
                     Skeleton<C> &sk,
                     uint32_t f,
                     const SkelTri &tf,
                     uint32_t g,
                     const SkelTri &tg,
                     CrossingWork *work = nullptr)
{
  auto shared_edge = [&](uint32_t a, uint32_t b) {
    return skel_segment_on_face<C>(k, sk, a, b, f) && skel_segment_on_face<C>(k, sk, a, b, g);
  };
  if (work) {
    work->pairs++;
  }
  if (triangles_apart<C>(sk, tf, tg)) {
    /* with two corners in common they meet along a segment, which has to be an edge of both */
    uint32_t common[2];
    int n = 0;
    for (const uint32_t v : tf) {
      if (n < 2 && has_corner(tg, v)) {
        common[n++] = v;
      }
    }
    return n == 2 && !shared_edge(common[0], common[1]);
  }
  if (work) {
    work->full++;
  }
  auto shared_vertex = [&](uint32_t v) {
    return skel_point_on_face<C>(k, sk, v, f) && skel_point_on_face<C>(k, sk, v, g);
  };
  /* each triangle's edges against the other. Whether an edge is a border is asked by shared_edge, only if it matters */
  for (int i = 0; i < 3; i++) {
    if (bad_contact<C>(sk, tf[size_t(i)], tf[size_t((i + 1) % 3)], true, tg, shared_vertex, shared_edge)) {
      return true;
    }
  }
  for (int i = 0; i < 3; i++) {
    if (bad_contact<C>(sk, tg[size_t(i)], tg[size_t((i + 1) % 3)], true, tf, shared_vertex, shared_edge)) {
      return true;
    }
  }
  return false;
}

} // namespace ubertopo::topo::vdetail
