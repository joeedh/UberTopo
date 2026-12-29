#pragma once

/** \file
 * Which table each part of what a block shows comes from (docs/plans/2026-12-29-parts-in-each-other.md, stage 1;
 * docs/design/procedural-generated-block.md, "The table of a part").
 *
 * - A part's table is PlacedBody::table: `fence posts` in an assembly, or the name of the output that gives the part.
 * - The names are of one block and not of the mesh. Blocks can share a mesh although their outputs have other names,
 *   because the name of an output isn't in the results from which the mesh is made.
 * - They go by the id, the body and the matrix of a placement, which is what the mesh goes by. The id alone wouldn't do:
 *   every body that isn't placed has the null id. */

#include "ubertopo/shape/draw/placed_mesh.h"

#include <span>
#include <string_view>

namespace ubertopo::dcc {

/** Doesn't change after it is made. */
class GeneratedTables {
public:
  /** For the placements of @p mesh, which shows @p bodies. Another run can have made the mesh: then it has other objects
   * with the same content, which is compared where the id and the matrix leave a doubt.
   *
   * If a placement is among the bodies more than once, the first one counts. */
  GeneratedTables(std::span<const shape::PlacedBody> bodies, const shape::PlacedMesh &mesh);

  /** By the place in PlacedMesh::placements, those of wires too. Empty if the mesh has no such place. */
  std::string_view table(size_t placement) const;

  /** An estimate of the memory. */
  int64_t bytes() const;

private:
  /** For each placement a place in texts_, or -1. */
  proc::Vector<int> of_placement_;
  /** Each different name once. */
  proc::Vector<proc::string> texts_;
};

} // namespace ubertopo::dcc
