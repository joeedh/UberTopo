#pragma once

/** \file
 * A quick test that two triangles have nothing in common but the corner or the
 * edge they share, in plain doubles. Not a public API.
 *
 * It only ever answers "apart", and that answer is certain: a plane or a line
 * separates the two, and every sign that this rests on is larger than its
 * rounding error can be. If the quick test cannot separate the triangles, the caller
 * must run the exact test (triangle_pair.h). In a mesh without crossings it settles
 * nearly every pair of neighbours, at a small part of the exact test's cost. */

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "ubertopo/ident/ref.h"

namespace ubertopo::topo::vdetail {

/** A triangle as the quick test takes it. The corners are doubles without
 * rounding, as every coordinate type converts exactly. */
struct QuickTri {
  double p[3][3];
  double n[3];    /* (p1 - p0) x (p2 - p0) */
  double size[3]; /* the sums of the sizes of n's terms, for its error */
  uint32_t v[3];  /* the corners' vertices */
  uint32_t side[3]; /* the edge from corner i to the next, or NONE if that side is inside the face */

  void set_normal()
  {
    double a[3], b[3];
    for (int i = 0; i < 3; i++) {
      a[i] = p[1][i] - p[0][i];
      b[i] = p[2][i] - p[0][i];
    }
    for (int i = 0; i < 3; i++) {
      const int j = (i + 1) % 3, k = (i + 2) % 3;
      const double l = a[j] * b[k], r = a[k] * b[j];
      n[i] = l - r;
      size[i] = std::fabs(l) + std::fabs(r);
    }
  }
  bool has(uint32_t vert) const
  {
    return vert == v[0] || vert == v[1] || vert == v[2];
  }
};

/** More than the error of the sums below, relative to the sum of their terms'
 * sizes: no term has more than 8 roundings of 2^-53, and the sizes are computed
 * with as few. Vertices are 0 or between 2^-150 and 2^200 in size
 * (CoordTraits::to_input), so no product here overflows or gets lost. */
inline constexpr double kQuickError = 16 * 0x1p-53;

inline int certain_sign(double sum, double size)
{
  const double e = kQuickError * size;
  return sum > e ? 1 : sum < -e ? -1 : 0;
}

/** All corners of @p b that @p a doesn't have are on one side of a's plane. */
inline bool beside_plane(const QuickTri &a, const QuickTri &b)
{
  int side = 0;
  for (int i = 0; i < 3; i++) {
    if (a.has(b.v[i])) {
      continue;
    }
    double sum = 0, size = 0;
    for (int x = 0; x < 3; x++) {
      const double d = b.p[i][x] - a.p[0][x];
      sum += a.n[x] * d;
      size += a.size[x] * std::fabs(d);
    }
    const int s = certain_sign(sum, size);
    if (s == 0 || s == -side) {
      return false;
    }
    side = s;
  }
  return side != 0;
}

/** For two triangles that share at most one corner: a plane between them, across
 * the direction from the one to the other. Any direction would do, as only the
 * signs count. If they share a corner, the plane goes through it. */
inline bool plane_between(const QuickTri &a, const QuickTri &b)
{
  int at_a = -1, at_b = -1, shared = 0;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      if (a.v[i] == b.v[j]) {
        at_a = i;
        at_b = j;
        shared++;
      }
    }
  }
  if (shared > 1) {
    return false;
  }
  const double *o = a.p[shared ? at_a : 0];
  double n[3] = {0, 0, 0};
  for (int t = 0; t < 2; t++) {
    const QuickTri &x = t ? b : a;
    for (int i = 0; i < 3; i++) {
      double d[3], len = 1;
      for (int c = 0; c < 3; c++) {
        d[c] = x.p[i][c] - o[c];
      }
      if (shared) {
        if (i == (t ? at_b : at_a)) {
          continue;
        }
        len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]); /* so that both sides count the same */
      }
      for (int c = 0; c < 3; c++) {
        n[c] += (t ? d[c] : -d[c]) / len;
      }
    }
  }
  double top = shared ? 0 : -INFINITY, low = shared ? 0 : INFINITY; /* of a, and of b, along n */
  for (int t = 0; t < 2; t++) {
    const QuickTri &x = t ? b : a;
    for (int i = 0; i < 3; i++) {
      if (shared && i == (t ? at_b : at_a)) {
        continue;
      }
      double sum = 0, size = 0;
      for (int c = 0; c < 3; c++) {
        const double l = n[c] * (x.p[i][c] - o[c]);
        sum += l;
        size += std::fabs(l);
      }
      if (shared) {
        if (certain_sign(sum, size) != (t ? 1 : -1)) {
          return false;
        }
      }
      else if (t) {
        low = std::min(low, sum - kQuickError * size);
      }
      else {
        top = std::max(top, sum + kQuickError * size);
      }
    }
  }
  return shared || top < low;
}

/** Seen along @p axis, a line through an edge of @p a separates the two: every
 * corner of @p b that isn't an end of the edge is beyond it. This settles
 * triangles in one plane that share an edge. */
inline bool line_between(const QuickTri &a, const QuickTri &b, int axis)
{
  const int side = certain_sign(a.n[axis], a.size[axis]);
  if (side == 0) {
    return false;
  }
  const int x = (axis + 1) % 3, y = (axis + 2) % 3;
  for (int i = 0; i < 3; i++) {
    const int j = (i + 1) % 3;
    const double ux = a.p[j][x] - a.p[i][x], uy = a.p[j][y] - a.p[i][y];
    int beyond = 0, others = 0;
    for (int h = 0; h < 3; h++) {
      if (b.v[h] == a.v[i] || b.v[h] == a.v[j]) {
        continue;
      }
      others++;
      const double l = ux * (b.p[h][y] - a.p[i][y]), r = uy * (b.p[h][x] - a.p[i][x]);
      beyond += certain_sign(l - r, std::fabs(l) + std::fabs(r)) == -side;
    }
    if (others && beyond == others) {
      return true;
    }
  }
  return false;
}

inline int widest_axis(const QuickTri &t)
{
  const double a = std::fabs(t.n[0]), b = std::fabs(t.n[1]), c = std::fabs(t.n[2]);
  return a >= b && a >= c ? 0 : b >= c ? 1 : 2;
}

/** True: @p a and @p b, of different faces, have nothing in common but a corner, or an edge that both faces have. False
 * says nothing. */
inline bool surely_apart(const QuickTri &a, const QuickTri &b)
{
  if (!beside_plane(a, b) && !beside_plane(b, a) && !plane_between(a, b)) {
    const int axis = widest_axis(a);
    if (!line_between(a, b, axis) && !line_between(b, a, axis)) {
      return false;
    }
  }
  /* with two corners in common they meet along a segment, which has to be an edge of both */
  int in_a[3], in_b[3], n = 0;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      if (n < 3 && a.v[i] == b.v[j]) {
        in_a[n] = i;
        in_b[n++] = j;
      }
    }
  }
  if (n < 2) {
    return true;
  }
  const auto side = [](const QuickTri &t, int i, int j) { return t.side[(i + 1) % 3 == j ? i : j]; };
  const uint32_t e = side(a, in_a[0], in_a[1]);
  return n == 2 && e != ident::NONE && e == side(b, in_b[0], in_b[1]);
}

} // namespace ubertopo::topo::vdetail
