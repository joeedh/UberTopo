#pragma once

/* Closed meshes for the tests of implicit/mesh, in cells like those of the mesher. */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <utility>
#include <vector>

#include "litestl/math/detmath.h"
#include "splitmix64.h"
#include "ubertopo/implicit/mesh/clean.h"

namespace implicit_test {

using litestl::test::SplitMix64;
using ubertopo::implicit::ContourMesh;
using ubertopo::implicit::GridPoint;
using ubertopo::implicit::TriangleMesh;

struct At {
  double x, y, z;
};

inline void add_vertex(ContourMesh &mesh, const At &p)
{
  mesh.vertices.append({{p.x, p.y, p.z}});
  mesh.vertex_keys.append(1000 + 7 * uint64_t(mesh.vertices.size()));
}

inline void add_triangle(ContourMesh &mesh, uint32_t a, uint32_t b, uint32_t c, int32_t owner)
{
  for (const uint32_t v : {a, b, c}) {
    mesh.corners.append(v);
  }
  mesh.face_keys.append(5000 + 3 * uint64_t(mesh.face_keys.size()));
  mesh.owner.append(owner);
}

/** A ball, from an octahedron whose triangles are divided in four @p times over. A hollow faces inward. */
inline void add_ball(ContourMesh &mesh, const At &center, double radius, int times, bool hollow = false)
{
  struct Corner {
    double p[3];
  };
  std::vector<Corner> at = {{{1, 0, 0}}, {{-1, 0, 0}}, {{0, 1, 0}}, {{0, -1, 0}}, {{0, 0, 1}}, {{0, 0, -1}}};
  using Three = std::vector<uint32_t>;
  std::vector<Three> triangles = {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}};
  for (; times > 0; times--) {
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> middles;
    const auto middle = [&](uint32_t a, uint32_t b) {
      const auto [it, fresh] = middles.insert({{std::min(a, b), std::max(a, b)}, uint32_t(at.size())});
      if (fresh) {
        Corner c;
        double length = 0;
        for (int k = 0; k < 3; k++) {
          c.p[k] = at[a].p[k] + at[b].p[k];
          length += c.p[k] * c.p[k];
        }
        for (double &x : c.p) {
          x /= std::sqrt(length);
        }
        at.push_back(c);
      }
      return it->second;
    };
    std::vector<Three> finer;
    for (const Three &t : triangles) {
      const uint32_t x = middle(t[0], t[1]), y = middle(t[1], t[2]), z = middle(t[2], t[0]);
      finer.insert(finer.end(), {{t[0], x, z}, {x, t[1], y}, {z, y, t[2]}, {x, y, z}});
    }
    triangles = finer;
  }
  const uint32_t first = uint32_t(mesh.vertices.size());
  for (const Corner &c : at) {
    add_vertex(mesh, {center.x + radius * c.p[0], center.y + radius * c.p[1], center.z + radius * c.p[2]});
  }
  for (const Three &t : triangles) {
    add_triangle(mesh, first + t[0], first + t[hollow ? 2 : 1], first + t[hollow ? 1 : 2], int32_t(first % 5));
  }
}

/** Two layers of m x n unit squares, @p gap apart, closed at the border. The surface between them is a thin sheet. */
inline void add_sheet(ContourMesh &mesh, const At &corner, int m, int n, double gap, double slope)
{
  const uint32_t first = uint32_t(mesh.vertices.size());
  const auto vertex = [&](int i, int j, int top) { return first + uint32_t(2 * (i * (n + 1) + j) + top); };
  for (int i = 0; i <= m; i++) {
    for (int j = 0; j <= n; j++) {
      for (int top = 0; top < 2; top++) {
        add_vertex(mesh, {corner.x + i, corner.y + j, corner.z + slope * (i + .6 * j) + top * gap});
      }
    }
  }
  const auto quad = [&](uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    add_triangle(mesh, a, b, c, 1);
    add_triangle(mesh, a, c, d, 1);
  };
  for (int i = 0; i < m; i++) {
    for (int j = 0; j < n; j++) {
      quad(vertex(i, j, 1), vertex(i + 1, j, 1), vertex(i + 1, j + 1, 1), vertex(i, j + 1, 1));
      quad(vertex(i, j, 0), vertex(i, j + 1, 0), vertex(i + 1, j + 1, 0), vertex(i + 1, j, 0));
    }
  }
  for (int i = 0; i < m; i++) {
    quad(vertex(i, 0, 0), vertex(i + 1, 0, 0), vertex(i + 1, 0, 1), vertex(i, 0, 1));
    quad(vertex(i + 1, n, 0), vertex(i, n, 0), vertex(i, n, 1), vertex(i + 1, n, 1));
  }
  for (int j = 0; j < n; j++) {
    quad(vertex(m, j, 0), vertex(m, j + 1, 0), vertex(m, j + 1, 1), vertex(m, j, 1));
    quad(vertex(0, j + 1, 0), vertex(0, j, 0), vertex(0, j, 1), vertex(0, j + 1, 1));
  }
}

