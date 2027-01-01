#pragma once

/* An exact, slow check of chamfer corners for the tests of ops/chamfer. It includes nothing of the solver: whole
 * numbers instead of doubles, polygons that end at far points instead of rays, and an enumeration of its own.
 *
 * A corner is given by whole numbers. One unit of length is 2^kFine. A selected edge's chamfer goes through the edge's
 * line moved by a multiple of the vector that is square to the edge in the face, so all planes are exact. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "bigint_oracle.h"

namespace chamfer_exact {

using Big = litestl::test::BigInt;
using I3 = std::array<int64_t, 3>;

constexpr int kFine = 16;
constexpr int kFar = 44; /* far points are at 2^kFar times the edge's direction */

inline I3 cross(I3 a, I3 b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline int64_t dot(I3 a, I3 b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline I3 neg(I3 a)
{
  return {-a[0], -a[1], -a[2]};
}
inline I3 add(I3 a, I3 b)
{
  return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}
/* without common factors */
inline I3 small(I3 a)
{
  const int64_t g = std::gcd(std::gcd(std::abs(a[0]), std::abs(a[1])), std::abs(a[2]));
  return g > 1 ? I3{a[0] / g, a[1] / g, a[2] / g} : a;
}
inline double to_double(const Big &b)
{
  if (b.sign() == 0) {
    return 0;
  }
  std::string s = b.hex();
  const bool minus = s[0] == '-';
  s = s.substr(minus ? 3 : 2);
  const size_t rest = s.size() > 16 ? s.size() - 16 : 0;
  const double v = std::ldexp(double(std::stoull(s.substr(0, s.size() - rest), nullptr, 16)), int(4 * rest));
  return minus ? -v : v;
}

using B3 = std::array<Big, 3>;
inline Big big(int64_t v)
{
  return Big::from_i64(v);
}
inline B3 big(I3 a)
{
  return {big(a[0]), big(a[1]), big(a[2])};
}
inline Big dot(const B3 &a, const B3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline B3 cross(const B3 &a, const B3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

/* n . p = d. The numbers are also kept as doubles, to decide clear cases quickly. */
struct Plane {
  I3 n{};
  Big d;
  double dd = 0;
  bool same_as(const Plane &o) const /* also the same side */
  {
    return cross(n, o.n) == I3{0, 0, 0} && dot(n, o.n) > 0 && (d * big(dot(o.n, o.n))) == (o.d * big(dot(n, o.n)));
  }
};

/* The point x / w, with w > 0. */
struct Point {
  B3 x;
  Big w;
  double f[3], fw;

  Point() = default;
  Point(B3 x_, Big w_) : x(std::move(x_)), w(std::move(w_))
  {
    if (w.sign() < 0) {
      w = -w;
      x = {-x[0], -x[1], -x[2]};
    }
    /* scaled, so that products of many of them stay in range */
    fw = 1;
    const double dw = to_double(w);
    for (int i = 0; i < 3; i++) {
      f[i] = to_double(x[i]) / dw;
    }
  }
  bool operator==(const Point &o) const
  {
    for (int i = 0; i < 3; i++) {
      if (std::fabs(f[i] - o.f[i]) > 1e-9 * (std::fabs(f[i]) + std::fabs(o.f[i]))) {
        return false;
      }
    }
    return x[0] * o.w == o.x[0] * w && x[1] * o.w == o.x[1] * w && x[2] * o.w == o.x[2] * w;
  }
};

/* about */
inline double distance(const Point &a, const Point &b)
{
  return std::sqrt((a.f[0] - b.f[0]) * (a.f[0] - b.f[0]) + (a.f[1] - b.f[1]) * (a.f[1] - b.f[1]) +
                   (a.f[2] - b.f[2]) * (a.f[2] - b.f[2]));
}

/* sign of a value whose double is v, computed from terms of size s, or of the exact value if that isn't clear */
template <typename Exact> int sign(double v, double s, const Exact &exact)
{
  if (std::fabs(v) > 1e-12 * s) {
    return v > 0 ? 1 : -1;
  }
  return exact().sign();
}

/* The plane through three points, for the faces of patches. Its numbers are too long for a Plane. */
struct WidePlane {
  B3 n;
  Big d;
  double f[3] = {0, 0, 0}, dd = 0; /* scaled */

  WidePlane() = default;
  WidePlane(const Point &a, const Point &b, const Point &c)
  {
    B3 u, v;
    for (int i = 0; i < 3; i++) {
      u[i] = b.x[i] * a.w - a.x[i] * b.w;
      v[i] = c.x[i] * a.w - a.x[i] * c.w;
    }
    n = cross(u, v);
    d = dot(n, a.x);
    n = {n[0] * a.w, n[1] * a.w, n[2] * a.w};
    const double size = std::max({std::fabs(to_double(n[0])), std::fabs(to_double(n[1])), std::fabs(to_double(n[2]))});
    for (int i = 0; i < 3 && size > 0; i++) {
      f[i] = to_double(n[i]) / size;
    }
    dd = size > 0 ? to_double(d) / size : 0;
  }
  bool good() const
  {
    return f[0] != 0 || f[1] != 0 || f[2] != 0;
  }
};

inline B3 normal(const Plane &p)
{
  return big(p.n);
}
inline B3 normal(const WidePlane &p)
{
  return p.n;
}
using D3 = std::array<double, 3>;
inline D3 about(const Plane &p)
{
  return {double(p.n[0]), double(p.n[1]), double(p.n[2])};
}
inline D3 about(const WidePlane &p)
{
  return {p.f[0], p.f[1], p.f[2]};
}
inline D3 cross(const D3 &a, const D3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double length(const D3 &a)
{
  return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}
template <typename P, typename Q> bool parallel(const P &p, const Q &q)
{
  const D3 a = about(p), b = about(q);
  if (length(cross(a, b)) > 1e-9 * length(a) * length(b)) {
    return false;
  }
  const B3 c = cross(normal(p), normal(q));
  return c[0].sign() == 0 && c[1].sign() == 0 && c[2].sign() == 0;
}

template <typename P> Big height(const P &p, const Point &x) /* times x.w */
{
  return dot(normal(p), x.x) - p.d * x.w;
}
template <typename P> int side(const P &p, const Point &x)
{
  const D3 n = about(p);
  double v = -p.dd, s = std::fabs(p.dd);
  for (size_t i = 0; i < 3; i++) {
    const double t = n[i] * x.f[i];
    v += t;
    s += std::fabs(t);
  }
  return sign(v, s, [&] { return height(p, x); });
}

inline bool meet(const Plane &a, const Plane &b, const Plane &c, Point &out)
{
  const B3 an = big(a.n), bn = big(b.n), cn = big(c.n);
  const B3 bc = cross(bn, cn), ca = cross(cn, an), ab = cross(an, bn);
  const Big det = dot(an, bc);
  if (det.sign() == 0) {
    return false;
  }
  B3 x;
  for (int i = 0; i < 3; i++) {
    x[i] = a.d * bc[i] + b.d * ca[i] + c.d * ab[i];
  }
  out = Point(x, det);
  return true;
}

/* The two coordinates in which a plane is looked at from its front. */
struct View {
  int u, v;
  explicit View(const D3 &n)
  {
    int a = 0;
    for (int i = 1; i < 3; i++) {
      a = std::fabs(n[size_t(i)]) > std::fabs(n[size_t(a)]) ? i : a;
    }
    u = (a + 1) % 3;
    v = (a + 2) % 3;
    if (n[size_t(a)] < 0) {
      std::swap(u, v);
    }
  }
};

inline int turn(View s, const Point &a, const Point &b, const Point &c)
{
  const double ux = b.f[s.u] - a.f[s.u], uy = b.f[s.v] - a.f[s.v], wx = c.f[s.u] - a.f[s.u], wy = c.f[s.v] - a.f[s.v];
  const auto size = [&](int i, int j) {
    return (std::fabs(a.f[i]) + std::fabs(b.f[i])) * (std::fabs(a.f[j]) + std::fabs(c.f[j]));
  };
  return sign(ux * wy - uy * wx, size(s.u, s.v) + size(s.v, s.u), [&] {
    const Big p = b.x[s.v] * c.w - c.x[s.v] * b.w, q = b.x[s.u] * c.w - c.x[s.u] * b.w,
              r = b.x[s.u] * c.x[s.v] - c.x[s.u] * b.x[s.v];
    return a.x[s.u] * p - a.x[s.v] * q + a.w * r;
  });
}
inline int compare(const Point &a, const Point &b, int i)
{
  return sign(a.f[i] - b.f[i], std::fabs(a.f[i]) + std::fabs(b.f[i]), [&] { return a.x[i] * b.w - b.x[i] * a.w; });
}
/* p is on the segment a-b, both ends included */
inline bool on(View s, const Point &p, const Point &a, const Point &b)
{
  if (turn(s, a, b, p) != 0) {
    return false;
  }
  for (const int i : {s.u, s.v}) {
    if (compare(p, a, i) * compare(p, b, i) > 0) {
      return false;
    }
  }
  return true;
}
/* sign of (b - a) . (c - b) */
inline int onward(View s, const Point &a, const Point &b, const Point &c)
{
  double v = 0, size = 0;
  for (const int i : {s.u, s.v}) {
    v += (b.f[i] - a.f[i]) * (c.f[i] - b.f[i]);
    size += (std::fabs(b.f[i]) + std::fabs(a.f[i])) * (std::fabs(b.f[i]) + std::fabs(c.f[i]));
  }
  return sign(v, size, [&] {
    Big sum;
    for (const int i : {s.u, s.v}) {
      sum += (b.x[i] * a.w - a.x[i] * b.w) * (c.x[i] * b.w - b.x[i] * c.w);
    }
    return sum;
  });
}
inline bool touch(View s, const Point &a, const Point &b, const Point &c, const Point &d)
{
  const int p = turn(s, a, b, c), q = turn(s, a, b, d), r = turn(s, c, d, a), t = turn(s, c, d, b);
  if (p * q < 0 && r * t < 0) {
    return true;
  }
  return (p == 0 && on(s, c, a, b)) || (q == 0 && on(s, d, a, b)) || (r == 0 && on(s, a, c, d)) ||
         (t == 0 && on(s, b, c, d));
}

/* A face as a polygon, counter-clockwise. Equal points have equal numbers. */
template <typename P> struct FaceIn {
  P plane;
  std::vector<int> at;
};
using Face = FaceIn<Plane>;
using WideFace = FaceIn<WidePlane>;

struct World {
  std::vector<Point> points;

  int add(const Point &p)
  {
    for (size_t i = 0; i < points.size(); i++) {
      if (points[i] == p) {
        return int(i);
      }
    }
    points.push_back(p);
    return int(points.size()) - 1;
  }
  const Point &operator[](int i) const
  {
    return points[size_t(i)];
  }

  static void drop_repeats(std::vector<int> &at)
  {
    at.erase(std::unique(at.begin(), at.end()), at.end());
    while (at.size() > 1 && at.front() == at.back()) {
      at.pop_back();
    }
  }

  /* Requires a simple polygon with correct orientation that never doubles back on itself. */
  template <typename P> bool simple(const FaceIn<P> &f) const
  {
    const View s(about(f.plane));
    const size_t n = f.at.size();
    if (n < 3) {
      return false;
    }
    const auto p = [&](size_t i) -> const Point & { return points[size_t(f.at[i % n])]; };
    for (size_t i = 0; i < n; i++) {
      if (turn(s, p(i), p(i + 1), p(i + 2)) == 0 && onward(s, p(i), p(i + 1), p(i + 2)) <= 0) {
        return false;
      }
      for (size_t j = i + 2; j < n; j++) {
        if (i == 0 && j == n - 1) {
          continue;
        }
        if (touch(s, p(i), p(i + 1), p(j), p(j + 1))) {
          return false;
        }
      }
    }
    /* the way round, at the corner that is the lowest and there the most to the left */
    size_t low = 0;
    for (size_t i = 1; i < n; i++) {
      const int c = compare(p(i), p(low), s.v);
      if (c < 0 || (c == 0 && compare(p(i), p(low), s.u) < 0)) {
        low = i;
      }
    }
    return turn(s, p(low + n - 1), p(low), p(low + 1)) > 0;
  }

  /* 0 outside, 1 on the outline, 2 inside */
  int where(View s, const Point &x, const std::vector<int> &at) const
  {
    bool in = false;
    for (size_t i = 0; i < at.size(); i++) {
      const Point &a = points[size_t(at[i])], &b = points[size_t(at[(i + 1) % at.size()])];
      if (on(s, x, a, b)) {
        return 1;
      }
      const bool ha = compare(a, x, s.v) > 0, hb = compare(b, x, s.v) > 0;
      if (ha != hb && turn(s, a, b, x) * (hb ? 1 : -1) > 0) {
        in = !in;
      }
    }
    return in ? 2 : 0;
  }

  static bool has_edge(const std::vector<int> &at, int a, int b)
  {
    for (size_t i = 0; i < at.size(); i++) {
      const int p = at[i], q = at[(i + 1) % at.size()];
      if ((p == a && q == b) || (p == b && q == a)) {
        return true;
      }
    }
    return false;
  }

  /* True if two faces share anything but corners and whole edges that both have. */
  template <typename P, typename Q> bool cross_each_other(const FaceIn<P> &f, const FaceIn<Q> &g) const
  {
    const View s(about(f.plane)), t(about(g.plane));
    const size_t n = f.at.size(), m = g.at.size();
    const auto p = [&](size_t i) -> const Point & { return points[size_t(f.at[i % n])]; };
    const auto q = [&](size_t i) -> const Point & { return points[size_t(g.at[i % m])]; };
    const auto both = [&](int i) {
      return std::find(f.at.begin(), f.at.end(), i) != f.at.end() && std::find(g.at.begin(), g.at.end(), i) != g.at.end();
    };
    std::vector<int> sp, sq;
    for (size_t i = 0; i < n; i++) {
      sp.push_back(side(g.plane, p(i)));
    }
    for (size_t i = 0; i < m; i++) {
      sq.push_back(side(f.plane, q(i)));
    }
    const auto apart = [](const std::vector<int> &v) {
      return std::all_of(v.begin(), v.end(), [](int x) { return x > 0; }) ||
             std::all_of(v.begin(), v.end(), [](int x) { return x < 0; });
    };
    if (apart(sp) || apart(sq)) {
      return false;
    }
    const auto middle = [](const Point &a, const Point &b) {
      B3 x;
      for (int i = 0; i < 3; i++) {
        x[i] = a.x[i] * b.w + b.x[i] * a.w;
      }
      return Point(x, a.w * b.w * big(2));
    };
    if (parallel(f.plane, g.plane)) {
      /* in one plane */
      for (size_t i = 0; i < n; i++) {
        for (size_t j = 0; j < m; j++) {
          const int a = f.at[i], b = f.at[(i + 1) % n], c = g.at[j], d = g.at[(j + 1) % m];
          if ((a == c && b == d) || (a == d && b == c)) {
            continue;
          }
          if (a == c || a == d || b == c || b == d) {
            const int v = a == c || a == d ? a : b, x = v == a ? b : a, y = v == c ? d : c;
            if (turn(s, points[size_t(v)], points[size_t(x)], points[size_t(y)]) == 0 &&
                onward(s, points[size_t(x)], points[size_t(v)], points[size_t(y)]) < 0)
            {
              return true;
            }
          }
          else if (touch(s, p(i), p(i + 1), q(j), q(j + 1))) {
            return true;
          }
        }
      }
      for (size_t i = 0; i < n; i++) {
        if (where(s, middle(p(i), p(i + 1)), g.at) == 2) {
          return true;
        }
      }
      for (size_t i = 0; i < m; i++) {
        if (where(s, middle(q(i), q(i + 1)), f.at) == 2) {
          return true;
        }
      }
      return false;
    }
    /* where the edges of one get to the plane of the other: all on one line */
    struct On {
      Point x;
      int id;
    };
    std::vector<On> line;
    const auto collect = [&](const auto &plane, const std::vector<int> &at, const std::vector<int> &sides) {
      const size_t c = at.size();
      for (size_t i = 0; i < c; i++) {
        const Point &a = points[size_t(at[i])], &b = points[size_t(at[(i + 1) % c])];
        if (sides[i] == 0) {
          line.push_back({a, at[i]});
        }
        else if (sides[i] * sides[(i + 1) % c] < 0) {
          const Big ha = height(plane, a), hb = height(plane, b);
          B3 x;
          for (int k = 0; k < 3; k++) {
            x[k] = a.x[k] * hb - b.x[k] * ha;
          }
          line.push_back({Point(x, a.w * hb - b.w * ha), -1});
        }
      }
    };
    collect(g.plane, f.at, sp);
    collect(f.plane, g.at, sq);
    const D3 along = cross(about(f.plane), about(g.plane));
    int axis = 0;
    for (int i = 1; i < 3; i++) {
      axis = std::fabs(along[size_t(i)]) > std::fabs(along[size_t(axis)]) ? i : axis;
    }
    std::sort(line.begin(), line.end(), [&](const On &a, const On &b) {
      const int c = compare(a.x, b.x, axis);
      return c != 0 ? c < 0 : a.id > b.id;
    });
    for (const On &x : line) {
      if ((x.id < 0 || !both(x.id)) && where(s, x.x, f.at) && where(t, x.x, g.at)) {
        /* a crossing at a point that is a common corner is also listed with its number */
        if (std::none_of(line.begin(), line.end(), [&](const On &y) { return y.id >= 0 && both(y.id) && y.x == x.x; })) {
          return true;
        }
      }
    }
    for (size_t i = 0; i + 1 < line.size(); i++) {
      if (compare(line[i].x, line[i + 1].x, axis) == 0) {
        continue;
      }
      const Point x = middle(line[i].x, line[i + 1].x);
      const int a = where(s, x, f.at), b = where(t, x, g.at);
      if (a == 0 || b == 0) {
        continue;
      }
      if (a == 1 && b == 1 && line[i].id >= 0 && line[i + 1].id >= 0 && has_edge(f.at, line[i].id, line[i + 1].id) &&
          has_edge(g.at, line[i].id, line[i + 1].id))
      {
        continue;
      }
      return true;
    }
    return false;
  }

  static std::vector<std::vector<int>> outlines_of(const std::vector<Face> &faces)
  {
    std::vector<std::vector<int>> out;
    for (const Face &f : faces) {
      out.push_back(f.at);
    }
    return out;
  }

  /* around every finite point the faces form one fan */
  static bool one_fan_each(const std::vector<std::vector<int>> &outlines, const std::vector<bool> &finite)
  {
    std::map<int, std::vector<std::array<int, 2>>> around; /* the neighbours of the point in each face */
    for (const std::vector<int> &at : outlines) {
      const size_t n = at.size();
      for (size_t i = 0; i < n; i++) {
        if (finite[size_t(at[i])]) {
          around[at[i]].push_back({at[(i + n - 1) % n], at[(i + 1) % n]});
        }
      }
    }
    for (auto &[v, corners] : around) {
      std::vector<bool> seen(corners.size(), false);
      size_t at = 0, count = 0;
      while (!seen[at]) {
        seen[at] = true;
        count++;
        size_t next = corners.size();
        for (size_t i = 0; i < corners.size(); i++) {
          if (corners[i][0] == corners[at][1]) {
            next = i;
          }
        }
        if (next == corners.size()) {
          return false;
        }
        at = next;
      }
      if (count != corners.size()) {
        return false;
      }
    }
    return true;
  }

  bool valid(const std::vector<Face> &faces, const std::vector<bool> &finite) const
  {
    for (const Face &f : faces) {
      if (!simple(f)) {
        return false;
      }
    }
    for (size_t i = 0; i < faces.size(); i++) {
      for (size_t j = 0; j < i; j++) {
        if (cross_each_other(faces[i], faces[j])) {
          return false;
        }
      }
    }
    return one_fan_each(outlines_of(faces), finite);
  }
};

/* A corner. Edge i lies between face i - 1 and face i. */
struct Corner {
  std::vector<I3> ray, normal;
  std::vector<bool> selected;
  /* multiples of the vectors square to the edge in face i - 1 and in face i, in units of 2^-kFine */
  std::vector<std::array<int64_t, 2>> foot;

  size_t size() const
  {
    return ray.size();
  }
  I3 square(size_t i, int s) const /* into face i - 1 or face i */
  {
    const size_t k = size();
    return s == 0 ? cross(ray[i], normal[(i + k - 1) % k]) : cross(normal[i], ray[i]);
  }
  double distance(size_t i, int s) const
  {
    const I3 v = square(i, s);
    return std::ldexp(double(foot[i][size_t(s)]) * std::sqrt(double(dot(v, v))), -kFine);
  }
  /* a foot for a distance of about @p d */
  void set_distance(size_t i, int s, double d)
  {
    const I3 v = square(i, s);
    foot[i][size_t(s)] = std::max<int64_t>(1, std::llround(std::ldexp(d / std::sqrt(double(dot(v, v))), kFine)));
  }
  /* +1 for a convex edge, -1 for a concave one, 0 between two faces in one plane */
  int bend(size_t i) const
  {
    const int64_t d = dot(cross(normal[(i + size() - 1) % size()], normal[i]), ray[i]);
    return d < 0 ? 1 : d > 0 ? -1 : 0;
  }
};

/* The planes around a corner. Neighbouring faces in one plane are one entry. */
struct Entry {
  Plane plane;
  bool chamfer = false;
  int source = 0;         /* the edge of a chamfer */
  std::vector<int> faces; /* or the faces */
  /* the far ends of its two rays, and far points between them, counter-clockwise */
  std::vector<Point> far;
};

inline Point far_point(I3 foot, int64_t q, I3 ray)
{
  B3 x;
  for (size_t i = 0; i < 3; i++) {
    x[i] = big(foot[i]) * big(q) + big(ray[i]).shl(kFar);
  }
  return Point(x, big(1));
}

/* far points from one direction to the next, counter-clockwise about n, with less than 180 degrees between them */
inline void sweep(I3 n, I3 from, I3 to, std::vector<I3> &out)
{
  I3 at = from;
  for (int i = 0; i < 4; i++) {
    const int64_t c = dot(cross(at, to), n);
    if (c > 0 && dot(at, to) >= 0) {
      return;
    }
    at = small(cross(n, at));
    if (cross(at, to) == I3{0, 0, 0} && dot(at, to) > 0) {
      return;
    }
    out.push_back(at);
  }
}

inline std::vector<Entry> ring_of(const Corner &c)
{
  const size_t k = c.size();
  size_t first = 0;
  while (first < k && c.bend(first) == 0) {
    first++;
  }
  std::vector<Entry> ring;
  const auto ray_end = [&](size_t i, int s) {
    return c.selected[i] ? far_point(c.square(i, s), c.foot[i][size_t(s)], c.ray[i]) : far_point({0, 0, 0}, 0, c.ray[i]);
  };
  for (size_t j = 0; j < k; j++) {
    const size_t i = (first + j) % k;
    if (c.bend(i) == 0) {
      ring.back().faces.push_back(int(i));
      continue;
    }
    if (c.selected[i]) {
      Entry e;
      e.chamfer = true;
      e.source = int(i);
      const I3 a = c.square(i, 0), b = c.square(i, 1);
      I3 w;
      for (size_t x = 0; x < 3; x++) {
        w[x] = b[x] * c.foot[i][1] - a[x] * c.foot[i][0];
      }
      e.plane.n = small(cross(small(c.ray[i]), small(w)));
      e.plane.d = big(dot(e.plane.n, a)) * big(c.foot[i][0]);
      e.plane.dd = to_double(e.plane.d);
      e.far = {ray_end(i, 0), ray_end(i, 1)};
      ring.push_back(e);
    }
    Entry f;
    f.plane.n = small(c.normal[i]);
    f.faces = {int(i)};
    ring.push_back(f);
  }
  for (Entry &e : ring) {
    if (!e.chamfer) {
      const size_t a = size_t(e.faces.front()), b = (size_t(e.faces.back()) + 1) % k;
      e.far = {ray_end(a, 1)};
      std::vector<I3> dirs;
      for (const int f : e.faces) {
        const size_t g = size_t(f);
        if (g != a) {
          dirs.push_back(c.ray[g]);
        }
        sweep(e.plane.n, c.ray[g], c.ray[(g + 1) % k], dirs);
      }
      for (const I3 d : dirs) {
        e.far.push_back(far_point({0, 0, 0}, 0, d));
      }
      e.far.push_back(ray_end(b, 0));
    }
  }
  return ring;
}

/* the faces at the vertex as they are, without chamfers */
inline bool original_valid(Corner c)
{
  std::fill(c.selected.begin(), c.selected.end(), false);
  const std::vector<Entry> ring = ring_of(c);
  if (ring.size() < 3) {
    return false;
  }
  for (size_t i = 0; i < c.size(); i++) {
    for (size_t j = 0; j < i; j++) {
      if (small(c.ray[i]) == small(c.ray[j])) {
        return false; /* two edges in one place */
      }
    }
  }
  World w;
  std::vector<Face> faces;
  const int zero = w.add(Point(big(I3{0, 0, 0}), big(1)));
  for (const Entry &e : ring) {
    Face f{e.plane, {zero}};
    for (const Point &p : e.far) {
      f.at.push_back(w.add(p));
    }
    faces.push_back(f);
  }
  std::vector<bool> finite(w.points.size(), false);
  finite[size_t(zero)] = true;
  return w.valid(faces, finite);
}

/* A plane that an end face may lie in: that of face `source`, or the one across the edge `source`, facing the normal's or
 * the ray's way or against it. All of them go through the vertex. */
struct End {
  Plane plane;
  int source = 0;
  bool edge = false, against = false;
};

/* All of them, with one plane listed several times if several faces or edges give it. */
inline std::vector<End> ends_of(const Corner &c)
{
  std::vector<End> out;
  for (size_t i = 0; i < c.size(); i++) {
    for (const bool against : {false, true}) {
      for (const bool edge : {false, true}) {
        if (edge && !c.selected[i]) {
          continue;
        }
        const I3 n = small(edge ? c.ray[i] : c.normal[i]);
        out.push_back({Plane{against ? neg(n) : n, Big(), 0}, int(i), edge, against});
      }
    }
  }
  return out;
}

/* Two entries of the ring that meet in a new edge, or that are joined. Smaller first. The end face in plane e counts as
 * entry n + e of a ring with n entries. */
using Name = std::set<std::array<int, 2>>;

/* All valid ways with the fewest joined planes, and how far each reaches from the vertex, in units of length. */
struct Ways {
  int joined = 0;
  std::map<Name, double> names;
};

class Enumerator {
public:
  explicit Enumerator(const Corner &c) : ring_(ring_of(c)), n_(int(ring_.size()))
  {
    for (const End &e : ends_of(c)) {
      if (std::none_of(ends_.begin(), ends_.end(), [&](const End &o) { return o.plane.same_as(e.plane); })) {
        ends_.push_back(e);
      }
    }
  }

  /* All ways without an end face, or all with one that reach less than @p most. */
  Ways run(bool with_end = false, double most = 0)
  {
    /* partitions of the ring into blocks in one plane, by how many are joined */
    std::vector<std::vector<int>> parts;
    std::vector<int> block(size_t(n_), 0);
    const std::function<void(int, int)> rec = [&](int i, int used) {
      if (i == n_) {
        if (allowed(block)) {
          parts.push_back(block);
        }
        return;
      }
      for (int b = 0; b <= used; b++) {
        bool fits = true;
        for (int j = 0; j < i; j++) {
          fits = fits && (block[size_t(j)] != b || ring_[size_t(j)].plane.same_as(ring_[size_t(i)].plane));
        }
        if (fits) {
          block[size_t(i)] = b;
          rec(i + 1, std::max(used, b + 1));
        }
      }
    };
    rec(0, 0);
    const auto count = [](const std::vector<int> &b) { return *std::max_element(b.begin(), b.end()) + 1; };
    Ways out;
    for (int joined = 0; joined < n_ && out.names.empty(); joined++) {
      out.joined = joined;
      for (const std::vector<int> &b : parts) {
        for (int e = 0; count(b) == n_ - joined && e < (with_end ? int(ends_.size()) : 1); e++) {
          end_ = with_end ? n_ + e : -1;
          run_partition(b, out.names);
        }
      }
      for (auto it = out.names.begin(); with_end && it != out.names.end();) {
        it = it->second < most ? std::next(it) : out.names.erase(it);
      }
    }
    return out;
  }
  const std::vector<Entry> &ring() const
  {
    return ring_;
  }
  const std::vector<End> &ends() const
  {
    return ends_;
  }

private:
  std::vector<Entry> ring_;
  int n_;
  World w_;
  std::vector<End> ends_;
  int end_ = -1; /* the end face that is being tried, as an entry */

  const Plane &plane(int entry) const
  {
    return entry < n_ ? ring_[size_t(entry)].plane : ends_[size_t(entry - n_)].plane;
  }

  bool allowed(const std::vector<int> &b) const
  {
    for (int i = 0; i < n_; i++) {
      if (b[size_t(i)] == b[size_t((i + 1) % n_)]) {
        return false;
      }
      for (int j = i + 1; j < n_; j++) {
        if (b[size_t(i)] != b[size_t(j)]) {
          continue;
        }
        for (int x = i + 1; x < j; x++) {
          for (int y = j + 1; y < i + n_; y++) {
            if (b[size_t(x)] == b[size_t(y % n_)] && b[size_t(x)] != b[size_t(i)]) {
              return false;
            }
          }
        }
      }
    }
    return true;
  }

  /* A triangle of a loop's polygon: three corners of the loop, or number m for the end face, in order. */
  struct Tri {
    int a, b, c;
    int at;
  };

  /* What is still to be covered with triangles: the polygon from corner i up to corner j, or the same with the end face as
   * one more corner between j and i. The end face can also lie inside the first kind. */
  struct Open {
    int i, j;
    enum Kind { Plain, Around, Fan, WholeFan } kind;
  };

  /* A triangulation is made from the triangle on the side from i to j and those of the two polygons beside it. */
  void run_partition(const std::vector<int> &block, std::map<Name, double> &names)
  {
    /* the smaller rings: go along the ring, and at a joined entry leave through the one before it in its block */
    std::vector<std::vector<int>> loops; /* entries in order; the entry stands for its place in the ring */
    std::vector<bool> seen(size_t(n_), false);
    const auto before = [&](int i) {
      int j = i;
      do {
        j = (j + n_ - 1) % n_;
      } while (block[size_t(j)] != block[size_t(i)]);
      return j;
    };
    for (int p = 0; p < n_; p++) {
      if (seen[size_t(p)]) {
        continue;
      }
      std::vector<int> loop;
      for (int i = p; !seen[size_t(i)]; i = before((i + 1) % n_)) {
        seen[size_t(i)] = true;
        loop.push_back(i); /* stands for the edge between entry i and entry i + 1 */
      }
      loops.push_back(loop);
    }
    /* arcs[e] for the edge after entry e: the points of e's block from there to the next edge of the loop. The last one is
     * for the end face. */
    std::vector<std::vector<int>> arcs(static_cast<size_t>(n_) + 1);
    size_t special = loops.size(); /* the loop with the end face */
    const std::function<void(size_t)> loop_rec = [&](size_t l) {
      if (l == loops.size()) {
        check(block, arcs, names);
        return;
      }
      const std::vector<int> &loop = loops[l];
      const int m = int(loop.size());
      const auto entry = [&](int t) { return t == m ? end_ : (loop[size_t(t % m)] + 1) % n_; };
      if (m == 1 || (m == 2 && l == special)) {
        return;
      }
      if (m == 2) {
        const Plane &a = plane(entry(0)), &b = plane(entry(1));
        Point x;
        if (!nearest(a, b, x)) {
          return;
        }
        const int at = w_.add(x);
        arcs[size_t(loop[0])] = {at};
        arcs[size_t(loop[1])] = {at};
        loop_rec(l + 1);
        return;
      }
      std::vector<Tri> tris;
      /* the corners that corner t meets, from one to another, as points; false if it can't be walked */
      const auto walk = [&](int t, int from, int to, std::vector<int> &arc) {
        do {
          bool stepped = false;
          for (const Tri &r : tris) {
            const int o[3] = {r.a, r.b, r.c};
            for (int x = 0; x < 3 && !stepped; x++) {
              if (o[x] == t && o[(x + 1) % 3] == from) {
                arc.push_back(r.at);
                from = o[(x + 2) % 3];
                stepped = true;
              }
            }
            if (stepped) {
              break;
            }
          }
          if (!stepped) {
            return false;
          }
        } while (from != to);
        return true;
      };
      std::vector<Open> todo = {{0, m - 1, l == special ? Open::Around : Open::Plain}};
      const std::function<void()> tri_rec = [&]() {
        if (todo.empty()) {
          for (int t = 0; t < m; t++) {
            std::vector<int> arc;
            if (!walk(t, (t + 1) % m, (t + m - 1) % m, arc)) {
              return; /* never */
            }
            arcs[size_t(loop[size_t((t + 1) % m)])] = arc;
          }
          if (l == special) {
            arcs.back().clear();
            const Tri &any = *std::find_if(tris.begin(), tris.end(), [&](const Tri &r) { return r.b == m; });
            walk(m, any.c, any.c, arcs.back());
          }
          loop_rec(l + 1);
          return;
        }
        const Open s = todo.back();
        todo.pop_back();
        const auto with = [&](Tri t, std::initializer_list<Open> rest) {
          t.at = triple(entry(t.a), entry(t.b), entry(t.c));
          if (t.at < 0) {
            return;
          }
          tris.push_back(t);
          todo.insert(todo.end(), rest);
          tri_rec();
          todo.resize(todo.size() - rest.size());
          tris.pop_back();
        };
        if (s.kind == Open::Plain && s.j - s.i < 2) {
          tri_rec();
        }
        else if (s.kind == Open::Plain) {
          for (int x = s.i + 1; x < s.j; x++) {
            with({s.i, x, s.j, 0}, {{s.i, x, Open::Plain}, {x, s.j, Open::Plain}});
          }
        }
        else if (s.kind == Open::Around) {
          for (int x = s.i + 1; x < s.j; x++) {
            with({s.i, x, s.j, 0}, {{s.i, x, Open::Around}, {x, s.j, Open::Plain}});
            with({s.i, x, s.j, 0}, {{s.i, x, Open::Plain}, {x, s.j, Open::Around}});
          }
          with({s.i, m, s.j, 0}, {{s.i, s.j, Open::WholeFan}});
        }
        else if (s.i == s.j) {
          tri_rec();
        }
        else {
          /* the triangle on the side between the end face and corner i. With the whole fan it can't be the one that was
           * there before. */
          for (int y = s.i + 1; y <= (s.kind == Open::WholeFan ? s.j - 1 : s.j); y++) {
            with({s.i, y, m, 0}, {{s.i, y, Open::Plain}, {y, s.j, Open::Fan}});
          }
        }
        todo.push_back(s);
      };
      tri_rec();
    };
    if (end_ < 0) {
      loop_rec(0);
      return;
    }
    for (special = 0; special < loops.size(); special++) {
      loop_rec(0);
    }
  }

  std::map<std::array<int, 3>, int> triples_;
  int triple(int a, int b, int c)
  {
    std::array<int, 3> key{a, b, c};
    std::sort(key.begin(), key.end());
    const auto it = triples_.find(key);
    if (it != triples_.end()) {
      return it->second;
    }
    Point p;
    const int at = meet(plane(key[0]), plane(key[1]), plane(key[2]), p) ? w_.add(p) : -1;
    triples_[key] = at;
    return at;
  }

public:
  /* Find the point that lies on both planes and is closest to the vertex. */
  static bool nearest(const Plane &a, const Plane &b, Point &out)
  {
    const Big aa = big(dot(a.n, a.n)), bb = big(dot(b.n, b.n)), ab = big(dot(a.n, b.n));
    const Big det = aa * bb - ab * ab;
    if (det.sign() == 0) {
      return false;
    }
    const Big p = a.d * bb - b.d * ab, q = b.d * aa - a.d * ab;
    B3 x;
    for (size_t i = 0; i < 3; i++) {
      x[i] = p * big(a.n[i]) + q * big(b.n[i]);
    }
    out = Point(x, det);
    return true;
  }

private:
  std::map<std::vector<int>, bool> simple_; /* outlines looked at before */
  std::map<std::array<std::vector<int>, 2>, bool> cross_;

  /* one face for each block, with all its parts, and the end face */
  void check(const std::vector<int> &block, const std::vector<std::vector<int>> &arcs, std::map<Name, double> &names)
  {
    std::vector<Face> faces;
    std::vector<int> owner(static_cast<size_t>(n_), -1), low;
    const auto simple = [&](Face &f, int entry) {
      World::drop_repeats(f.at);
      std::vector<int> key = f.at;
      key.push_back(-1 - entry);
      auto it = simple_.find(key);
      if (it == simple_.end()) {
        it = simple_.emplace(key, w_.simple(f)).first;
      }
      return it->second;
    };
    for (int i = 0; i < n_; i++) {
      if (owner[size_t(i)] >= 0) {
        continue;
      }
      Face f;
      f.plane = ring_[size_t(i)].plane;
      int j = i, steps = 0;
      do {
        owner[size_t(j)] = int(faces.size());
        for (const Point &p : ring_[size_t(j)].far) {
          f.at.push_back(far_id(p));
        }
        for (const int p : arcs[size_t(j)]) {
          f.at.push_back(p);
        }
        /* on to the next one of the block */
        do {
          j = (j + 1) % n_;
        } while (block[size_t(j)] != block[size_t(i)]);
      } while (j != i && ++steps < n_);
      if (!simple(f, i)) {
        return;
      }
      faces.push_back(f);
      low.push_back(i);
    }
    if (end_ >= 0) {
      Face f{plane(end_), arcs.back()};
      if (!simple(f, end_)) {
        return;
      }
      faces.push_back(f);
      low.push_back(end_);
    }
    for (size_t i = 0; i < faces.size(); i++) {
      for (size_t j = 0; j < i; j++) {
        std::array<std::vector<int>, 2> key{faces[i].at, faces[j].at};
        key[0].push_back(-1 - low[i]);
        key[1].push_back(-1 - low[j]);
        auto it = cross_.find(key);
        if (it == cross_.end()) {
          it = cross_.emplace(key, w_.cross_each_other(faces[i], faces[j])).first;
        }
        if (it->second) {
          return;
        }
      }
    }
    std::vector<bool> finite(w_.points.size(), true);
    for (const int f : far_) {
      finite[size_t(f)] = false;
    }
    if (!World::one_fan_each(World::outlines_of(faces), finite)) {
      return;
    }
    Name name;
    for (size_t i = 0; i < faces.size(); i++) {
      for (size_t x = 0; x < faces[i].at.size(); x++) {
        const int a = faces[i].at[x], b = faces[i].at[(x + 1) % faces[i].at.size()];
        for (size_t j = 0; j < i; j++) {
          if (finite[size_t(a)] && finite[size_t(b)] && World::has_edge(faces[j].at, a, b)) {
            name.insert({std::min(low[i], low[j]), std::max(low[i], low[j])});
          }
        }
      }
    }
    for (int i = 0; i < n_; i++) {
      if (low[size_t(owner[size_t(i)])] != i) {
        name.insert({low[size_t(owner[size_t(i)])], i});
      }
    }
    double reach = 0;
    for (const Face &f : faces) {
      for (const int p : f.at) {
        const double *x = w_[p].f;
        if (finite[size_t(p)]) {
          reach = std::max(reach, std::ldexp(std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]), -kFine));
        }
      }
    }
    names.emplace(name, reach);
  }

  std::set<int> far_;
  int far_id(const Point &p)
  {
    const int i = w_.add(p);
    far_.insert(i);
    return i;
  }
};

} // namespace chamfer_exact
