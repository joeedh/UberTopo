#pragma once

/** \file
 * One more face over vertices that exist, to close a hole (plan 2026-12-24-open-edges-add-face). No coredcc;
 * `ubertopo.complex.addFace` (dcc/complex_ops.h) only checks its inputs and calls this.
 *
 * Its transaction and its refusals are as cut_hole's (ops/hole.h).
 */

#include <span>
#include <string_view>

#include "ubertopo/ident/id.h"
#include "ubertopo/ops/issue.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::ops {

/** The new face, and the refusal if there was one. */
struct AddFaceResult {
  ident::PersistentId face;
  /** The face runs against the order given, to fit its neighbours. */
  bool turned = false;
  OpIssue issue;
};

/** The new face's id: derive(GeneratorEmit, "ubertopo.complex.addFace", seed, corners), the corners' ids hashed in
 * sorted order. So it doesn't depend on the first corner or the direction. */
ident::PersistentId added_face_id(std::string_view seed, std::span<const ident::PersistentId> corners);

/** The refusal of a commit of add_face, from the editor's report: what the validation names, or @p corner, one of the
 * face's, if that is only the new face. A caller with a transaction round add_face asks this when its own commit fails. */
template <geom::CoordType C>
OpIssue commit_issue(const topo::Complex<C> &k, topo::EditCode c, const topo::EditReport &rep, topo::VertRef corner);

/**
 * Adds a face over @p verts: its corners in order, loop after loop, with each loop's length in @p loop_sizes. A side
 * without an edge gets one.
 *
 * - The outer loop, whichever it is, becomes the first, and holes are turned against it.
 * - Then the whole face is turned if more of the open edges it closes have a face that runs them the same way than the
 *   other way.
 * - Its columns have their default values.
 *
 * What it refuses, it names by an element that exists: BadLoop, NonPlanarFace, NotProjectable and DegenerateLoop by a
 * corner, DuplicateId by the face with the id, RadialTie by the face with the same outline or an edge, and Invalid by
 * what the validation found.
 */
template <geom::CoordType C>
topo::EditCode add_face(topo::Editor<C> &ed,
                        std::span<const topo::VertRef> verts,
                        std::span<const uint32_t> loop_sizes,
                        std::string_view seed,
                        AddFaceResult &out);

extern template OpIssue commit_issue<double>(const topo::Complex<double> &,
                                             topo::EditCode,
                                             const topo::EditReport &,
                                             topo::VertRef);
extern template topo::EditCode add_face<double>(topo::Editor<double> &,
                                                std::span<const topo::VertRef>,
                                                std::span<const uint32_t>,
                                                std::string_view,
                                                AddFaceResult &);

} // namespace ubertopo::ops
