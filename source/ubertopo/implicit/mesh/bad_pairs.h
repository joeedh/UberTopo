#pragma once

/** \file
 * Faults of a rounded mesh: triangles that meet where they shouldn't, and triangles whose corners lie on one line. All
 * answers are exact. */

#include <compare>
#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/implicit/mesh/triangle_mesh.h"
#include "ubertopo/topo/triangle_apart.h"
#include "ubertopo/topo/triangle_tree.h"

namespace ubertopo::implicit {

using GridPoint = geom::Point<geom::Lattice>;

/** A triangle with what the test for a pair needs. */
struct GridTriangle {
  topo::vdetail::QuickTri quick; /* its p are the corners, exactly, and its v the numbers of the vertices */
  topo::TriangleTree::Box box;
  bool collapsed; /* all corners lie on one line */

  GridTriangle() = default;
  GridTriangle(const GridPoint &a, const GridPoint &b, const GridPoint &c, const uint32_t *vertices);
  GridTriangle(const TriangleMesh &mesh, uint32_t triangle);

  GridPoint corner(int i) const
  {
    const double *p = quick.p[i % 3];
    return GridPoint(geom::Lattice(int64_t(p[0])), geom::Lattice(int64_t(p[1])), geom::Lattice(int64_t(p[2])));
  }
};

/** Whether the two have a common point besides the corners and the side that they share. Vertices are the same if their
 * numbers are. A collapsed triangle never meets anything here, as it is a fault by itself. */
bool meet_wrongly(const GridTriangle &a, const GridTriangle &b);

struct BadPair {
  uint32_t first, second; /* first < second */
  auto operator<=>(const BadPair &) const = default;
};

struct MeshFaults {
  util::Vector<uint32_t> collapsed; /* sorted, as the pairs are */
  util::Vector<BadPair> pairs;

  bool none() const
  {
    return collapsed.size() == 0 && pairs.size() == 0;
  }
};

/** Searches the whole mesh, but for the triangles with a mark in @p gone. Afterwards @p tree has all others that aren't
 * collapsed: triangle t has the name (t, 0). */
void find_faults(const TriangleMesh &mesh, const util::Vector<uint8_t> &gone, topo::TriangleTree &tree,
                 MeshFaults &out);

/** Where the first fault lies, in grid steps, and how many there are within two cells of it. */
struct FaultPlace {
  double at[3] = {0, 0, 0};
  uint32_t count = 0;
};

/** There must be a fault. @p cell: grid steps in a cell. */
FaultPlace first_place(const TriangleMesh &mesh, const MeshFaults &faults, double cell);

} // namespace ubertopo::implicit
