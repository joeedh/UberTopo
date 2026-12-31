#pragma once

/** \file
 * From a model to the triangles of its surface, by manifold dual contouring on equal cells
 * (docs/plans/2026-12-30-implicit-mesher.md). */

#include <cstdint>

#include "ubertopo/implicit/eval/graph.h"
#include "ubertopo/implicit/mesh/triangle_mesh.h"

namespace ubertopo::implicit {

struct MeshOptions {
  double lo[3], hi[3]; /* the space of the model, in its units. What reaches out of it is cut off */
  double cell = 0;     /* the edge of a cell, in the model's units */
  double meters_per_unit = 1;
  int threads = 1; /* the result doesn't depend on it */
  int64_t most_triangles = 1'000'000;
};

struct MeshReport {
  /** The surface reached the border of its space and was closed there. */
  bool cut_off_at_box = false;
};

struct MeshFault {
  enum class Kind : uint8_t {
    none,
    empty_space, /* hi isn't above lo on each axis, or a number of the space isn't finite */
    cell_too_small,
    cell_too_large,
    too_far, /* from the origin, for the grid of a body */
    grid_too_large,
    too_many_blocks,
    too_many_triangles,
    nothing_there,
    not_a_number,
  };
  Kind kind = Kind::none;
  double at[3] = {}; /* the place, in the model's units. Only for not_a_number */
  double cell = 0;   /* about the smallest that would fit, in the model's units. Only for too_many_triangles */

  explicit operator bool() const
  {
    return kind != Kind::none;
  }
  /** One sentence for the user, without the numbers above. */
  const char *message() const;
};

/** Steps 1 to 4 of the plan: the mesh before the rounding. False if there is a fault, and then @p mesh is empty.
 *
 * The coordinates of its vertices are in cells from grid_origin() (divide.h). No triangle has an owner yet. */
bool make_contour(const Model &model, const MeshOptions &options, ContourMesh &mesh, MeshReport &report,
                  MeshFault &fault);

} // namespace ubertopo::implicit
