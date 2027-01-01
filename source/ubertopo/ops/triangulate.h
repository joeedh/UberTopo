#pragma once

/** \file
 * Faces split into triangles (plan
 * docs/plans/2026-12-27-bent-faces.md, stage 2). Callers have to split a face into triangles before
 * bending the face, because a triangle always stays flat. */

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/ops/issue.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::ops {

/** What a split made, and the refusal if there was one: then the lists are empty. */
struct TriangulateResult {
  /** The new triangles, and the face each came from (parallel). A face that
   * was a triangle already isn't listed. */
  litestl::util::Vector<ident::PersistentId> face_ids, source_ids;
  /** The rows of the pieces and of the faces they were cut from, sorted
   * (name_sources). Rows are only meaningful until the next edit. */
  std::vector<std::pair<uint32_t, uint32_t>> rows;
  OpIssue issue;
};

/**
 * Splits @p faces into triangles, in one transaction, all or nothing.
 *
 * - The diagonals depend on the face's corners alone, not on the list or the
 *   order of the corners: the constrained Delaunay triangulation of the face
 *   with space stretched by 5 % along one fixed direction. Without the stretch
 *   a rectangle would have two equally good diagonals. With it, parallel faces
 *   of the same shape get the same diagonals, so the two sides of a thin plate
 *   still fit each other when it is twisted.
 * - A face that is bent (topo/face_tess.h) is split along the folds it already
 *   has, so its shape and the volume stay as they are. One that is bent only by
 *   rounding counts as flat.
 * - Vertices and edges stay, with their keys and values. New edges have default
 *   values. Each triangle has its face's values (a column whose rule splits by
 *   measure is divided by area) and its corners' values, and the solid or empty
 *   marks of its sides.
 * - The new ids come from the face's id and the order of the cuts
 *   (Editor::split_face), so they are the same for any order of the list.
 *   Files keep them, so the order of the cuts must stay as it is
 *   (ops/face_cutter.h).
 *
 * Refused, naming the face, with nothing changed:
 * - BadArgument: a face given twice; DeadElement: one that isn't live;
 * - SurfacedFace, CurvedEdge: a face with a curved surface or a curved edge;
 * - InclusionOnChord: a point or a wire on the face that a cut would meet;
 * - ChainNotSimple: no cut along the diagonals goes from the outline through
 *   the holes and back. That can't be ruled out, but none of 22,500 random
 *   faces with holes led to it;
 * - whatever the validation finds: a face that is flat except for rounding can
 *   touch something after a cut moved its surface by that rounding.
 */
template <geom::CoordType C>
topo::EditCode triangulate(topo::Editor<C> &ed, std::span<const topo::FaceRef> faces, TriangulateResult &out);

/**
 * Editor::set_positions that first splits the faces that the move would bend,
 * and no others, in one transaction. A listed vertex that stays where it is
 * plays no part. The surface is only checked after the move. @p out names the triangles, as triangulate does; a face that is bent
 * already keeps its folds. When there is nothing to split and every vertex is
 * at its position to the last bit, it writes nothing (topo/edit/same_values.h).
 */
template <geom::CoordType C>
topo::EditCode set_positions_split(topo::Editor<C> &ed, std::span<const topo::VertRef> verts,
                                   std::span<const typename topo::Editor<C>::Point> positions, TriangulateResult &out);

/** In @p rep, which refused an edit that holds the split @p r, the face that
 * each piece was cut from instead of the piece, whose row the rollback freed.
 * For a caller whose own commit is the one that validates. */
void name_sources(topo::EditReport &rep, const TriangulateResult &r);

extern template topo::EditCode triangulate<double>(topo::Editor<double> &, std::span<const topo::FaceRef>,
                                                   TriangulateResult &);
extern template topo::EditCode set_positions_split<double>(topo::Editor<double> &, std::span<const topo::VertRef>,
                                                           std::span<const topo::Editor<double>::Point>,
                                                           TriangulateResult &);

} // namespace ubertopo::ops
