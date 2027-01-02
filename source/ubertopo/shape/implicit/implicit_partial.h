#pragma once

/** \file
 * What `body.implicit` shows of a model with a fault (PD-059, docs/procedural-decisions/from-pd-050.md). */

#include "ubertopo/implicit/mesh/mesher.h"
#include "ubertopo/proc/graph/partial_mesh.h"
#include "ubertopo/shape/implicit/implicit_body.h"

namespace ubertopo::shape {

/** Whether there is something to show for the fault. For a model that is too fine, or that has places without a number,
 * it takes another run of the mesher, and that can fail too. */
bool has_partial(const implicit::MeshFault &fault);

/** Fills @p out for a fault of has_partial(). @p mesh and @p faulty: what make_mesh() gave with it. False if the other
 * run of the mesher gave nothing either. @p unit: for the sentence, such as "cm". */
bool show_mesh_fault(const implicit::Model &model, implicit::MeshOptions options, implicit::MeshFault fault,
                     implicit::TriangleMesh mesh, Vector<uint8_t> faulty, litestl::util::span<const PartNames> parts,
                     const char *unit, proc::PartialMesh &out);

/** The same for a finished mesh that is no body. */
void show_refused_mesh(const implicit::TriangleMesh &mesh, const ImplicitBodyFault &fault,
                       litestl::util::span<const PartNames> parts, proc::PartialMesh &out);

} // namespace ubertopo::shape
