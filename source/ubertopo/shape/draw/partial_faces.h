#pragma once

/** \file
 * The drawn mesh of what an op had made when it failed (proc/graph/partial_mesh.h). */

#include "ubertopo/proc/graph/partial_mesh.h"
#include "ubertopo/shape/draw/placed_mesh.h"

namespace ubertopo::shape {

/** The material of the triangles that belong to the fault. A host should give it a colour that stands out. */
inline constexpr const char *kFaultMaterial = "fault";

/** Makes @p out from a mesh that is sound(). Every triangle has its own vertices and a flat normal, because its
 * neighbours may be turned over or missing. There are no placements and no faces, so PlacedMesh::partial() is true.
 *
 * False, with a reason, if it would be over a limit. */
bool build_partial_mesh(const proc::PartialMesh &from, const MeshLimits &limits, PlacedMesh &out, string &why);

} // namespace ubertopo::shape
