#pragma once

/* The surface of a chamfered corner as polygons in doubles: how far two of them are apart, and which points are inside.
 * For the tests of the corner styles in ops/chamfer. */

#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "ubertopo/ops/chamfer/corner_style.h"

namespace chamfer_surface {

using namespace ubertopo;
using V3 = std::array<double, 3>;
using V2 = std::array<double, 2>;

inline V3 mix(const V3 &a, double s, const V3 &b)
{
  return {a[0] + s * b[0], a[1] + s * b[1], a[2] + s * b[2]};
}
inline V3 minus(const V3 &a, const V3 &b)
{
  return mix(a, -1, b);
}
inline double dot(const V3 &a, const V3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline V3 cross(const V3 &a, const V3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline V3 unit(const V3 &a)
{
  return mix({0, 0, 0}, 1 / std::sqrt(dot(a, a)), a);
}

struct Polygon {
  V3 n, u, v, at;
  std::vector<V2> pts;

  Polygon(const V3 &normal, const std::vector<V3> &points) : n(unit(normal)), at(points[0])
  {
    u = unit(cross(n, std::fabs(n[0]) < 0.6 ? V3{1, 0, 0} : V3{0, 1, 0}));
    v = cross(n, u);
    for (const V3 &p : points) {
      pts.push_back(flat(p));
    }
  }
  V2 flat(const V3 &p) const
  {
    const V3 q = minus(p, at);
    return {dot(q, u), dot(q, v)};
  }
  double height(const V3 &p) const
  {
    return dot(minus(p, at), n);
  }
  bool has(const V2 &p) const
  {
    bool in = false;
    for (size_t i = 0; i < pts.size(); i++) {
      const V2 &a = pts[i], &b = pts[(i + 1) % pts.size()];
      if ((a[1] > p[1]) != (b[1] > p[1]) && p[0] < a[0] + (p[1] - a[1]) * (b[0] - a[0]) / (b[1] - a[1])) {
        in = !in;
      }
    }
    return in;
  }
  double distance(const V3 &p) const
  {
    const double h = height(p);
    const V2 q = flat(p);
    if (has(q)) {
      return std::fabs(h);
    }
    double best = HUGE_VAL;
    for (size_t i = 0; i < pts.size(); i++) {
      const V2 &a = pts[i], &b = pts[(i + 1) % pts.size()];
      const V2 d{b[0] - a[0], b[1] - a[1]}, w{q[0] - a[0], q[1] - a[1]};
      const double len = d[0] * d[0] + d[1] * d[1];
      const double t = len > 0 ? std::clamp((w[0] * d[0] + w[1] * d[1]) / len, 0.0, 1.0) : 0;
      best = std::min(best, std::hypot(w[0] - t * d[0], w[1] - t * d[1]));
    }
    return std::hypot(h, best);
  }
};

struct Surface {
  std::vector<Polygon> polygons;
  /* points on the new faces and edges, close to the vertex */
  std::vector<V3> samples;

  double distance(const V3 &p) const
  {
    double best = HUGE_VAL;
    for (const Polygon &f : polygons) {
      if (std::fabs(f.height(p)) < best) {
        best = std::min(best, f.distance(p));
      }
    }
    return best;
  }

  /* Returns +1 for a point behind the faces, -1 for a point in front, and 0 if unclear. */
  int inside(const V3 &p) const
  {
    int sum = 0, hits = 0;
    /* some directions with nothing special about them */
    for (int i = 0; i < 40 && hits < 5; i++) {
      const double a = 2.4 * i + 0.3, z = 1 - (2 * i + 1) / 40.0, r = std::sqrt(1 - z * z);
      const V3 d{r * std::cos(a), r * std::sin(a), z};
      double best = HUGE_VAL, side = 0;
      for (const Polygon &f : polygons) {
        const double down = dot(f.n, d), t = -f.height(p) / down;
        if (std::fabs(down) > 1e-9 && t > 0 && t < best && f.has(f.flat(mix(p, t, d)))) {
          best = t;
          side = down;
        }
      }
      if (best < HUGE_VAL) {
        hits++;
        sum += side > 0 ? 1 : -1;
      }
    }
    return hits && std::abs(sum) == hits ? sum / hits : 0;
  }
};

/* the largest distance of a sample of one from the other */
inline double apart(const Surface &a, const Surface &b)
{
  double most = 0;
  for (const V3 &p : a.samples) {
    most = std::max(most, b.distance(p));
  }
  for (const V3 &p : b.samples) {
    most = std::max(most, a.distance(p));
  }
  return most;
}

/* The faces with the outlines of a way, or, without one, as they are at the vertex. Faces end 1000 units from it, a unit being the
 * largest distance. */
inline Surface surface_of(const ops::ChamferCorner &in, const ops::CornerWay *way)
{
  Surface out;
  const int k = int(in.faces.size());
  double far = 0;
  for (const ops::ChamferCorner::Edge &e : in.edges) {
    far = e.selected ? std::max({far, 1000 * e.distance[0], 1000 * e.distance[1]}) : far;
  }
  const auto vec = [](const double *v) { return V3{v[0], v[1], v[2]}; };
  const auto dir = [&](int i) { return unit(vec(in.edges[i].direction)); };
  const auto normal = [&](int i) { return unit(vec(in.faces[(i + k) % k].normal)); };
  /* where the contact line of edge i in the face before it or after it is closest to the vertex */
  const auto foot = [&](int i, int side) {
    if (!way || !in.edges[i].selected) {
      return V3{0, 0, 0};
    }
    const V3 s = side ? cross(normal(i), dir(i)) : cross(dir(i), normal(i - 1));
    return mix({0, 0, 0}, in.edges[i].distance[side], unit(s));
  };
  const auto points = [&](std::vector<V3> &to, const auto &outline) {
    for (const uint32_t p : outline) {
      to.push_back(vec(way->points[int(p)].at));
    }
  };
  const auto sample_side = [&](const V3 &a, const V3 &b) {
    for (int i = 0; i <= 6; i++) {
      out.samples.push_back(mix(a, i / 6.0, minus(b, a)));
    }
  };
  const auto sample_open = [&](const auto &outline) {
    std::vector<V3> p;
    points(p, outline);
    for (size_t i = 0; i + 1 < p.size(); i++) {
      sample_side(p[i], p[i + 1]);
    }
    out.samples.insert(out.samples.end(), p.begin(), p.end());
  };
  for (int i = 0; i < k; i++) {
    const int j = (i + 1) % k;
    const V3 n = normal(i), a = dir(i), b = dir(j), side = cross(n, a);
    double angle = std::atan2(dot(side, b), dot(a, b));
    angle = angle <= 0 ? angle + 2 * 3.14159265358979 : angle;
    std::vector<V3> p{mix(foot(i, 1), far, a)};
    for (int x = 1; x < 6; x++) {
      const double at = angle * x / 6;
      p.push_back(mix(mix({0, 0, 0}, far * std::cos(at), a), far * std::sin(at), side));
    }
    p.push_back(mix(foot(j, 0), far, b));
    if (!way) {
      p.push_back({0, 0, 0});
    }
    else {
      points(p, way->faces[i]);
      sample_open(way->faces[i]);
    }
    out.polygons.push_back(Polygon(n, p));
    if (way && in.edges[i].selected) {
      const V3 s = foot(i, 0), t = foot(i, 1);
      std::vector<V3> q{mix(s, far, a), mix(t, far, a)};
      points(q, way->chamfers[i]);
      sample_open(way->chamfers[i]);
      out.polygons.push_back(Polygon(cross(a, minus(t, s)), q));
    }
  }
  const auto closing = [&](const auto &outline, const double *normal_of) {
    std::vector<V3> p;
    points(p, outline);
    const Polygon f(vec(normal_of), p);
    for (size_t t = 1; t + 1 < p.size(); t++) {
      for (int i = 0; i <= 6; i++) {
        for (int j = 0; i + j <= 6; j++) {
          const V3 x = mix(mix(p[0], i / 6.0, minus(p[t], p[0])), j / 6.0, minus(p[t + 1], p[0]));
          if (f.has(f.flat(x))) {
            out.samples.push_back(x);
          }
        }
      }
    }
    out.polygons.push_back(f);
  };
  if (way && way->end.size() > 0) {
    closing(way->end, way->end_normal);
  }
  for (int i = 0; way && i < int(way->patch.size()); i++) {
    closing(way->patch[i].outline, way->patch[i].normal);
  }
  return out;
}

} // namespace chamfer_surface
