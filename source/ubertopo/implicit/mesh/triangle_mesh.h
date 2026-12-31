#pragma once

/** \file
 * The triangles of an implicit surface, before and after the rounding to the grid. */

#include <cstdint>

#include "litestl/util/vector.h"
#include "ubertopo/geom/coord.h"

namespace ubertopo::implicit {

namespace util = litestl::util;

/** Closed and manifold: each side lies in two triangles, in opposite directions, and the triangles at a vertex form one
 * fan. Seen from outside, the corners run counterclockwise. */
template <typename Point> struct TriangleMeshOf {
  util::Vector<Point> vertices;
  util::Vector<uint32_t> corners; /* 3 for each triangle */

  /* Where a vertex and a triangle come from: a cell and one of its cycles, or a grid edge and one half of its quad.
   * They are different for all vertices, and for all triangles. They stay the same if the model changes elsewhere. */
  util::Vector<uint64_t> vertex_keys, face_keys;

  util::Vector<int32_t> owner; /* the part of each triangle, or -1 */

  size_t triangle_count() const
  {
    return corners.size() / 3;
  }
};

/** In cells, from the corner of the grid. */
struct CellPoint {
  double at[3];
};

using ContourMesh = TriangleMeshOf<CellPoint>;
using TriangleMesh = TriangleMeshOf<geom::Point<geom::Lattice>>;

} // namespace ubertopo::implicit
