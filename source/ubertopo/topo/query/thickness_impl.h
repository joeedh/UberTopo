#pragma once

/* thickness() and thickness_at() (thickness.h): the samples, the fit test,
 * the brackets, refinement and the largest ball. Included by thickness.cc
 * only, which instantiates it.
 *
 * Everything here is in the complex's own frame (tile-local metres), over
 * its face BVH filtered to the solid's boundary (sides::BvhSide). */

#include <algorithm>
#include <cmath>
#include <numbers>

#include "litestl/util/task.h"
#include "litestl/util/vector.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/tri_distance.h"
#include "ubertopo/topo/query/nearest.h"
#include "ubertopo/topo/query/sides.h"
#include "ubertopo/topo/query/thickness.h"

namespace ubertopo::topo {

namespace thickness_detail {

using litestl::math::double3;
using sides::Tri;
inline constexpr double kU = 0x1p-53;

inline double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline double3 cross(const double3 &a, const double3 &b)
{
  return double3(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
}
inline double norm(const double3 &a)
{
  return std::sqrt(dot(a, a));
}
inline double inf_norm(const double3 &a)
{
  return std::max({std::fabs(a[0]), std::fabs(a[1]), std::fabs(a[2])});
}

/** A boundary triangle of the solid. */
struct BTri {
  double3 p[3];
  double3 n;          /* unit inward normal, as computed */
  double eps_n = 0;   /* a bound on |n - n*|, n* the exact one */
  double area = 0;
  double longest = 0; /* the longest edge */
  uint32_t side = 0, tri = 0;
  bool sampled = false;
  int level = 0;
};

/** The inward normal of corners @p p of a triangle of side @p side, wound as
 * T(f) (toward side 0), and a bound on its error. */
inline void inward_normal(const double3 p[3], uint32_t side, double3 &n, double &eps_n, double &area)
{
  const double3 ab = p[1] - p[0], ac = p[2] - p[0];
  const double3 cr = cross(ab, ac);
  const double len = norm(cr);
  area = len / 2;
  if (!(len > 0) || !std::isfinite(len)) {
    n = double3(0, 0, 0);
    eps_n = INFINITY;
    return;
  }
  /* the solid is on side side % 2; T(f)'s normal points to side 0 */
  const double s = side % 2 == 0 ? 1 / len : -1 / len;
  n = cr * s;
  /* each component of ab x ac is within 4u |ab| |ac| of the exact one (the
   * differences and the products); normalising adds a few u. So |n - n*| is
   * within about 14u times the shape factor |ab| |ac| / |ab x ac| */
  eps_n = 32 * kU * (norm(ab) * norm(ac) / len) + 8 * kU;
}

/** A sample site. */
struct Site {
  double3 p;
  uint32_t t = 0; /* its BTri */
};

/** The contact that limits a ball: the nearest triangle found inside it. */
struct Contact {
  bool has = false;
  double3 q;
  double3 c; /* the ball's centre it was found from */
  uint32_t side = 0;
  double3 corner[3];
  double d = INFINITY, hi = INFINITY;
};

/** One sample's value, in the own frame (radii). */
struct Eval {
  double lo = 0, hi = INFINITY;
  bool wall = true, converged = true;
  double angle = 180;
  Contact contact;
};

struct Ctx {
  ThicknessOptions opt;
  double r_max = INFINITY;   /* half the least extent of the solid's box */
  double cos_corner = -0.5;  /* cos(corner_angle) */
};

/** A boundary triangle from its corners (in metres) and its side. */
inline BTri make_btri(const double3 p[3], uint32_t side, uint32_t tri)
{
  BTri b;
  for (int c = 0; c < 3; c++) {
    b.p[c] = p[c];
  }
  inward_normal(b.p, side, b.n, b.eps_n, b.area);
  b.longest = std::max({norm(b.p[1] - b.p[0]), norm(b.p[2] - b.p[1]), norm(b.p[0] - b.p[2])});
  b.side = side;
  b.tri = tri;
  return b;
}

/** The absolute slack of the fit test at radius @p r about sample @p p of
 * @p bt: 2^-42 of the local magnitude (p's coordinates, its triangle's size
 * and the ball's). It covers the error of measuring a distance from c, which
 * is relative to that distance (below 2^-44 of it). */
inline double eta_of(const BTri &bt, const double3 &p, double r)
{
  return 0x1p-42 * (inf_norm(p) + bt.longest + 2 * r);
}

/** How far c = p + r n can be from c* = p* + r n*, p* the exact sample point
 * on the triangle and n* its exact normal: the normal's error, p's own and
 * the rounding of c. */
inline double eps_c(const BTri &bt, const double3 &p, double r)
{
  const double mag = std::max({inf_norm(bt.p[0]), inf_norm(bt.p[1] - bt.p[0]), inf_norm(bt.p[2] - bt.p[0])});
  return (r * bt.eps_n + 16 * kU * (mag + inf_norm(p) + r)) * (1 + 8 * kU);
}

struct FitResult {
  bool fits = false;
  bool fails = false; /* certifiably */
  double lo = 0;      /* when it fits: a ball of this radius about c* fits */
  Contact contact;
};

/** A lower bound on the distance from @p x to the plane of @p t, with an
 * error relative to that distance: orient3d's value (relative error 2^-45)
 * over an upper bound on |ab x ac|. 0 for a degenerate triangle. */
inline double plane_below(const Tri &t, const double3 &x)
{
  const double3 ab = t.p[1] - t.p[0], ac = t.p[2] - t.p[0];
  const double len = norm(cross(ab, ac));
  const double up = len * (1 + 8 * kU) + 16 * kU * norm(ab) * norm(ac);
  if (!(up > 0)) {
    return 0;
  }
  const double v = std::fabs(geom::vol3_value_ext<double>(t.p[0], t.p[1], t.p[2], x));
  return v * (1 - geom::vol3_value_rel) / up * (1 - 4 * kU);
}

/** The fit test for radius @p r at sample @p p of @p bt (see thickness.h).
 * A triangle counts by the larger of its point-triangle bound and its plane's
 * distance from c. The plane's bound has an error relative to the distance,
 * so p's own triangle, its coplanar neighbours and nearly coplanar ones of
 * any size clear a ball whose exact centre is r above p's plane. */
template <typename Side> FitResult fit(const Side &side, const BTri &bt, const double3 &p, double r)
{
  const double ec = eps_c(bt, p, r);
  const double need = r - eta_of(bt, p, r) - ec;
  const double3 c = p + bt.n * r;
  FitResult out;
  const auto cutoff = [&]() { return out.contact.has ? std::min(need, out.contact.d) : need; };
  const auto lower = [&](const spatial::Box &b) { return nearest_detail::point_box_below(c, b); };
  best_first(side.src, lower, cutoff, [&](const spatial::NearItem &leaf, double) {
    side.tris(leaf, [&](const Tri &t) {
      if (nearest_detail::point_box_below(c, t.box()) > cutoff()) {
        return; /* no nearer than its box */
      }
      const geom::ClosestPair cp = geom::point_triangle(c, t.p[0], t.p[1], t.p[2]);
      if (cp.lo >= need || plane_below(t, c) >= need) {
        return;
      }
      if (cp.d < out.contact.d) {
        out.contact.has = true;
        out.contact.q = cp.q;
        out.contact.c = c;
        out.contact.d = cp.d;
        out.contact.hi = cp.hi;
        out.contact.side = t.side;
        for (int i = 0; i < 3; i++) {
          out.contact.corner[i] = t.p[i];
        }
      }
    });
    return true;
  });
  out.fits = !out.contact.has;
  /* every triangle is need from c, so need - ec from c* */
  out.lo = out.fits ? std::max(0.0, need - ec) : 0;
  out.fails = out.contact.has && out.contact.hi + ec < r;
  return out;
}

/** The separation angle of @p ct, seen from the sample @p p: the cosine of
 * angle pcq. */
inline double separation_cos(const double3 &p, const Contact &ct)
{
  const double3 a = p - ct.c, b = ct.q - ct.c;
  const double la = norm(a), lb = norm(b);
  if (!(la > 0) || !(lb > 0)) {
    return -1;
  }
  return std::clamp(dot(a, b) / (la * lb), -1.0, 1.0);
}

/** The rolling ball at sample @p p of @p bt: shrinking balls, then
 * bisection (see thickness.h). */
template <typename Side> Eval ball(const Side &side, const Ctx &cx, const BTri &bt, const double3 &p)
{
  const ThicknessOptions &opt = cx.opt;
  Eval ev;
  double lo = 0, hi = cx.r_max, ub = cx.r_max;
  int steps = 0;
  double guess = 0;
  bool has_guess = false;
  double r = cx.r_max;
  /* a radius whose ball failed, but not certifiably: the next probe goes a
   * little above it, to certify high there */
  double above = -1;
  while (steps < opt.max_steps) {
    const FitResult f = fit(side, bt, p, r);
    steps++;
    if (f.fits) {
      lo = std::max(lo, f.lo);
      break;
    }
    ub = std::min(ub, r);
    if (f.fails && r <= hi) {
      hi = r;
      ev.contact = f.contact;
    }
    else if (!f.fails) {
      above = r * (1 + opt.rel_width / 4) + eta_of(bt, p, r) + 2 * eps_c(bt, p, r);
    }
    /* Ma et al.: the ball through p and q with its centre on the normal */
    const double3 d = f.contact.q - p;
    const double den = 2 * dot(d, bt.n);
    const double rn = dot(d, d) / den;
    if (!(den > 0) || !(rn > 0) || !(rn < r) || !std::isfinite(rn)) {
      break;
    }
    if (rn > r * (1 - opt.rel_width / 2)) {
      guess = rn;
      has_guess = true;
      break;
    }
    r = rn;
    above = -1;
  }
  while (steps < opt.max_steps && !(hi - lo <= opt.rel_width * hi)) {
    double m;
    const bool up = above > 0 && above > lo && above < hi && ub - lo <= opt.rel_width / 2 * ub;
    if (up) {
      m = above;
      above = -1;
    }
    else if (has_guess && guess > lo && guess < ub) {
      m = std::max(lo, guess * (1 - opt.rel_width / 4));
      has_guess = false;
    }
    else {
      m = 0.5 * (lo + ub);
    }
    if (!(m > lo && m < hi)) {
      break;
    }
    const FitResult f = fit(side, bt, p, m);
    steps++;
    if (f.fits) {
      lo = std::max(lo, f.lo);
      if (!(lo < ub)) {
        ub = hi;
      }
    }
    else if (f.fails) {
      hi = m;
      ub = std::min(ub, m);
      ev.contact = f.contact;
    }
    else {
      ub = std::min(ub, m);
      above = m * (1 + opt.rel_width / 4) + eta_of(bt, p, m) + 2 * eps_c(bt, p, m);
    }
    if (ub - lo <= 0x1p-40 * ub && !(above > lo && above < hi)) {
      break; /* Only an uncertain band at the error level remains; nothing above is left to certify. */
    }
  }
  ev.lo = lo;
  ev.hi = hi;
  ev.converged = hi - lo <= opt.rel_width * hi;
  if (!ev.contact.has) {
    /* no failing ball: the contact just past the bracket */
    const FitResult f = fit(side, bt, p, std::min(hi, cx.r_max) * (1 + opt.rel_width) + eta_of(bt, p, hi));
    ev.contact = f.contact;
  }
  if (ev.contact.has) {
    const double cs = separation_cos(p, ev.contact);
    ev.angle = std::acos(cs) * 180 / std::numbers::pi;
    ev.wall = cs < cx.cos_corner;
  }
  return ev;
}

/** The ray from @p p along the inward normal to the first boundary triangle
 * beyond p's tangent plane. */
template <typename Side> Eval ray(const Side &side, const Ctx &cx, const BTri &bt, const double3 &p)
{
  Eval ev;
  const double3 d = bt.n;
  const double tmin = 0x1p-30 * (inf_norm(p) + cx.r_max);
  double best = INFINITY;
  const auto lower = [&](const spatial::Box &b) {
    /* the slab entry of the ray into the box, rounded down */
    double t0 = 0, t1 = INFINITY;
    for (int i = 0; i < 3; i++) {
      if (d[i] == 0) {
        if (p[i] < b.lo[i] || p[i] > b.hi[i]) {
          return double(INFINITY);
        }
        continue;
      }
      double a = (b.lo[i] - p[i]) / d[i], c = (b.hi[i] - p[i]) / d[i];
      if (a > c) {
        std::swap(a, c);
      }
      t0 = std::max(t0, a);
      t1 = std::min(t1, c);
    }
    const double slack = 0x1p-40 * (inf_norm(p) + t1 + 1e-300);
    return t0 - slack <= t1 + slack ? std::max(0.0, t0 * (1 - 0x1p-40) - slack) : double(INFINITY);
  };
  const auto cutoff = [&]() { return best; };
  best_first(side.src, lower, cutoff, [&](const spatial::NearItem &leaf, double) {
    side.tris(leaf, [&](const Tri &t) {
      const double3 e1 = t.p[1] - t.p[0], e2 = t.p[2] - t.p[0];
      const double3 pv = cross(d, e2);
      const double det = dot(e1, pv);
      if (!(std::fabs(det) > 0)) {
        return;
      }
      const double3 tv = p - t.p[0];
      /* a little past the edges, so that a ray through a shared edge can't
       * pass between its two triangles; the nearest hit wins anyway */
      constexpr double kEdge = 0x1p-30;
      const double uu = dot(tv, pv) / det;
      if (uu < -kEdge || uu > 1 + kEdge) {
        return;
      }
      const double3 qv = cross(tv, e1);
      const double vv = dot(d, qv) / det;
      if (vv < -kEdge || uu + vv > 1 + kEdge) {
        return;
      }
      const double tt = dot(e2, qv) / det;
      if (tt > tmin && tt < best) {
        best = tt;
        ev.contact.has = true;
        ev.contact.q = p + d * tt;
        ev.contact.c = p + d * (tt / 2);
        ev.contact.side = t.side;
        for (int i = 0; i < 3; i++) {
          ev.contact.corner[i] = t.p[i];
        }
      }
    });
    return true;
  });
  if (!ev.contact.has) {
    /* a miss (an open set can't give one): no value, so neither a wall
     * nor counted in the minimum */
    ev.lo = 0;
    ev.hi = INFINITY;
    ev.converged = false;
    ev.wall = false;
    return ev;
  }
  /* radii, as for the ball */
  ev.lo = ev.hi = best / 2;
  double3 nq;
  double e = 0, a = 0;
  inward_normal(ev.contact.corner, ev.contact.side, nq, e, a);
  const double cs = std::clamp(dot(bt.n, nq), -1.0, 1.0);
  ev.angle = std::acos(cs) * 180 / std::numbers::pi;
  ev.wall = cs < cx.cos_corner;
  return ev;
}

template <typename Side> Eval evaluate(const Side &side, const Ctx &cx, const BTri &bt, const double3 &p)
{
  return cx.opt.method == ThicknessMethod::Ray ? ray(side, cx, bt, p) : ball(side, cx, bt, p);
}

/** How far apart neighbouring samples of @p bt are at spacing @p s, about:
 * the lattice's spacing in the plane (sites_of), or the triangle's size if
 * it is smaller. */
inline double step_of(const BTri &bt, double s)
{
  return std::min(1.4 * s, bt.longest);
}

/** The samples of @p bt at spacing @p s (see thickness.h), appended to
 * @p out with triangle index @p t: the points inside it of a square lattice
 * in the plane of the two axes other than its normal's dominant one, at
 * spacing s sqrt(|n_dom|), so about area / s^2 of them; its centroid if there
 * are none. The lattice is anchored at the frame's origin, so the triangles
 * of one face share it and the count follows the face's area, not its
 * triangles'. */
inline void sites_of(const BTri &bt, uint32_t t, double s, double h, litestl::util::Vector<Site> &out)
{
  /* the heights over each edge: edge i is opposite corner i */
  double ht[3];
  for (int i = 0; i < 3; i++) {
    const double len = norm(bt.p[(i + 2) % 3] - bt.p[(i + 1) % 3]);
    ht[i] = len > 0 ? 2 * bt.area / len : 0;
  }
  const auto add = [&](double l[3]) {
    for (int i = 0; i < 3; i++) {
      const double want = ht[i] > 0 ? std::min(1.0 / 3, 2e-6 * h / ht[i]) : 1.0 / 3;
      if (l[i] * ht[i] < 1e-6 * h && l[i] < want) {
        /* along the height, to 2 10^-6 h from that edge, taking the move
         * from the other two in proportion */
        const double rest = l[(i + 1) % 3] + l[(i + 2) % 3];
        const double k = rest > 0 ? (1 - want) / rest : 0;
        l[(i + 1) % 3] = rest > 0 ? l[(i + 1) % 3] * k : (1 - want) / 2;
        l[(i + 2) % 3] = rest > 0 ? l[(i + 2) % 3] * k : (1 - want) / 2;
        l[i] = want;
      }
    }
    Site st;
    st.p = bt.p[0] + (bt.p[1] - bt.p[0]) * l[1] + (bt.p[2] - bt.p[0]) * l[2];
    st.t = t;
    out.append(st);
  };
  int ax = 0;
  for (int i = 1; i < 3; i++) {
    if (std::fabs(bt.n[i]) > std::fabs(bt.n[ax])) {
      ax = i;
    }
  }
  const int u = (ax + 1) % 3, w = (ax + 2) % 3;
  const double sigma = s * std::sqrt(std::fabs(bt.n[ax]));
  const double x0 = bt.p[0][u], y0 = bt.p[0][w];
  const double ex1 = bt.p[1][u] - x0, ey1 = bt.p[1][w] - y0, ex2 = bt.p[2][u] - x0, ey2 = bt.p[2][w] - y0;
  const double det = ex1 * ey2 - ey1 * ex2;
  const size_t before = out.size();
  if (std::fabs(det) > 0 && sigma > 0) {
    double lo[2] = {INFINITY, INFINITY}, hi[2] = {-INFINITY, -INFINITY};
    for (int c = 0; c < 3; c++) {
      lo[0] = std::min(lo[0], bt.p[c][u]);
      hi[0] = std::max(hi[0], bt.p[c][u]);
      lo[1] = std::min(lo[1], bt.p[c][w]);
      hi[1] = std::max(hi[1], bt.p[c][w]);
    }
    const double i0 = std::ceil(lo[0] / sigma - 0.5), i1 = std::floor(hi[0] / sigma - 0.5);
    const double j0 = std::ceil(lo[1] / sigma - 0.5), j1 = std::floor(hi[1] / sigma - 0.5);
    /* a lattice this fine on one triangle: its centroid only (a guard) */
    if (i1 >= i0 && j1 >= j0 && (i1 - i0 + 1) * (j1 - j0 + 1) <= double(1 << 22)) {
      for (double i = i0; i <= i1; i++) {
        for (double j = j0; j <= j1; j++) {
          const double dx = (i + 0.5) * sigma - x0, dy = (j + 0.5) * sigma - y0;
          double l[3];
          l[1] = (dx * ey2 - dy * ex2) / det;
          l[2] = (ex1 * dy - ey1 * dx) / det;
          l[0] = 1 - l[1] - l[2];
          if (l[0] > 0 && l[1] > 0 && l[2] > 0) {
            add(l);
          }
        }
      }
    }
  }
  if (out.size() == before) {
    double l[3] = {1.0 / 3, 1.0 / 3, 1.0 / 3};
    add(l);
  }
}

/** Spacing at refinement level @p level. */
inline double spacing_at(double h, int level)
{
  return std::ldexp(h, -level);
}

/** The edge-neighbours of the sampled triangles (CSR): triangles sharing
 * both corners of an edge, exactly, as T(f) conforms along edges. */
inline void neighbours(const litestl::util::Vector<BTri> &bt, litestl::util::Vector<uint32_t> &start,
                       litestl::util::Vector<uint32_t> &list)
{
  struct Key {
    double a[3], b[3];
    uint32_t t;
  };
  const auto less3 = [](const double *x, const double *y) {
    return x[0] < y[0] || (x[0] == y[0] && (x[1] < y[1] || (x[1] == y[1] && x[2] < y[2])));
  };
  const auto eq3 = [](const double *x, const double *y) { return x[0] == y[0] && x[1] == y[1] && x[2] == y[2]; };
  litestl::util::Vector<Key> keys;
  for (uint32_t t = 0; t < uint32_t(bt.size()); t++) {
    if (!bt[int(t)].sampled) {
      continue;
    }
    for (int i = 0; i < 3; i++) {
      Key k;
      const double3 &x = bt[int(t)].p[i], &y = bt[int(t)].p[(i + 1) % 3];
      const double xs[3] = {x[0], x[1], x[2]}, ys[3] = {y[0], y[1], y[2]};
      const bool sw = less3(ys, xs);
      for (int c = 0; c < 3; c++) {
        k.a[c] = sw ? ys[c] : xs[c];
        k.b[c] = sw ? xs[c] : ys[c];
      }
      k.t = t;
      keys.append(k);
    }
  }
  std::sort(keys.begin(), keys.end(), [&](const Key &x, const Key &y) {
    if (!eq3(x.a, y.a)) {
      return less3(x.a, y.a);
    }
    if (!eq3(x.b, y.b)) {
      return less3(x.b, y.b);
    }
    return x.t < y.t;
  });
  litestl::util::Vector<std::pair<uint32_t, uint32_t>> pairs;
  for (int i = 0; i < keys.size();) {
    int j = i + 1;
    while (j < keys.size() && eq3(keys[j].a, keys[i].a) && eq3(keys[j].b, keys[i].b)) {
      j++;
    }
    for (int x = i; x < j; x++) {
      for (int y = i; y < j; y++) {
        if (keys[x].t != keys[y].t) {
          pairs.append({keys[x].t, keys[y].t});
        }
      }
    }
    i = j;
  }
  std::sort(pairs.begin(), pairs.end());
  pairs.resize(size_t(std::unique(pairs.begin(), pairs.end()) - pairs.begin()));
  start.resize(bt.size() + 1);
  std::fill(start.begin(), start.end(), 0u);
  for (const auto &pr : pairs) {
    start[int(pr.first) + 1]++;
  }
  for (int i = 0; i < bt.size(); i++) {
    start[i + 1] += start[i];
  }
  list.resize(pairs.size());
  for (int i = 0; i < pairs.size(); i++) {
    list[i] = pairs[i].second;
  }
}

/** Whether triangle @p t is split (thickness.h, "Refinement"): the largest
 * relative difference between a wall sample of t and a wall sample of t or
 * of a neighbour across an edge within 1.5 times the coarser of their
 * triangles' sample steps (step_of), and in @p straddles whether a bracket of t's holds the target
 * radius @p t_r. Neighbouring samples come closer as spacing halves, so a
 * smooth map stops being split. */
inline double split_score(uint32_t t, const litestl::util::Vector<BTri> &bt, const litestl::util::Vector<uint32_t> &first,
                          const litestl::util::Vector<Site> &sites, const litestl::util::Vector<Eval> &vals,
                          const litestl::util::Vector<uint32_t> &nb_start, const litestl::util::Vector<uint32_t> &nb,
                          double h, bool has_t, double t_r, bool &straddles)
{
  struct Cand {
    uint64_t cell;
    uint32_t i;
    double s;
  };
  const auto step = [&](uint32_t u) { return step_of(bt[int(u)], spacing_at(h, bt[int(u)].level)); };
  double smax = step(t);
  for (uint32_t j = nb_start[int(t)]; j < nb_start[int(t) + 1]; j++) {
    smax = std::max(smax, step(nb[int(j)]));
  }
  const double cell = 1.5 * smax;
  const double3 o = bt[int(t)].p[0];
  const auto cell_of = [&](const double3 &p, int64_t c[3]) {
    for (int a = 0; a < 3; a++) {
      c[a] = int64_t(std::floor((p[a] - o[a]) / cell));
    }
  };
  const auto key = [](const int64_t c[3]) {
    return (uint64_t(c[0] + (1 << 20)) & 0x1fffff) | ((uint64_t(c[1] + (1 << 20)) & 0x1fffff) << 21) |
           ((uint64_t(c[2] + (1 << 20)) & 0x1fffff) << 42);
  };
  litestl::util::Vector<Cand> cands;
  const auto gather = [&](uint32_t u) {
    const double su = step(u);
    for (uint32_t i = first[int(u)]; i < first[int(u) + 1]; i++) {
      if (!vals[int(i)].wall) {
        continue;
      }
      int64_t c[3];
      cell_of(sites[int(i)].p, c);
      cands.append({key(c), i, su});
    }
  };
  gather(t);
  for (uint32_t j = nb_start[int(t)]; j < nb_start[int(t) + 1]; j++) {
    gather(nb[int(j)]);
  }
  std::sort(cands.begin(), cands.end(),
            [](const Cand &a, const Cand &b) { return a.cell < b.cell || (a.cell == b.cell && a.i < b.i); });
  double diff = 0;
  const double st = step(t);
  for (uint32_t i = first[int(t)]; i < first[int(t) + 1]; i++) {
    const Eval &e = vals[int(i)];
    if (!e.wall) {
      continue;
    }
    if (has_t && e.lo < t_r && e.hi >= t_r) {
      straddles = true;
    }
    const double3 &p = sites[int(i)].p;
    int64_t c[3];
    cell_of(p, c);
    for (int dx = -1; dx <= 1; dx++) {
      for (int dy = -1; dy <= 1; dy++) {
        for (int dz = -1; dz <= 1; dz++) {
          const int64_t q[3] = {c[0] + dx, c[1] + dy, c[2] + dz};
          const uint64_t k = key(q);
          const Cand *b0 = cands.data(), *b1 = cands.data() + cands.size();
          const Cand *lo = std::lower_bound(b0, b1, k, [](const Cand &a, uint64_t v) { return a.cell < v; });
          for (const Cand *x = lo; x != b1 && x->cell == k; x++) {
            if (x->i == i) {
              continue;
            }
            const double3 dd = sites[int(x->i)].p - p;
            const double lim = 1.5 * std::max(st, x->s);
            if (dot(dd, dd) > lim * lim) {
              continue;
            }
            const double a = e.lo, b = vals[int(x->i)].lo, m = std::max(a, b);
            if (m > 0) {
              diff = std::max(diff, std::fabs(a - b) / m);
            }
          }
        }
      }
    }
  }
  return diff;
}

/** Evaluates sites @p sites[i] for i in @p todo into @p vals, in parallel
 * chunks written by index. */
template <typename Side>
void evaluate_all(const Side &side, const Ctx &cx, const litestl::util::Vector<BTri> &bt,
                  const litestl::util::Vector<Site> &sites, const litestl::util::Vector<uint32_t> &todo,
                  litestl::util::Vector<Eval> &vals)
{
  litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, int(todo.size())), 16,
                                     [&](int, litestl::util::IndexRange r) {
                                       for (const int k : r) {
                                         const Site &s = sites[int(todo[k])];
                                         vals[int(todo[k])] = evaluate(side, cx, bt[int(s.t)], s.p);
                                       }
                                     });
}

/** The ball at @p c (inside the solid) grown by steps away from the nearest
 * point, each step shorter than the certified distance, so the ball stays in
 * the solid and fits. Returns its certified radius. */
template <typename Side> double grow_ball(const Side &side, double3 &c)
{
  const auto all = [](const Tri &) { return true; };
  NearestPoint np = nearest_in(side, c, INFINITY, all);
  double rho = np.low;
  if (!np.found || !(rho > 0)) {
    return std::max(0.0, rho);
  }
  double step = rho / 2;
  for (int it = 0; it < 96 && step > 1e-4 * rho; it++) {
    const double3 away = c - np.point;
    const double la = norm(away);
    if (!(la > 0)) {
      break;
    }
    const double3 c2 = c + away * (std::min(step, 0.99 * rho) / la);
    const NearestPoint n2 = nearest_in(side, c2, INFINITY, all);
    if (n2.found && n2.low > rho * (1 + 1e-12)) {
      c = c2;
      rho = n2.low;
      np = n2;
      step *= 1.5;
    }
    else {
      step /= 2;
    }
  }
  return rho;
}

} // namespace thickness_detail

