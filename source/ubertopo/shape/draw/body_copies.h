#pragma once

/* Where the copies of bodies stand (body_mesh.h), as coredcc's InstanceList has it. coredcc isn't known here. A
 * mirrored placement gives a transform with a negative determinant. Who draws or picks it has to turn the triangles
 * round. */

#include "ubertopo/shape/draw/placed_mesh.h"

namespace ubertopo::shape {

struct BodyCopyList {
  /** Those of the PlacedMesh. */
  Vector<BodyKind, 1> kinds;
  /** Added to the position of every copy. In whole metres. */
  double origin[3] = {0, 0, 0};
  /** By copy: three rows of four numbers. The last of each row is the position. They take the points of a BodyMesh to
   * the metres of the PlacedMesh, less the origin. */
  Vector<float> transforms;
  /** By copy: a place in `kinds`. */
  Vector<uint32_t> kind;
  /** By copy: BodyCopy::key. */
  Vector<ident::PersistentId> keys;
  /** A hash of all that is above. Two lists with the same one can stand for each other.
   *
   * **The placements aren't part of it.** The same list can belong to a mesh in which they have moved, because there is
   * one body more elsewhere. So what leads from a copy to its placement is PlacedMesh::copies, and never this. */
  ident::PersistentId content;

  size_t count() const
  {
    return kind.size();
  }
  /** The memory it keeps, without the meshes of the kinds. */
  int64_t bytes() const;
};

/** Lists the copies of @p mesh, in the same order. @p origin: that of the wires they are listed with, or null, which
 * takes one near their middle. False, with a reason, if one is too far away for floats. */
bool build_body_copies(const PlacedMesh &mesh, const double *origin, BodyCopyList &out, string &why);

} // namespace ubertopo::shape
