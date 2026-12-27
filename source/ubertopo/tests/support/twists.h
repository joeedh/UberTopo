#pragma once

/* Bars and plates made of bands of rectangles, the moves that bend them, and the volume, for the tests of
 * ops/triangulate. No coredcc. */

#include "ubertopo/ops/triangulate.h"
#include "ubertopo/topo/face_volume.h"

#include "turned.h"

#include <functional>
#include <utility>

namespace ops_test {

using Outline = std::vector<std::pair<double, double>>;
using Bend = std::function<V3(const V3 &)>;

constexpr double kPi = 3.14159265358979323846;

/* the outline (counter-clockwise) along z from 0 to @p height, in @p bands: ring j has the corners j * n .. */
inline Lists bar(const Outline &o, double height, int bands)
{
  Lists l;
  const uint32_t n = uint32_t(o.size());
  for (int j = 0; j <= bands; j++) {
    for (const auto &[x, y] : o) {
      l.points.push_back({x, y, height * j / bands});
    }
  }
  Face bottom, top;
  for (uint32_t i = 0; i < n; i++) {
    for (uint32_t j = 0; j < uint32_t(bands); j++) {
      const uint32_t p = j * n, next = (i + 1) % n;
      l.faces.push_back({p + i, p + next, p + n + next, p + n + i});
    }
    bottom.push_back(n - 1 - i);
    top.push_back(uint32_t(bands) * n + i);
  }
  l.faces.push_back(bottom);
  l.faces.push_back(top);
  return l;
}

/* centred on the axis */
inline Outline rectangle(double width, double depth)
{
  const double w = width / 2, d = depth / 2;
  return {{-w, -d}, {w, -d}, {w, d}, {-w, d}};
}
inline Outline regular(int sides, double radius)
{
  Outline o;
  for (int i = 0; i < sides; i++) {
    o.push_back({radius * std::cos(2 * kPi * i / sides), radius * std::sin(2 * kPi * i / sides)});
  }
  return o;
}
inline double area(const Outline &o)
{
  double a = 0;
  for (size_t i = 0; i < o.size(); i++) {
    const auto &p = o[i], &q = o[(i + 1) % o.size()];
    a += (p.first * q.second - p.second * q.first) / 2;
  }
  return a;
}

/* a square plate of n x n squares on each side, from z = 0 to @p thick */
inline Lists plate(int n, double size, double thick)
{
  Lists l;
  const auto at = [&](int s, int j, int i) { return uint32_t((s * (n + 1) + j) * (n + 1) + i); };
  for (int s = 0; s < 2; s++) {
    for (int j = 0; j <= n; j++) {
      for (int i = 0; i <= n; i++) {
        l.points.push_back({size * i / n, size * j / n, s * thick});
      }
    }
  }
  for (int j = 0; j < n; j++) {
    for (int i = 0; i < n; i++) {
      l.faces.push_back({at(1, j, i), at(1, j, i + 1), at(1, j + 1, i + 1), at(1, j + 1, i)});
      l.faces.push_back({at(0, j, i), at(0, j + 1, i), at(0, j + 1, i + 1), at(0, j, i + 1)});
    }
  }
  for (int i = 0; i < n; i++) {
    l.faces.push_back({at(0, 0, i), at(0, 0, i + 1), at(1, 0, i + 1), at(1, 0, i)});
    l.faces.push_back({at(0, n, i + 1), at(0, n, i), at(1, n, i), at(1, n, i + 1)});
    l.faces.push_back({at(0, i + 1, 0), at(0, i, 0), at(1, i, 0), at(1, i + 1, 0)});
    l.faces.push_back({at(0, i, n), at(0, i + 1, n), at(1, i + 1, n), at(1, i, n)});
  }
  return l;
}

/* round the z axis, by @p degrees at z = @p height and in proportion below */
inline Bend twist(double degrees, double height)
{
  return [=](const V3 &p) {
    const double a = degrees * kPi / 180 * p[2] / height, c = std::cos(a), s = std::sin(a);
    return V3{c * p[0] - s * p[1], s * p[0] + c * p[1], p[2]};
  };
}

inline double volume(const topo::Complex<double> &k)
{
  topo::Skeleton<double> sk(k);
  topo::FaceTess<double> tess;
  topo::SignedVolume<double> v;
  topo::BBox box;
  k.faces.for_each_live(
      [&](uint32_t f) { UT_CHECK(topo::add_face_volume<double>(k, topo::FaceRef(f), sk, tess, v, box)); });
  return v.approx / 6;
}

inline std::vector<topo::FaceRef> every_face(const topo::Complex<double> &k)
{
  std::vector<topo::FaceRef> out;
  k.faces.for_each_live([&](uint32_t f) { out.push_back(topo::FaceRef(f)); });
  return out;
}

inline topo::EditCode split(topo::Editor<double> &ed, const std::vector<topo::FaceRef> &fs, ops::TriangulateResult &r)
{
  return ops::triangulate<double>(ed, {fs.data(), fs.size()}, r);
}

/* move_all with set_positions_split */
inline topo::EditCode split_and_move(Made &m, topo::Editor<double> &ed, const Bend &to, ops::TriangulateResult &r)
{
  std::vector<topo::VertRef> vs;
  std::vector<topo::Editor<double>::Point> ps;
  m.k.verts.for_each_live([&](uint32_t v) {
    const auto &p = m.k.pos(topo::VertRef(v));
    vs.push_back(topo::VertRef(v));
    ps.push_back(point(to(V3{p[0], p[1], p[2]})));
  });
  return ops::set_positions_split<double>(ed, {vs.data(), vs.size()}, {ps.data(), ps.size()}, r);
}

} // namespace ops_test