template <geom::CoordType C>
Thickness thickness(const SurfaceSet<C> &set, const Placement &place, const ThicknessOptions &opt,
                    const FaceBvh<C> *bvh_in)
{
  namespace d = thickness_detail;
  using d::double3;
  Thickness out;
  if (!set.ok()) {
    out.refused = set.status;
    return out;
  }
  if (!set.closed) {
    out.status = ThicknessStatus::NotSolid;
    return out;
  }
  const PlacementScale sc = placement_scale(place);
  if (!sc.similarity) {
    out.status = ThicknessStatus::NotSimilar;
    return out;
  }
  for (const uint32_t f : opt.faces) {
    if (!set.has(f)) {
      out.status = ThicknessStatus::BadFaces;
      return out;
    }
  }
  const Complex<C> &k = *set.k;
  FaceBvh<C> own;
  const FaceBvh<C> *bvh = bvh_in;
  if (!bvh || !bvh->current(k)) {
    own.build(k, *set.tess);
    bvh = &own;
  }
  const sides::BvhSide<C> side(set, *bvh);
  d::Ctx cx;
  cx.opt = opt;
  cx.cos_corner = std::cos(opt.corner_angle * std::numbers::pi / 180);
  /* the boundary triangles */
  litestl::util::Vector<d::BTri> bt;
  litestl::util::Vector<uint8_t> want;
  if (!opt.faces.empty()) {
    want.resize(k.faces.capacity());
    std::fill(want.begin(), want.end(), uint8_t(0));
    for (const uint32_t f : opt.faces) {
      want[int(f)] = 1;
    }
  }
  spatial::Box box;
  double area = 0;
  for (const uint32_t s : set.sides) {
    const TessFace<C> e = set.tess->face(s / 2);
    for (uint32_t t = 0; t < uint32_t(e.tris.size()); t++) {
      double3 q[3];
      for (int c = 0; c < 3; c++) {
        q[c] = to_metres<C>(k, e.pts[e.tris[t][c]]);
        const double x[3] = {q[c][0], q[c][1], q[c][2]};
        box.add(x);
      }
      d::BTri b = d::make_btri(q, s, t);
      b.sampled = (want.isEmpty() || want[int(s / 2)]) && b.area > 0;
      if (b.sampled) {
        area += b.area;
      }
      bt.append(b);
    }
  }
  /* a ball in the solid lies in its box */
  cx.r_max = std::min({box.hi[0] - box.lo[0], box.hi[1] - box.lo[1], box.hi[2] - box.lo[2]}) / 2 * (1 + 0x1p-40);
  const double scale = sc.lo; /* lengths in the own frame times this; sc.hi for upper bounds */
  out.status = ThicknessStatus::Ok;
  out.gap_known = set.gaps_known;
  out.max_gap = set.max_gap * sc.hi;
  if (!(area > 0)) {
    return out;
  }
  const double h = std::sqrt(area / std::max(1u, opt.target_samples));
  const double min_spacing = opt.min_spacing > 0 ? opt.min_spacing : h / 64;
  const uint32_t max_samples = opt.max_samples > 0 ? opt.max_samples : 4 * std::max(1u, opt.target_samples);
  out.spacing = h * scale;
  int finest = 0;
  litestl::util::Vector<uint32_t> nb_start, nb;
  d::neighbours(bt, nb_start, nb);
  /* round 0 */
  litestl::util::Vector<d::Site> sites;
  litestl::util::Vector<uint32_t> first; /* per triangle: its first site, CSR */
  const auto make_sites = [&](litestl::util::Vector<d::Site> &ss, litestl::util::Vector<uint32_t> &fs) {
    ss.clear();
    fs.resize(bt.size() + 1);
    for (uint32_t t = 0; t < uint32_t(bt.size()); t++) {
      fs[int(t)] = uint32_t(ss.size());
      if (bt[int(t)].sampled) {
        d::sites_of(bt[int(t)], t, d::spacing_at(h, bt[int(t)].level), h, ss);
      }
    }
    fs[bt.size()] = uint32_t(ss.size());
  };
  make_sites(sites, first);
  litestl::util::Vector<d::Eval> vals;
  vals.resize(sites.size());
  {
    litestl::util::Vector<uint32_t> todo;
    for (uint32_t i = 0; i < uint32_t(sites.size()); i++) {
      todo.append(i);
    }
    d::evaluate_all(side, cx, bt, sites, todo, vals);
  }
  const bool has_t = !std::isnan(opt.target);
  /* the target in the own frame, as a radius */
  const double t_r = has_t ? opt.target / scale / 2 : 0;
  for (int round = 1; round <= opt.max_rounds; round++) {
    /* which triangles to split, from this round's values only */
    struct Cand {
      double diff;
      uint32_t t;
    };
    litestl::util::Vector<Cand> cands;
    for (uint32_t t = 0; t < uint32_t(bt.size()); t++) {
      const d::BTri &b = bt[int(t)];
      if (!b.sampled || d::spacing_at(h, b.level + 1) < min_spacing) {
        continue;
      }
      bool straddles = false;
      const double diff = d::split_score(t, bt, first, sites, vals, nb_start, nb, h, has_t, t_r, straddles);
      if (diff > 0.25 || straddles) {
        cands.append({straddles ? 1 + diff : diff, t});
      }
    }
    if (cands.isEmpty()) {
      break;
    }
    std::sort(cands.begin(), cands.end(),
              [](const Cand &a, const Cand &b) { return a.diff > b.diff || (a.diff == b.diff && a.t < b.t); });
    uint32_t total = uint32_t(sites.size());
    litestl::util::Vector<d::Site> tmp;
    litestl::util::Vector<uint8_t> split;
    split.resize(bt.size());
    std::fill(split.begin(), split.end(), uint8_t(0));
    bool any = false;
    for (const Cand &c : cands) {
      d::BTri &b = bt[int(c.t)];
      tmp.clear();
      d::sites_of(b, c.t, d::spacing_at(h, b.level + 1), h, tmp);
      const uint32_t old = first[int(c.t) + 1] - first[int(c.t)];
      if (total - old + uint32_t(tmp.size()) > max_samples) {
        break;
      }
      total = total - old + uint32_t(tmp.size());
      b.level++;
      split[int(c.t)] = 1;
      finest = std::max(finest, b.level);
      any = true;
    }
    if (!any) {
      break;
    }
    out.rounds = round;
    /* the new sites; old values kept for triangles not split */
    litestl::util::Vector<d::Site> ns;
    litestl::util::Vector<uint32_t> nf;
    make_sites(ns, nf);
    litestl::util::Vector<d::Eval> nv;
    nv.resize(ns.size());
    litestl::util::Vector<uint32_t> todo;
    for (uint32_t t = 0; t < uint32_t(bt.size()); t++) {
      const uint32_t n_new = nf[int(t) + 1] - nf[int(t)];
      const bool same = !split[int(t)];
      for (uint32_t i = 0; i < n_new; i++) {
        if (same) {
          nv[int(nf[int(t)] + i)] = vals[int(first[int(t)] + i)];
        }
        else {
          todo.append(nf[int(t)] + i);
        }
      }
    }
    d::evaluate_all(side, cx, bt, ns, todo, nv);
    sites = std::move(ns);
    first = std::move(nf);
    vals = std::move(nv);
  }
  out.finest_spacing = d::spacing_at(h, finest) * scale;
  /* the results, in the placement's frame */
  const auto sample_of = [&](uint32_t i) {
    const d::Site &s = sites[int(i)];
    const d::Eval &e = vals[int(i)];
    const d::BTri &b = bt[int(s.t)];
    ThicknessSample o;
    o.point = place.apply(s.p);
    o.side = b.side;
    o.tri = b.tri;
    o.low = 2 * e.lo * scale * (1 - 4 * d::kU);
    o.high = 2 * e.hi * sc.hi * (1 + 4 * d::kU);
    o.wall = e.wall;
    o.converged = e.converged;
    o.angle = e.angle;
    if (e.contact.has) {
      o.has_opposite = true;
      o.opposite = place.apply(e.contact.q);
      o.opposite_side = e.contact.side;
    }
    return o;
  };
  int imin = -1, imax = -1, iball = -1; /* iball: the largest low of any class */
  litestl::util::Vector<uint8_t> thin;
  if (has_t) {
    thin.resize(k.faces.capacity());
    std::fill(thin.begin(), thin.end(), uint8_t(0));
  }
  for (uint32_t i = 0; i < uint32_t(sites.size()); i++) {
    const d::Eval &e = vals[int(i)];
    out.sample_count++;
    if (!e.converged) {
      out.unconverged++;
    }
    if (iball < 0 || e.lo > vals[iball].lo) {
      iball = int(i);
    }
    if (e.wall) {
      out.walls++;
      if (imax < 0 || e.lo > vals[imax].lo) {
        imax = int(i);
      }
    }
    else {
      out.corners++;
    }
    const bool counts = e.wall || opt.corners_as_zero;
    const double v = e.wall ? e.lo : 0;
    if (counts && (imin < 0 || v < (vals[imin].wall ? vals[imin].lo : 0))) {
      imin = int(i);
    }
    if (has_t && e.wall && 2 * e.lo * scale * (1 - 4 * d::kU) < opt.target) {
      thin[int(bt[int(sites[int(i)].t)].side / 2)] = 1;
    }
    if (opt.keep_samples) {
      out.samples.append(sample_of(i));
    }
  }
  if (imin >= 0) {
    out.has_min = true;
    out.min = sample_of(uint32_t(imin));
    if (!vals[imin].wall) {
      out.min.low = 0; /* corners_as_zero */
    }
  }
  if (imax >= 0) {
    out.has_max = true;
    out.max = sample_of(uint32_t(imax));
  }
  if (iball >= 0 && opt.largest_ball && opt.method == ThicknessMethod::Ball && vals[iball].lo > 0) {
    const d::Site &s = sites[iball];
    double3 c = s.p + bt[int(s.t)].n * vals[iball].lo;
    const double rho = d::grow_ball(side, c);
    if (rho > 0) {
      out.has_ball = true;
      out.ball_centre = place.apply(c);
      out.ball_diameter = 2 * rho * scale * (1 - 4 * d::kU);
    }
  }
  for (uint32_t f = 0; f < uint32_t(thin.size()); f++) {
    if (thin[int(f)]) {
      out.thin_faces.append(f);
    }
  }
  return out;
}

