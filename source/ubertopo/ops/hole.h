#pragma once

/** \file
 * Cutting a hole in a face (forgedcc's script geometry plan §3.7). No coredcc;
 * `ubertopo.complex.cutHole` (dcc/complex_ops.h) only checks its inputs and calls
 * this.
 *
 * It runs in a transaction of its own, nested in the caller's if one is open,
 * under ValidateMode::OnCommit: the states on the way aren't valid, so a caller
 * with an open transaction must have it in OnCommit too. A refusal rolls
 * everything back and names what failed by its id, which outlives the rollback
 * where a row needn't.
 */

#include <span>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/ops/issue.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::ops {

/** The new ids of a hole, and the refusal if there was one. */
struct HoleResult {
  /** The hole's corners, in the polygon's order. */
  litestl::util::Vector<ident::PersistentId> vert_ids;
  OpIssue issue;
};

/**
 * The root a hole's corners derive from: derive(GeneratorEmit,
 * "ubertopo.complex.cutHole", seed, face, ordinal), where the ordinal is the
 * number of holes the face had. Corner i is derive_generator(root, "hole",
 * uint32_t(i)).
 */
ident::PersistentId hole_root(std::string_view seed, ident::PersistentId face, uint32_t ordinal);

/**
 * Cuts a hole in face @p f: @p polygon's corners become vertices embedded in
 * it, joined by embedded edges, and the closed chain becomes a hole
 * (Editor::add_hole, which winds it against the outer loop and names its
 * loop). The polygon must lie inside the face's outer loop and clear of its
 * other holes; add_hole and the validation refuse otherwise.
 *
 * Refused first:
 * - BadArgument: fewer than 3 corners, a non-finite corner, a surfaced face;
 * - DeadElement: a dead face;
 * - NonPlanarFace: a bent face, whose shape the hole's corners would change, or
 *   a corner that isn't in the face's plane within its tolerance
 *   (topo/flat_enough.h). The issue then has the corner and its distance;
 * - DuplicateId: a corner's id is used.
 */
template <geom::CoordType C>
topo::EditCode cut_hole(topo::Editor<C> &ed,
                        topo::FaceRef f,
                        std::span<const typename topo::Editor<C>::Point> polygon,
                        std::string_view seed,
                        HoleResult &out);

extern template topo::EditCode cut_hole<double>(topo::Editor<double> &,
                                                topo::FaceRef,
                                                std::span<const topo::Editor<double>::Point>,
                                                std::string_view,
                                                HoleResult &);

} // namespace ubertopo::ops
