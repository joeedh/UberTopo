#pragma once

/** \file
 * Extrude: faces moved and joined to where they were by side quads (forgedcc's script geometry plan §3.7). No coredcc;
 * `ubertopo.complex.extrude` (dcc/complex_ops.h) only checks its inputs and calls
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

/** The new ids, and the refusal if there was one. */
struct ExtrudeResult {
  /** The copies of the region's vertices, and the vertex each copies, in the
   * order the input faces' loops first meet them. */
  litestl::util::Vector<ident::PersistentId> vert_ids, vert_sources;
  /** The side quads, and the boundary edge each stands on, in the order the
   * input faces' loops meet those edges. */
  litestl::util::Vector<ident::PersistentId> side_ids, side_edges;
  OpIssue issue;
};

/**
 * The root extrude derives new ids from (the plan's D6). With a @p seed, the
 * seed alone, so one seed on two touching regions collides, and is refused;
 * with none (empty), the input faces' sorted ids as well, so it can't. A copy of
 * vertex v is derive_generator(root, "v", v.hi, v.lo), and the side on edge e
 * derive_generator(root, "side", e.hi, e.lo); edges take edge_id.
 */
ident::PersistentId extrude_root(std::string_view seed, std::span<const ident::PersistentId> faces);

/**
 * Moves @p faces by @p offset and joins them to where they were with side
 * quads. Faces that share an edge move as one region:
 *
 * - every vertex of the region gets a copy at its new place; a vertex whose
 *   edges all lie inside the region is removed with them;
 * - the faces are made again over the copies with their ids, flags, side
 *   hints and attribute values (theirs, their sides', loops' and coedges', and
 *   the edges' and vertices' they move onto), so make_face classifies them.
 *   With double coordinates rounding is within its tolerance
 *   (topo/flat_enough.h), so an offset can have any direction;
 * - each boundary edge, one that only one coedge of the region uses, gets a
 *   side quad from it to its copy. The holes of a face are boundaries too. The
 *   quad gets the mark face_flags::MayCross if the face it stands on has it.
 *
 * Refused before anything changes (BadArgument unless said): no faces, a face
 * given twice, a dead face (DeadElement), a zero or non-finite offset, a
 * surfaced face or curved edge, a face that fills a hole or is virtual, an
 * edge that two region coedges and an outside face share, an offset parallel
 * to a boundary edge (a side with no area; it names the edge), and a new id
 * already used (DuplicateId, naming the input face). Everything else, such as
 * a side that overlaps a face, is the validation's to refuse at the
 * outermost commit.
 */
template <geom::CoordType C>
topo::EditCode extrude(topo::Editor<C> &ed,
                       std::span<const topo::FaceRef> faces,
                       const litestl::math::double3 &offset,
                       ident::PersistentId root,
                       ExtrudeResult &out);

extern template topo::EditCode extrude<double>(topo::Editor<double> &,
                                               std::span<const topo::FaceRef>,
                                               const litestl::math::double3 &,
                                               ident::PersistentId,
                                               ExtrudeResult &);
} // namespace ubertopo::ops