/** A ring with a square section: one piece with a tunnel. Its corners are spread along the ring. */
inline void add_ring(ContourMesh &mesh, const At &center, double radius, double half, int steps)
{
  const uint32_t first = uint32_t(mesh.vertices.size());
  for (int i = 0; i < steps; i++) {
    double sine, cosine;
    litestl::math::detmath::sincos(2 * 3.14159265358979323846 * i / steps, &sine, &cosine);
    for (int j = 0; j < 4; j++) {
      const double r = radius + (j == 0 || j == 3 ? half : -half), z = j < 2 ? half : -half;
      add_vertex(mesh, {center.x + r * cosine, center.y + r * sine, center.z + z});
    }
  }
  for (int i = 0; i < steps; i++) {
    for (int j = 0; j < 4; j++) {
      const uint32_t a = first + uint32_t(4 * i + j), b = first + uint32_t(4 * ((i + 1) % steps) + j);
      const uint32_t c = first + uint32_t(4 * ((i + 1) % steps) + (j + 1) % 4), d = first + uint32_t(4 * i + (j + 1) % 4);
      add_triangle(mesh, a, b, c, 2);
      add_triangle(mesh, a, c, d, 2);
    }
  }
}

/** Moves a part of the vertices, each by up to @p size cells along each axis. */
inline void damage(ContourMesh &mesh, SplitMix64 &rng, double share, double size)
{
  for (auto &v : mesh.vertices) {
    if (rng.unit() < share) {
      for (double &x : v.at) {
        x += size * (2 * rng.unit() - 1);
      }
    }
  }
}

/** Vertices minus sides plus triangles, or -1000000 if a side isn't in two triangles in opposite directions, or if the
 * triangles at a vertex are more than one fan. */
template <typename Mesh> int euler(const Mesh &mesh)
{
  constexpr int kBroken = -1000000;
  std::map<std::pair<uint32_t, uint32_t>, uint32_t> next; /* around the first vertex of a side: the corner after it */
  std::map<uint32_t, uint32_t> corners;
  for (size_t t = 0; t < mesh.triangle_count(); t++) {
    for (int i = 0; i < 3; i++) {
      const uint32_t a = mesh.corners[3 * t + i], b = mesh.corners[3 * t + (i + 1) % 3], c = mesh.corners[3 * t + (i + 2) % 3];
      if (a == b || a >= uint32_t(mesh.vertices.size()) || !next.insert({{a, b}, c}).second) {
        return kBroken;
      }
      corners[a]++;
    }
  }
  if (corners.size() != size_t(mesh.vertices.size())) {
    return kBroken;
  }
  for (const auto &[v, count] : corners) {
    const uint32_t begin = next.lower_bound({v, 0})->first.second;
    uint32_t at = begin, steps = 0;
    do {
      const auto it = next.find({v, at});
      if (it == next.end()) {
        return kBroken;
      }
      at = it->second;
      steps++;
    } while (at != begin && steps <= count);
    if (steps != count) {
      return kBroken;
    }
  }
  return int(corners.size()) - int(next.size() / 2) + int(mesh.triangle_count());
}

} // namespace implicit_test
