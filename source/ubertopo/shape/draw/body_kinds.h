#pragma once

/* Finds the bodies that are drawn as copies (body_mesh.h says which), for build_placed_mesh(). */

#include "ubertopo/shape/draw/tessellated_body.h"

#include <span>

namespace ubertopo::shape {

/** Fills `kinds`, `copies` and `kinds_with_rooms` of @p out.
 *
 * - @p drawn: the bodies in their order. @p which: for each its place in @p different.
 * - @p most: how many copies there can be.
 *
 * What costs little comes first: the number of triangles, the spaces, and whether enough bodies have the same counts.
 * Only the bodies that are left are read whole. */
void find_kinds(std::span<const PlacedBody *const> drawn, std::span<const int> which,
                std::span<const std::shared_ptr<const TessellatedBody>> different, const MeshLimits &limits,
                uint64_t most, PlacedMesh &out);

} // namespace ubertopo::shape