template <geom::CoordType C>
ThicknessAt thickness_at(const SurfaceSet<C> &set, const Placement &place, const litestl::math::double3 &point,
                         uint32_t face, const ThicknessOptions &opt, const FaceBvh<C> *bvh_in)
{
  namespace d = thickness_detail;
  using d::double3;
  ThicknessAt out;
  if (!set.ok()) {
    out.refused = set.status;
    return out;
  }
  if (!set.closed) {
    out.status = ThicknessStatus::NotSolid;
    return out;
  }
  const PlacementScale sc = placement_scale(place);
  if (!sc.similarity) {
    out.status = ThicknessStatus::NotSimilar;
    return out;
  }
  if (!(std::isfinite(point[0]) && std::isfinite(point[1]) && std::isfinite(point[2])) ||
      (face != NONE && !set.has(face))) {
    out.status = ThicknessStatus::BadPoint;
    return out;
  }
  const Complex<C> &k = *set.k;
  FaceBvh<C> own;
  const FaceBvh<C> *bvh = bvh_in;
  if (!bvh || !bvh->current(k)) {
    own.build(k, *set.tess);
    bvh = &own;
  }
  const sides::BvhSide<C> side(set, *bvh);
  /* into the own frame: a similarity M = s Q has inverse M^T / s^2 */
  double s2 = 0;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 3; c++) {
      s2 += place.m[r][c] * place.m[r][c];
    }
  }
  s2 /= 3;
  const double y[3] = {point[0] - place.m[0][3], point[1] - place.m[1][3], point[2] - place.m[2][3]};
  double3 x;
  for (int c = 0; c < 3; c++) {
    x[c] = (place.m[0][c] * y[0] + place.m[1][c] * y[1] + place.m[2][c] * y[2]) / s2;
  }
  const NearestPoint np =
      nearest_in(side, x, INFINITY, [&](const sides::Tri &t) { return face == NONE || t.face() == face; });
  if (!np.found) {
    out.status = ThicknessStatus::BadPoint;
    return out;
  }
  /* its triangle, as T(f) has it */
  const TessFace<C> e = set.tess->face(np.side / 2);
  double3 q[3];
  for (int c = 0; c < 3; c++) {
    q[c] = to_metres<C>(k, e.pts[e.tris[np.tri][c]]);
  }
  const d::BTri b = d::make_btri(q, np.side, np.tri);
  /* r_max from the tree's box, which holds the solid's */
  spatial::Box box;
  const double unit = metres_per_unit<C>(k);
  for (int c = 0; c < 3; c++) {
    box.lo[c] = bvh->bounds().lo[c] * unit;
    box.hi[c] = bvh->bounds().hi[c] * unit;
  }
  /* barycentrics of the nearest point; at least 10^-6 each */
  const double3 ab = b.p[1] - b.p[0], ac = b.p[2] - b.p[0], aq = np.point - b.p[0];
  const double d00 = d::dot(ab, ab), d01 = d::dot(ab, ac), d11 = d::dot(ac, ac);
  const double d20 = d::dot(aq, ab), d21 = d::dot(aq, ac);
  const double den = d00 * d11 - d01 * d01;
  double l1 = den > 0 ? (d11 * d20 - d01 * d21) / den : 1.0 / 3, l2 = den > 0 ? (d00 * d21 - d01 * d20) / den : 1.0 / 3;
  double l[3] = {1 - l1 - l2, l1, l2};
  constexpr double kIn = 1e-6;
  double sum = 0;
  for (double &v : l) {
    if (v < kIn) {
      v = kIn;
      out.moved = true;
    }
    sum += v;
  }
  for (double &v : l) {
    v /= sum;
  }
  const double3 p = b.p[0] + ab * l[1] + ac * l[2];
  d::Ctx cx;
  cx.opt = opt;
  cx.cos_corner = std::cos(opt.corner_angle * std::numbers::pi / 180);
  cx.r_max = std::min({box.hi[0] - box.lo[0], box.hi[1] - box.lo[1], box.hi[2] - box.lo[2]}) / 2 * (1 + 0x1p-40);
  const d::Eval ev = d::evaluate(side, cx, b, p);
  out.status = ThicknessStatus::Ok;
  ThicknessSample &o = out.sample;
  o.point = place.apply(p);
  o.side = b.side;
  o.tri = b.tri;
  o.low = 2 * ev.lo * sc.lo * (1 - 4 * d::kU);
  o.high = 2 * ev.hi * sc.hi * (1 + 4 * d::kU);
  o.wall = ev.wall;
  o.converged = ev.converged;
  o.angle = ev.angle;
  if (ev.contact.has) {
    o.has_opposite = true;
    o.opposite = place.apply(ev.contact.q);
    o.opposite_side = ev.contact.side;
  }
  out.centre = place.apply(p + b.n * ev.lo);
  return out;
}

} // namespace ubertopo::topo
