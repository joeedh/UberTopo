/* The exact test for two triangles of a rounded mesh, and the search through all of them. */

#include "ubertopo/implicit/mesh/bad_pairs.h"

#include <algorithm>
#include <cmath>

#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/tri_meet.h"

namespace ubertopo::implicit {

using geom::Lattice;
using Box = topo::TriangleTree::Box;

/** Differences of coordinates are at most 2^27, so the products stay below 2^55. */
static bool on_one_line(const GridPoint &a, const GridPoint &b, const GridPoint &c)
{
  int64_t u[3], v[3];
  for (int i = 0; i < 3; i++) {
    u[i] = b[i].raw - a[i].raw;
    v[i] = c[i].raw - a[i].raw;
  }
  return u[1] * v[2] == u[2] * v[1] && u[2] * v[0] == u[0] * v[2] && u[0] * v[1] == u[1] * v[0];
}

GridTriangle::GridTriangle(const GridPoint &a, const GridPoint &b, const GridPoint &c, const uint32_t *vertices)
    : collapsed(on_one_line(a, b, c))
{
  const GridPoint *at[3] = {&a, &b, &c};
  for (int i = 0; i < 3; i++) {
    quick.v[i] = vertices[i];
    quick.side[i] = 0; /* every side belongs to two triangles, so two with two common corners may meet there */
    for (int k = 0; k < 3; k++) {
      quick.p[i][k] = double((*at[i])[k].raw);
    }
  }
  quick.set_normal();
  for (int k = 0; k < 3; k++) {
    box.lo[k] = std::min({quick.p[0][k], quick.p[1][k], quick.p[2][k]});
    box.hi[k] = std::max({quick.p[0][k], quick.p[1][k], quick.p[2][k]});
  }
}

GridTriangle::GridTriangle(const TriangleMesh &mesh, uint32_t triangle)
    : GridTriangle(mesh.vertices[mesh.corners[3 * triangle]], mesh.vertices[mesh.corners[3 * triangle + 1]],
                   mesh.vertices[mesh.corners[3 * triangle + 2]], &mesh.corners[3 * triangle])
{
}

/** Whether all corners of @p b that @p a doesn't have are strictly on one side of a's plane. */
static bool beside(const GridTriangle &a, const GridTriangle &b)
{
  const GridPoint p = a.corner(0), q = a.corner(1), r = a.corner(2);
  int side = 0;
  for (int i = 0; i < 3; i++) {
    if (a.quick.has(b.quick.v[i])) {
      continue;
    }
    const int s = geom::vol3<Lattice>(p, q, r, b.corner(i));
    if (s == 0 || s == -side) {
      return false;
    }
    side = s;
  }
  return side != 0;
}

bool meet_wrongly(const GridTriangle &a, const GridTriangle &b)
{
  if (a.collapsed || b.collapsed || topo::vdetail::surely_apart(a.quick, b.quick)) {
    return false;
  }
  int shared = 0, at_a = 0, at_b = 0;    /* the last common corner */
  int left_a = 0 + 1 + 2, left_b = left_a; /* with two common corners: the other one */
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      if (a.quick.v[i] == b.quick.v[j]) {
        shared++;
        at_a = i;
        at_b = j;
        left_a -= i;
        left_b -= j;
      }
    }
  }
  if (shared == 3) {
    return true;
  }
  if (beside(a, b) || beside(b, a)) {
    return false;
  }
  if (shared == 2) {
    /* Both lie in one plane, or the other corner would be beside it. They overlap if they are on the same side of the
     * common one. */
    const GridPoint s = a.corner(left_a + 1), t = a.corner(left_a + 2), other = a.corner(left_a);
    const int axis = geom::tri_meet_detail::plane_axis<Lattice>(s, t, other);
    return geom::orient2d_proj<Lattice>(s, t, other, axis) == geom::orient2d_proj<Lattice>(s, t, b.corner(left_b), axis);
  }
  const GridPoint p[3] = {a.corner(at_a), a.corner(at_a + 1), a.corner(at_a + 2)};
  const GridPoint q[3] = {b.corner(at_b), b.corner(at_b + 1), b.corner(at_b + 2)};
  if (shared == 1) {
    /* What they have in common is convex. If it is more than the corner, it reaches the side opposite to the corner in
     * one of them. */
    return geom::segment_triangle_meet<Lattice>(p[1], p[2], q[0], q[1], q[2]) ||
           geom::segment_triangle_meet<Lattice>(q[1], q[2], p[0], p[1], p[2]);
  }
  return geom::triangles_meet<Lattice>(p, q);
}

void find_faults(const TriangleMesh &mesh, const util::Vector<uint8_t> &gone, topo::TriangleTree &tree, MeshFaults &out)
{
  out.collapsed.clear();
  out.pairs.clear();
  tree = topo::TriangleTree();
  const uint32_t count = uint32_t(mesh.triangle_count());
  util::Vector<GridTriangle> all;
  all.ensure_capacity(count);
  tree.reserve(count);
  for (uint32_t t = 0; t < count; t++) {
    all.append(GridTriangle(mesh, t));
    if (gone[t]) {
      continue;
    }
    if (all.last().collapsed) {
      out.collapsed.append(t);
    }
    else {
      tree.add(all.last().box, t, 0);
    }
  }
  tree.build();
  tree.pairs([&](const topo::TriangleTree::Entry &a, const topo::TriangleTree::Entry &b) {
    if (meet_wrongly(all[a.face], all[b.face])) {
      out.pairs.append({std::min(a.face, b.face), std::max(a.face, b.face)});
    }
  });
  std::sort(out.pairs.begin(), out.pairs.end());
}

FaultPlace first_place(const TriangleMesh &mesh, const MeshFaults &faults, double cell)
{
  FaultPlace place;
  /* A fault lies in the middle of what the boxes of its triangles have in common. */
  const auto add = [&](uint32_t s, uint32_t t) {
    const Box a = GridTriangle(mesh, s).box, b = GridTriangle(mesh, t).box;
    double at[3];
    bool near = true;
    for (int k = 0; k < 3; k++) {
      at[k] = (std::max(a.lo[k], b.lo[k]) + std::min(a.hi[k], b.hi[k])) / 2;
      near = near && std::fabs(at[k] - place.at[k]) <= 2 * cell;
    }
    if (place.count == 0) {
      std::copy(at, at + 3, place.at);
    }
    place.count += place.count == 0 || near;
  };
  for (const uint32_t t : faults.collapsed) {
    add(t, t);
  }
  for (const BadPair &p : faults.pairs) {
    add(p.first, p.second);
  }
  return place;
}

} // namespace ubertopo::implicit
