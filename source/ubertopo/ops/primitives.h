#pragma once

/** \file
 * Primitive solids as flat arrays (forgedcc's script geometry plan §3.7), for
 * `ubertopo.complex.box` and `prism` to build through build_from_arrays. No
 * coredcc. Every face is wound counter-clockwise seen from outside.
 */

#include "ubertopo/ops/mesh_arrays.h"

namespace ubertopo::ops {

/** A box from (0, 0, 0) to @p size: 8 corners, 6 quads. Corner i is at
 * (x, y, z) = (i & 1, i >> 1 & 1, i >> 2 & 1) times size. */
MeshArrays box_arrays(double sx, double sy, double sz);

/** An upright prism of @p sides around the z axis, its corners on a circle of
 * @p radius, from z = 0 to @p height: a cylinder for large @p sides. Bottom
 * corner i is at angle 2πi / sides, its top corner is i + sides. Faces: the
 * sides (i to i + 1), then the bottom cap and the top cap. A side's corners
 * share two (x, y) pairs and the caps one z each, so every face is exactly
 * planar. */
MeshArrays prism_arrays(int sides, double radius, double height);

} // namespace ubertopo::ops
