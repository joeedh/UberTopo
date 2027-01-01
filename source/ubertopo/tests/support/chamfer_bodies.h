#pragma once

/* Bodies for the tests of ops::chamfer, as lists of corners and faces, for all three coordinate types. */

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <vector>

#include "ubertopo/topo/builder.h"
#include "ubertopo/topo/edit/editor.h"
#include "ubertopo/topo/occupancy.h"
#include "ubertopo/topo/regions.h"

namespace chamfer_test {

using namespace ubertopo;
using D3 = std::array<double, 3>;
using ident::PersistentId;

inline D3 sub(const D3 &a, const D3 &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
inline D3 plus(const D3 &a, const D3 &b, double s = 1)
{
  return {a[0] + s * b[0], a[1] + s * b[1], a[2] + s * b[2]};
}
inline double dot(const D3 &a, const D3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
inline D3 cross(const D3 &a, const D3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double len(const D3 &a)
{
  return std::sqrt(dot(a, a));
}
inline D3 unit(const D3 &a)
{
  const double l = len(a);
  return {a[0] / l, a[1] / l, a[2] / l};
}

/* Faces look outwards. Each is a list of loops, the outer one first. */
struct Shape {
  std::vector<D3> verts;
  std::vector<std::vector<std::vector<uint32_t>>> faces;
};

/* A turn about a slanted axis and a shift, or any other map that keeps left and right. */
using Map = std::function<D3(const D3 &)>;

inline Map turned(double angle)
{
  const D3 n = unit({1, 2, 3});
  const double c = std::cos(angle), s = std::sin(angle);
  return [=](const D3 &p) {
    const D3 x = cross(n, p);
    const double d = dot(n, p) * (1 - c);
    return D3{p[0] * c + x[0] * s + n[0] * d + 3, p[1] * c + x[1] * s + n[1] * d - 2, p[2] * c + x[2] * s + n[2] * d + 5};
  };
}

/* Steps of the lattice per unit, so that a shape's numbers mean the same for all types. */
inline constexpr double kLatticeUnit = 1024;

template <geom::CoordType C> constexpr double unit_of()
{
  return std::is_same_v<C, geom::Lattice> ? kLatticeUnit : 1;
}

template <geom::CoordType C> geom::Point<C> to_point(const D3 &p)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return {C(std::llround(p[0] * kLatticeUnit)), C(std::llround(p[1] * kLatticeUnit)),
            C(std::llround(p[2] * kLatticeUnit))};
  }
  else {
    return {C(p[0]), C(p[1]), C(p[2])};
  }
}

/* In units, also on the lattice. */
template <geom::CoordType C> D3 place(const topo::Complex<C> &k, topo::VertRef v)
{
  const auto p = geom::to_double3<C>(k.pos(v));
  const double u = unit_of<C>();
  return {p[0] / u, p[1] / u, p[2] / u};
}

inline PersistentId vert_name(uint32_t i)
{
  return ident::derive(ident::tag::TestOnly, std::string_view("vertex"), i);
}
inline PersistentId face_name(uint32_t i)
{
  return ident::derive(ident::tag::TestOnly, std::string_view("face"), i);
}

struct BuildHow {
  Map map;
  bool projectable = false;
  /* these faces look inwards */
  std::function<bool(uint32_t)> inwards;
  std::function<uint8_t(uint32_t)> flags;
  /* given to both sides of each face */
  std::array<PersistentId, 2> hints;
};

/* With regions. The names of faces and vertices are face_name() and vert_name() of their indices. */
template <geom::CoordType C> bool build(const Shape &s, topo::Complex<C> &k, const BuildHow &how = {})
{
  topo::Builder<C> b;
  for (uint32_t i = 0; i < s.verts.size(); i++) {
    b.vertex(vert_name(i), to_point<C>(how.map ? how.map(s.verts[i]) : s.verts[i]));
  }
  for (uint32_t f = 0; f < s.faces.size(); f++) {
    std::vector<uint32_t> keys, sizes;
    const bool turn = how.inwards && how.inwards(f);
    for (std::vector<uint32_t> loop : s.faces[f]) {
      if (turn) {
        std::reverse(loop.begin(), loop.end());
      }
      keys.insert(keys.end(), loop.begin(), loop.end());
      sizes.push_back(uint32_t(loop.size()));
    }
    b.face(face_name(f), std::span<const uint32_t>(keys), std::span<const uint32_t>(sizes), how.hints[turn],
           how.hints[!turn], how.flags ? how.flags(f) : uint8_t(0));
  }
  topo::BuildPolicy policy;
  policy.allow_projectable_faces = how.projectable;
  topo::BuildReport br;
  topo::RegionReport rr;
  return b.build(k, br, policy) && topo::build_regions(k, rr);
}

/* The solid between z = 0 and z = height over a polygon, counter-clockwise seen from above. With a top smaller than the
 * bottom by @p taper it is a pyramid's lower part. */
inline Shape prism(const std::vector<std::array<double, 2>> &polygon, double height, double taper = 1)
{
  Shape s;
  const uint32_t n = uint32_t(polygon.size());
  for (const auto &p : polygon) {
    s.verts.push_back({p[0], p[1], 0});
  }
  for (const auto &p : polygon) {
    s.verts.push_back({p[0] * taper, p[1] * taper, height});
  }
  std::vector<uint32_t> top, bottom;
  for (uint32_t i = 0; i < n; i++) {
    top.push_back(n + i);
    bottom.push_back(n - 1 - i);
    s.faces.push_back({{i, (i + 1) % n, n + (i + 1) % n, n + i}});
  }
  s.faces.push_back({top});
  s.faces.push_back({bottom});
  return s;
}

inline Shape box(double x, double y, double z)
{
  return prism({{0, 0}, {x, 0}, {x, y}, {0, y}}, z);
}

inline Shape pyramid(int sides, double radius, double height)
{
  Shape s;
  std::vector<uint32_t> bottom;
  for (int i = 0; i < sides; i++) {
    const double a = 2 * 3.14159265358979323846 * i / sides + 0.3;
    s.verts.push_back({radius * std::cos(a), radius * std::sin(a), 0});
    bottom.push_back(uint32_t(sides - 1 - i));
  }
  s.verts.push_back({0, 0, height});
  for (uint32_t i = 0; i < uint32_t(sides); i++) {
    s.faces.push_back({{i, (i + 1) % uint32_t(sides), uint32_t(sides)}});
  }
  s.faces.push_back({bottom});
  return s;
}

/* A house with a gabled roof whose ridge runs along x. */
inline Shape house()
{
  Shape s;
  s.verts = {{0, 0, 0}, {8, 0, 0}, {8, 6, 0}, {0, 6, 0}, {0, 0, 4}, {8, 0, 4}, {8, 6, 4}, {0, 6, 4}, {0, 3, 7}, {8, 3, 7}};
  s.faces = {{{0, 1, 5, 4}}, {{2, 3, 7, 6}}, {{1, 2, 6, 9, 5}}, {{3, 0, 4, 8, 7}},
             {{4, 5, 9, 8}}, {{6, 7, 8, 9}}, {{3, 2, 1, 0}}};
  return s;
}

/* The convex hull of points of which no four near its surface lie in one plane. */
inline Shape hull(const std::vector<D3> &pts)
{
  Shape s;
  std::map<uint32_t, uint32_t> at;
  const uint32_t n = uint32_t(pts.size());
  for (uint32_t a = 0; a < n; a++) {
    for (uint32_t b = a + 1; b < n; b++) {
      for (uint32_t c = b + 1; c < n; c++) {
        const D3 normal = cross(sub(pts[b], pts[a]), sub(pts[c], pts[a]));
        int above = 0, below = 0;
        for (uint32_t d = 0; d < n; d++) {
          if (d != a && d != b && d != c) {
            (dot(normal, sub(pts[d], pts[a])) > 0 ? above : below)++;
          }
        }
        if (above > 0 && below > 0) {
          continue;
        }
        std::vector<uint32_t> loop;
        for (const uint32_t v : above == 0 ? std::array{a, b, c} : std::array{a, c, b}) {
          const auto [it, isnew] = at.emplace(v, uint32_t(s.verts.size()));
          if (isnew) {
            s.verts.push_back(pts[v]);
          }
          loop.push_back(it->second);
        }
        s.faces.push_back({loop});
      }
    }
  }
  return s;
}

inline Shape random_hull(std::mt19937 &rng, int points)
{
  std::vector<D3> pts;
  for (int i = 0; i < points; i++) {
    D3 p;
    do {
      for (double &x : p) {
        x = double(rng() % 2049) / 1024.0 - 1;
      }
    } while (len(p) < 0.3 || len(p) > 1);
    p = unit(p);
    for (double &x : p) {
      x = std::round(x * 8 * 1024) / 1024;
    }
    pts.push_back(p);
  }
  return hull(pts);
}

/* A body made of cells of @p size. Faces in one plane that touch along an edge are one, also with holes. Empty if a face
 * would touch itself in a corner, or if nothing is full. */
inline std::optional<Shape> cells(const std::array<int, 3> &n, const std::function<bool(int, int, int)> &full, double size)
{
  using P = std::array<int, 3>;
  const auto at = [&](const P &c) {
    for (size_t i = 0; i < 3; i++) {
      if (c[i] < 0 || c[i] >= n[i]) {
        return false;
      }
    }
    return full(c[0], c[1], c[2]);
  };
  std::vector<std::vector<std::vector<P>>> faces; /* loops with all grid points */
  for (size_t a = 0; a < 3; a++) {
    const size_t u = (a + 1) % 3, v = (a + 2) % 3;
    for (int level = 0; level <= n[a]; level++) {
      for (const bool up : {false, true}) {
        std::set<std::array<int, 2>> squares;
        for (int i = 0; i < n[u]; i++) {
          for (int j = 0; j < n[v]; j++) {
            P lo{}, hi{};
            lo[a] = level - 1, hi[a] = level;
            lo[u] = hi[u] = i;
            lo[v] = hi[v] = j;
            if (up ? at(lo) && !at(hi) : at(hi) && !at(lo)) {
              squares.insert({i, j});
            }
          }
        }
        while (!squares.empty()) {
          std::vector<std::array<int, 2>> todo = {*squares.begin()};
          squares.erase(squares.begin());
          std::map<std::array<int, 2>, std::array<int, 2>> next; /* the outline, counter-clockwise in (u, v) */
          std::set<std::array<std::array<int, 2>, 2>> sides;
          while (!todo.empty()) {
            const auto [i, j] = todo.back();
            todo.pop_back();
            const std::array<int, 2> c[4] = {{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}};
            for (int e = 0; e < 4; e++) {
              if (!sides.erase({c[(e + 1) % 4], c[e]})) {
                sides.insert({c[e], c[(e + 1) % 4]});
              }
            }
            for (const std::array<int, 2> &o :
                 {std::array{i + 1, j}, std::array{i - 1, j}, std::array{i, j + 1}, std::array{i, j - 1}})
            {
              if (squares.erase(o)) {
                todo.push_back(o);
              }
            }
          }
          for (const auto &[p, q] : sides) {
            if (!next.emplace(p, q).second) {
              return {};
            }
          }
          std::vector<std::pair<double, std::vector<P>>> loops;
          while (!next.empty()) {
            std::vector<P> loop;
            double area = 0;
            auto it = next.begin();
            while (it != next.end()) {
              const auto [p, q] = *it;
              P x{};
              x[a] = level, x[u] = p[0], x[v] = p[1];
              loop.push_back(x);
              area += p[0] * q[1] - p[1] * q[0];
              next.erase(it);
              it = next.find(q);
            }
            if (!up) {
              std::reverse(loop.begin(), loop.end());
            }
            loops.emplace_back(-area, loop);
          }
          std::sort(loops.begin(), loops.end());
          faces.emplace_back();
          for (auto &[area, loop] : loops) {
            faces.back().push_back(loop);
          }
        }
      }
    }
  }
  if (faces.empty()) {
    return {};
  }
  /* a point is a corner if some outline turns there */
  std::map<P, uint32_t> corners;
  Shape s;
  for (const auto &face : faces) {
    for (const auto &loop : face) {
      for (size_t i = 0; i < loop.size(); i++) {
        const P &p = loop[(i + loop.size() - 1) % loop.size()], &q = loop[i], &r = loop[(i + 1) % loop.size()];
        if (std::array{q[0] - p[0], q[1] - p[1], q[2] - p[2]} != std::array{r[0] - q[0], r[1] - q[1], r[2] - q[2]} &&
            corners.emplace(q, uint32_t(s.verts.size())).second)
        {
          s.verts.push_back({q[0] * size, q[1] * size, q[2] * size});
        }
      }
    }
  }
  for (const auto &face : faces) {
    s.faces.emplace_back();
    for (const auto &loop : face) {
      std::vector<uint32_t> out;
      for (const P &p : loop) {
        if (const auto it = corners.find(p); it != corners.end()) {
          out.push_back(it->second);
        }
      }
      s.faces.back().push_back(out);
    }
  }
  return s;
}

inline Shape cells_of(const std::array<int, 3> &n, std::vector<std::array<int, 3>> list, double size)
{
  const std::set<std::array<int, 3>> set(list.begin(), list.end());
  return *cells(n, [&](int x, int y, int z) { return set.count({x, y, z}) > 0; }, size);
}

/* Divides the first face without holes that has both corners into two in one plane. False if there is none. */
inline bool divide(Shape &s, const D3 &from, const D3 &to)
{
  for (size_t f = 0; f < s.faces.size(); f++) {
    const std::vector<uint32_t> loop = s.faces[f][0];
    const auto at = [&](const D3 &p) {
      return size_t(std::find_if(loop.begin(), loop.end(), [&](uint32_t v) { return s.verts[v] == p; }) - loop.begin());
    };
    const size_t a = at(from), b = at(to);
    if (a == loop.size() || b == loop.size() || s.faces[f].size() != 1) {
      continue;
    }
    std::vector<uint32_t> half[2];
    for (int i = 0; i < 2; i++) {
      const size_t first = i ? b : a, last = i ? a : b;
      for (size_t j = first; j != last; j = (j + 1) % loop.size()) {
        half[i].push_back(loop[j]);
      }
      half[i].push_back(loop[last]);
    }
    s.faces[f] = {half[0]};
    s.faces.push_back({half[1]});
    return true;
  }
  return false;
}

/* Puts a vertex on every edge that goes through @p p. */
inline void insert(Shape &s, const D3 &p)
{
  if (std::find(s.verts.begin(), s.verts.end(), p) != s.verts.end()) {
    return;
  }
  s.verts.push_back(p);
  for (auto &face : s.faces) {
    for (std::vector<uint32_t> &loop : face) {
      for (size_t i = 0; i < loop.size(); i++) {
        const D3 &a = s.verts[loop[i]], &b = s.verts[loop[(i + 1) % loop.size()]];
        if (len(sub(a, p)) + len(sub(p, b)) < len(sub(a, b)) + 1e-9) {
          loop.insert(loop.begin() + long(i) + 1, uint32_t(s.verts.size() - 1));
          break;
        }
      }
    }
  }
}

/* Divides a face by an edge between two places on its border. */
inline bool cut(Shape &s, const D3 &from, const D3 &to)
{
  insert(s, from);
  insert(s, to);
  return divide(s, from, to);
}

/* The faces in this order. Faces that aren't named are left out, and so are vertices without a face. If two lists start with
 * the same faces, these and their vertices have the same names in both. */
inline Shape only_faces(const Shape &s, const std::vector<uint32_t> &faces)
{
  Shape out;
  std::map<uint32_t, uint32_t> now;
  for (const uint32_t f : faces) {
    out.faces.push_back(s.faces[f]);
    for (std::vector<uint32_t> &loop : out.faces.back()) {
      for (uint32_t &v : loop) {
        const auto [it, added] = now.emplace(v, uint32_t(out.verts.size()));
        if (added) {
          out.verts.push_back(s.verts[v]);
        }
        v = it->second;
      }
    }
  }
  return out;
}

/* An open sheet: the shape without these faces. */
inline Shape without(const Shape &s, const std::vector<uint32_t> &faces)
{
  std::vector<uint32_t> left;
  for (uint32_t f = 0; f < s.faces.size(); f++) {
    if (std::find(faces.begin(), faces.end(), f) == faces.end()) {
      left.push_back(f);
    }
  }
  return only_faces(s, left);
}

/* Both shapes together. Places that both have become one vertex. The first one's faces and vertices keep their names. */
inline Shape joined(Shape a, const Shape &b)
{
  std::vector<uint32_t> now;
  for (const D3 &p : b.verts) {
    uint32_t at = 0;
    while (at < a.verts.size() && len(sub(a.verts[at], p)) > 1e-9) {
      at++;
    }
    if (at == a.verts.size()) {
      a.verts.push_back(p);
    }
    now.push_back(at);
  }
  for (const auto &face : b.faces) {
    a.faces.push_back(face);
    for (std::vector<uint32_t> &loop : a.faces.back()) {
      for (uint32_t &v : loop) {
        v = now[v];
      }
    }
  }
  return a;
}

/* A box with its front at y = 0, its top at z = 5, and a vertex at (4, 0, 5) in the middle of the edge between them. From
 * there, edges divide the top, ending at these x on its back, and the front, ending at these x on its bottom. */
inline Shape box_in_line(const std::vector<double> &back = {}, const std::vector<double> &bottom = {}, double height = 5)
{
  Shape s = box(8, 6, height);
  const D3 v{4, 0, height};
  insert(s, v);
  for (const double x : back) {
    cut(s, v, {x, 6, height});
  }
  for (const double x : bottom) {
    cut(s, v, {x, 0, 0});
  }
  return s;
}

} // namespace chamfer_test
