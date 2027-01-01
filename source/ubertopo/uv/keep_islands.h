#pragma once

/** \file
 * Keeps the islands of UV layouts apart after an edit that replaces faces, by marking seams
 * (docs/plans/2026-12-30-chamfers/stage-4.md, "UV seams"). An island here is a group of faces that no seam divides, so what the
 * next unwrap with ChartMode::Seams makes one chart of. The UVs themselves are neither read nor changed.
 *
 * Use:
 *  - before the edit, islands_of() with the faces around the place;
 *  - the edit, which says which old face each new face follows;
 *  - keep_islands(), in the edit's transaction or in one of its own.
 *
 * It works for any edit that keeps the connections between old faces: if an edge without a seam between two faces is replaced
 * by new faces, these have to join the two again. ops::chamfer does, as new edges get the values of the old ones. An
 * edit that doesn't can leave an island in two parts, and no seam mark can mend that. */

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

#include "litestl/util/map.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/edit/editor.h"

namespace ubertopo::uv {

/** The islands that faces were in, in one layout. */
struct Islands {
  std::string layout;
  /** By the face's id. Two faces have the same number if they were in the same island. Faces that an unwrap leaves out have no
   * entry. */
  litestl::util::Map<ident::PersistentId, uint32_t> of;

  /** NONE for a face without an entry. */
  uint32_t find(ident::PersistentId face) const
  {
    const uint32_t *i = of.lookup_ptr(face);
    return i ? *i : topo::NONE;
  }
};

/**
 * The islands of each layout on @p k, in the order of layouts(). Only @p faces get an entry, or all live faces if it is empty.
 * The function always reads the whole complex, because any part of the complex may connect two faces.
 *
 * The rules are those of build_chart_set() (chart/chart_set.h), with its default options:
 *  - an edge joins its faces if it has exactly two, and isn't a seam;
 *  - virtual faces, apertures, faces with a surface and faces with a curved edge are in no island.
 * There is one difference: build_chart_set() also leaves out faces that can't be triangulated. Finding those takes much longer.
 */
litestl::util::Vector<Islands> islands_of(const topo::ComplexBase &k, std::span<const topo::FaceRef> faces = {});
/** The same for one layout. Empty if @p k has no such layout. */
Islands islands_of(const topo::ComplexBase &k, std::string_view layout, std::span<const topo::FaceRef> faces = {});

/** The faces that have a corner at one of @p verts, each one once. For islands_of(). */
template <geom::CoordType C>
litestl::util::Vector<topo::FaceRef> faces_around(const topo::Complex<C> &k, std::span<const topo::VertRef> verts);

/** A face that the edit made. */
struct NewFace {
  ident::PersistentId face;
  /** The new face belongs to the island that this face was in. Without an id it belongs to the island beside it, across its
   * longest edge. */
  ident::PersistentId follows;
};

/** What keep_islands() did, in all layouts together. */
struct KeptIslands {
  uint32_t marked = 0;  /* edges that became seams */
  uint32_t cleared = 0; /* edges that no longer are seams */
  /* edges that would have to become seams, but the layout has no seam column */
  uint32_t missing = 0;
};

/**
 * Marks the edges at @p verts that would join two islands of @p before. Call it after the edit, with all its new faces.
 *
 *  - An edge becomes a seam if its two faces belong to different islands. Old faces belong to the island they were in, and new
 *    faces to that of the face they follow.
 *  - **The exception:** new faces can be cut off from the island of the face they follow, for example the patch at the corner of
 *    a chamfer that follows a face it doesn't touch. They would become an island of their own. Instead they join the
 *    island beside them, across the longest edge between them and a face that isn't cut off. When two such edges have the same
 *    length, the edge with the smaller id wins. A seam on the winning edge is removed.
 *  - New faces that follow a face without an entry in @p before count as cut off too.
 *  - Old faces without an entry, and faces that an unwrap leaves out, are ignored, with their edges.
 *
 * @p verts has to contain an end of each edge between two new faces, or a new and an old one, and of each new edge
 * between two old faces. ChamferResult::Corner::verts do.
 *
 * All changes are one transaction, nested in an open one. If nothing has to change, there is none. It never adds a column. It
 * returns DeadElement if a vertex doesn't exist, or the editor's refusal. Then nothing was changed.
 */
template <geom::CoordType C>
topo::EditCode keep_islands(topo::Editor<C> &ed, std::span<const Islands> before, std::span<const NewFace> faces,
                            std::span<const ident::PersistentId> verts, KeptIslands &out);

#define UT_KEEP_ISLANDS(C)                                                                                                       \
  extern template litestl::util::Vector<topo::FaceRef> faces_around<C>(const topo::Complex<C> &,                                 \
                                                                       std::span<const topo::VertRef>);                          \
  extern template topo::EditCode keep_islands<C>(topo::Editor<C> &, std::span<const Islands>, std::span<const NewFace>,          \
                                                 std::span<const ident::PersistentId>, KeptIslands &);
UT_KEEP_ISLANDS(double)
UT_KEEP_ISLANDS(float)
UT_KEEP_ISLANDS(geom::Lattice)
#undef UT_KEEP_ISLANDS

} // namespace ubertopo::uv
