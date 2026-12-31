#pragma once

/** \file
 * What the tests of implicit/mesh check about any mesh: whether it is closed and manifold, its pieces and volume. */

#include <algorithm>
#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/mesh/triangle_mesh.h"

namespace implicit_test {

using litestl::util::Vector;
using ubertopo::implicit::ContourMesh;

struct Topology {
  int64_t bad_sides = 0;    /* that don't lie in two triangles in opposite directions */
  int64_t bad_vertices = 0; /* whose triangles aren't one fan */
  int64_t pieces = 0;
  int64_t euler = 0; /* vertices - sides + triangles */

  bool manifold() const
  {
    return bad_sides == 0 && bad_vertices == 0;
  }
};

/** Sets of numbers that are joined. */
class Sets {
public:
  explicit Sets(int count)
  {
    parent_.resize(size_t(count));
    for (int i = 0; i < count; i++) {
      parent_[i] = i;
    }
  }
  int root(int a)
  {
    while (parent_[a] != a) {
      a = parent_[a] = parent_[parent_[a]];
    }
    return a;
  }
  void join(int a, int b)
  {
    parent_[root(a)] = root(b);
  }

private:
  Vector<int> parent_;
};

template <typename Point> Topology topology(const ubertopo::implicit::TriangleMeshOf<Point> &mesh)
{
  struct Side {
    uint32_t from, to;
    int corner; /* where it begins */
  };
  Topology found;
  const int corners = int(mesh.corners.size()), vertices = int(mesh.vertices.size());
  const auto next = [](int c) { return c % 3 == 2 ? c - 2 : c + 1; };
  Vector<Side> sides;
  for (int c = 0; c < corners; c++) {
    sides.append({mesh.corners[c], mesh.corners[next(c)], c});
  }
  const auto order = [](const Side &a, const Side &b) { return a.from != b.from ? a.from < b.from : a.to < b.to; };
  std::sort(sides.data(), sides.data() + corners, order);

  /* Corners of triangles that share a side at a vertex are joined, so each fan is one set. */
  Sets fans(corners), pieces(vertices);
  for (int i = 0; i < corners; i++) {
    const Side &s = sides[i];
    pieces.join(int(s.from), int(s.to));
    const Side back{s.to, s.from, 0};
    const Side *twin = std::lower_bound(sides.data(), sides.data() + corners, back, order);
    const bool again = i && !order(sides[i - 1], s);
    if (again || twin == sides.data() + corners || order(back, *twin)) {
      found.bad_sides++;
      continue;
    }
    fans.join(s.corner, next(twin->corner));
  }
  Vector<int> fan_count;
  fan_count.resize(size_t(vertices));
  for (int c = 0; c < corners; c++) {
    fan_count[int(mesh.corners[c])] += fans.root(c) == c;
  }
  for (int v = 0; v < vertices; v++) {
    found.bad_vertices += fan_count[v] != 1;
    found.pieces += pieces.root(v) == v;
  }
  found.euler = int64_t(vertices) - corners / 2 + corners / 3;
  return found;
}

/** In cells. Positive if the triangles face outward. */
inline double volume(const ContourMesh &mesh)
{
  double sum = 0;
  const double *o = mesh.vertices[0].at; /* keeps the numbers small */
  for (int t = 0; t < int(mesh.triangle_count()); t++) {
    double p[3][3];
    for (int i = 0; i < 3; i++) {
      for (int a = 0; a < 3; a++) {
        p[i][a] = mesh.vertices[int(mesh.corners[3 * t + i])].at[a] - o[a];
      }
    }
    sum += p[0][0] * (p[1][1] * p[2][2] - p[1][2] * p[2][1]) + p[0][1] * (p[1][2] * p[2][0] - p[1][0] * p[2][2]) +
           p[0][2] * (p[1][0] * p[2][1] - p[1][1] * p[2][0]);
  }
  return sum / 6;
}

} // namespace implicit_test
