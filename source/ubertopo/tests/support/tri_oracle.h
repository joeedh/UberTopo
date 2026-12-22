#pragma once

/* Exact oracles for geom/tri_distance.h and geom/tri_meet.h (test-only).
 *
 *  - Squared distances between disjoint triangles with double corners, as
 *    rationals of BigInt (support/bigint_oracle.h): every double is an
 *    integer times 2^-K for one K. The closest pair of two disjoint
 *    triangles is a vertex-vertex, vertex-edge, vertex-face or edge-edge
 *    pair; each is counted only where its closest points lie inside both
 *    features, so every candidate is a real distance and the least is the
 *    distance.
 *  - Whether two triangles with small integer corners meet, by separating
 *    axes: they are disjoint iff the origin lies outside K, the hull of the
 *    differences a_i - b_j, iff some v has v.w > 0 for all nine w. The
 *    direction to K's nearest point is a point of K's (vertex), a double
 *    cross product of differences (edge) or a cross product (facet), so
 *    those candidates suffice. Exact in int64 for |coordinates| <= 64. */

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "bigint_oracle.h"

namespace ubertopo::test {

using litestl::test::BigInt;
using D3a = std::array<double, 3>;

/** n / d, d > 0. */
struct Rat {
  BigInt n, d;
};
inline bool rat_less(const Rat &a, const Rat &b)
{
  return (a.n * b.d).cmp(b.n * a.d) < 0;
}

struct ExactTris {
  int k = 0; /* every input is an integer times 2^-k */
  using B3 = std::array<BigInt, 3>;
  B3 a[3], b[3];

  static B3 sub(const B3 &x, const B3 &y)
  {
    return {x[0] - y[0], x[1] - y[1], x[2] - y[2]};
  }
  static BigInt dot(const B3 &x, const B3 &y)
  {
    return x[0] * y[0] + x[1] * y[1] + x[2] * y[2];
  }
  static B3 cross(const B3 &x, const B3 &y)
  {
    return {x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
  }

  /** @p extra: more doubles that must be integers at the same scale. */
  ExactTris(const D3a ta[3], const D3a tb[3], const std::vector<double> &extra = {})
  {
    int ue = 0;
    bool any = false;
    const auto see = [&](double v) {
      if (v != 0) {
        const int e = BigInt::unit_exponent(v);
        ue = any ? std::min(ue, e) : e;
        any = true;
      }
    };
    for (int i = 0; i < 3; i++) {
      for (int c = 0; c < 3; c++) {
        see(ta[i][c]);
        see(tb[i][c]);
      }
    }
    for (double v : extra) {
      see(v);
    }
    k = any ? -ue : 0;
    for (int i = 0; i < 3; i++) {
      for (int c = 0; c < 3; c++) {
        a[i][c] = BigInt::from_double_scaled(ta[i][c], k);
        b[i][c] = BigInt::from_double_scaled(tb[i][c], k);
      }
    }
  }
  BigInt scaled(double v) const
  {
    return BigInt::from_double_scaled(v, k);
  }

  /** The squared distance (scaled by 2^2k) of two disjoint triangles. */
  Rat dist2() const
  {
    Rat best{BigInt::from_i64(-1), BigInt::from_i64(1)};
    const auto take = [&](const BigInt &n, const BigInt &d) {
      if (best.n.sign() < 0 || rat_less({n, d}, best)) {
        best = {n, d};
      }
    };
    const B3 *t[2] = {a, b};
    for (int w = 0; w < 2; w++) {
      const B3 *s = t[w], *o = t[1 - w];
      for (int i = 0; i < 3; i++) {
        const B3 &p = s[i];
        for (int j = 0; j < 3; j++) {
          const B3 d = sub(p, o[j]);
          take(dot(d, d), BigInt::from_i64(1));
          /* vertex-edge */
          const B3 e = sub(o[(j + 1) % 3], o[j]);
          const BigInt ee = dot(e, e), pe = dot(d, e);
          if (ee.sign() > 0 && pe.sign() > 0 && pe.cmp(ee) < 0) {
            take(dot(d, d) * ee - pe * pe, ee);
          }
        }
        /* vertex-face */
        const B3 n = cross(sub(o[1], o[0]), sub(o[2], o[0]));
        const BigInt nn = dot(n, n);
        if (nn.sign() > 0) {
          int pos = 0, neg = 0;
          for (int j = 0; j < 3; j++) {
            const int sg = dot(cross(sub(o[(j + 1) % 3], o[j]), sub(p, o[j])), n).sign();
            pos += sg > 0;
            neg += sg < 0;
          }
          if (pos == 0 || neg == 0) {
            const BigInt h = dot(sub(p, o[0]), n);
            take(h * h, nn);
          }
        }
      }
    }
    /* edge-edge, closest points inside both */
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < 3; j++) {
        const B3 d1 = sub(a[(i + 1) % 3], a[i]), d2 = sub(b[(j + 1) % 3], b[j]);
        const B3 n = cross(d1, d2);
        const BigInt nn = dot(n, n);
        if (nn.sign() == 0) {
          continue;
        }
        const B3 w = sub(b[j], a[i]);
        const BigInt s = dot(cross(w, d2), n), u = dot(cross(w, d1), n);
        if (s.sign() > 0 && s.cmp(nn) < 0 && u.sign() > 0 && u.cmp(nn) < 0) {
          const BigInt h = dot(w, n);
          take(h * h, nn);
        }
      }
    }
    return best;
  }
};

/** lo^2 <= dist2 <= hi^2, with lo and hi integers at the same scale. */
inline bool in_interval(const ExactTris &x, const Rat &d2, double lo, double hi)
{
  const BigInt l = x.scaled(lo), h = x.scaled(hi);
  return (l * l * d2.d).cmp(d2.n) <= 0 && d2.n.cmp(h * h * d2.d) <= 0;
}

/** Do triangles with small integer corners meet? (separating axes) */
inline bool int_tris_meet(const std::array<int64_t, 3> a[3], const std::array<int64_t, 3> b[3])
{
  using I3 = std::array<int64_t, 3>;
  const auto sub = [](const I3 &x, const I3 &y) { return I3{x[0] - y[0], x[1] - y[1], x[2] - y[2]}; };
  const auto cross = [](const I3 &x, const I3 &y) {
    return I3{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
  };
  std::vector<I3> w;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      w.push_back(sub(a[i], b[j]));
    }
  }
  const auto separates = [&](const I3 &v) {
    for (const I3 &p : w) {
      if (v[0] * p[0] + v[1] * p[1] + v[2] * p[2] <= 0) {
        return false;
      }
    }
    return true;
  };
  std::vector<I3> d = w;
  for (size_t i = 0; i < w.size(); i++) {
    for (size_t j = i + 1; j < w.size(); j++) {
      d.push_back(sub(w[j], w[i]));
    }
  }
  for (const I3 &v : d) {
    if (separates(v)) {
      return false;
    }
  }
  std::vector<I3> c;
  for (size_t i = 0; i < d.size(); i++) {
    for (size_t j = i + 1; j < d.size(); j++) {
      const I3 v = cross(d[i], d[j]);
      if (v[0] || v[1] || v[2]) {
        if (separates(v) || separates({-v[0], -v[1], -v[2]})) {
          return false;
        }
        c.push_back(v);
      }
    }
  }
  for (const I3 &v : c) {
    for (const I3 &e : d) {
      const I3 x = cross(v, e);
      if (separates(x) || separates({-x[0], -x[1], -x[2]})) {
        return false;
      }
    }
  }
  return true;
}

} // namespace ubertopo::test
