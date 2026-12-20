#pragma once

/** \file
 * Which faces of a complex block a Spatial query must test (plan
 * 2026-12-20-spatial-face-bvh): those the editor's face BVH finds, or every
 * row.
 *
 * - The search only chooses rows. The caller tests each face's own box and
 *   shapes, so a row too many costs time and changes nothing.
 * - A face's blocks cover all that Spatial shows of it: T(f)'s triangles, or
 *   without T(f) the box of its points. A node's box contains the blocks
 *   below it, so with a box test that rejects whatever lies in a box it
 *   rejects, no face it would let through is missed.
 * - Tree or scan: taking the tree costs a build, or after an edit an update,
 *   so small complexes and the first queries after a refill scan, and the tree
 *   is built only once the scans have cost about as much. A drag that picks
 *   once a tick never updates it.
 * - A search that meets much of the tree costs more than a scan, above all
 *   where one face has most of the blocks (a terrain). So it may visit only so
 *   many nodes for the rows there are, and past that the rest is scanned.
 * - Positions must be finite: a box with a NaN doesn't contain its points.
 */

#include "ubertopo/dcc/complex_block.h"

#include "coredcc/bvh/box.h"

#include "litestl/util/vector.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace ubertopo::dcc::spatial_detail {

/** Fewer face rows than this are always scanned. */
inline constexpr uint32_t kTreeFaces = 512;
/** Face queries after a refill that scan before one takes the tree, if the
 * editor has built it: an update costs about this many scans. */
inline constexpr uint32_t kScansFirst = 2;
/** Building the tree takes about as long for a triangle as scanning does for
 * this many rows: it is built once the scans so far have cost as much. */
inline constexpr uint64_t kBuildRows = 8;
/** A search visits at most one tree node for this many face rows, then scans
 * (FaceSearch::Auto). */
inline constexpr uint32_t kRowsPerNode = 8;

/** fn(f) for every face row, ascending. */
template <geom::CoordType C, typename Fn> void scan_face_rows(const SpatialCache<C> &sc, Fn &&fn)
{
  const uint32_t n = std::min(sc.tess.rows(), uint32_t(INT32_MAX) + 1u);
  for (uint32_t f = 0; f < n; f++) {
    fn(f);
  }
}

/** Whether a Face query on @p sc should take the tree now (FaceSearch::Auto). */
template <geom::CoordType C> bool tree_pays(const ComplexBlock<C> &b, const SpatialCache<C> &sc)
{
  const uint32_t rows = sc.tess.rows();
  if (rows < kTreeFaces) {
    return false;
  }
  if (b.editor().face_bvh_builds() == 0) {
    return sc.all_face_scans * rows >= kBuildRows * sc.tris;
  }
  return sc.face_scans >= kScansFirst;
}

/** The tree for a Face query on @p sc, which must be current, or null to
 * scan. Takes it from the block's editor when it is first wanted. */
template <geom::CoordType C> const topo::FaceBvh<C> *face_tree(const ComplexBlock<C> &b, SpatialCache<C> &sc)
{
  if (sc.face_search == FaceSearch::Scan) {
    return nullptr;
  }
  if (!sc.has_faces) {
    if (sc.face_search == FaceSearch::Auto && !tree_pays(b, sc)) {
      sc.face_scans++;
      sc.all_face_scans++;
      return nullptr;
    }
    sc.faces = b.face_bvh();
    sc.has_faces = true;
  }
  return &sc.faces;
}

/** What a search of the tree has met and may still visit. */
struct FaceSearchState {
  litestl::util::Vector<uint64_t> seen; /* a bit per face row */
  uint32_t rows = 0;
  uint64_t left = 0; /* box tests, four to a node */

  FaceSearchState(uint32_t face_rows, bool budget)
      : rows(std::min(face_rows, uint32_t(INT32_MAX) + 1u)),
        left(budget ? uint64_t(rows) * 4 / kRowsPerNode : UINT64_MAX)
  {
    seen.resize(size_t(rows) / 64 + 1);
    std::fill(seen.begin(), seen.end(), uint64_t(0));
  }
  bool has(uint32_t f) const
  {
    return seen[f / 64] >> (f % 64) & 1;
  }
  /** Marks face @p f; false if it was, or is no row. */
  bool add(uint32_t f)
  {
    if (f >= rows || has(f)) {
      return false;
    }
    seen[f / 64] |= uint64_t(1) << (f % 64);
    return true;
  }
  /** Counts one box test; false once the budget is spent. */
  bool spend()
  {
    if (left == 0) {
      return false;
    }
    left--;
    return true;
  }
};

/** The box of child @p c of @p n. Block units are to_double3's, as the faces'
 * own boxes are. */
inline coredcc::Box3d node_box(const spatial::Node &n, int c)
{
  coredcc::Box3d box;
  box.include(n.lo[0][c], n.lo[1][c], n.lo[2][c]);
  box.include(n.hi[0][c], n.hi[1][c], n.hi[2][c]);
  return box;
}

/** fn(f), ascending, each once, for the face rows a query must test: all of
 * them, or those with a block in a leaf whose box @p outside (const Box3d &)
 * doesn't reject. */
template <geom::CoordType C, typename Outside, typename Fn>
void for_each_face_row(const ComplexBlock<C> &b, SpatialCache<C> &sc, Outside &&outside, Fn &&fn)
{
  using Block = typename topo::FaceBvh<C>::Block;
  const topo::FaceBvh<C> *tree = face_tree(b, sc);
  if (!tree) {
    scan_face_rows(sc, fn);
    return;
  }
  if (tree->empty()) {
    return;
  }
  FaceSearchState s(sc.tess.rows(), sc.face_search == FaceSearch::Auto);
  tree->treelets().traverse([&](const spatial::Node &n, int c) { return s.spend() && !outside(node_box(n, c)); },
                            [&](const Block *blocks, uint32_t count) {
                              for (uint32_t i = 0; i < count; i++) {
                                s.add(blocks[i].face);
                              }
                            });
  if (s.left == 0) {
    scan_face_rows(sc, fn);
    return;
  }
  for (uint32_t w = 0; w < uint32_t(s.seen.size()); w++) {
    for (uint64_t bits = s.seen[w]; bits; bits &= bits - 1) {
      fn(w * 64 + uint32_t(std::countr_zero(bits)));
    }
  }
}

/** fn(f), each once, in any order but near-first through the tree, for the
 * face rows with a point no farther than radius(): all of them, or those with
 * a block in a leaf whose box is at distance(const Box3d &) <= radius(), which
 * may shrink as fn is called. An infinite radius() scans. */
template <geom::CoordType C, typename Distance, typename Radius, typename Fn>
void for_each_near_face_row(const ComplexBlock<C> &b, SpatialCache<C> &sc, Distance &&distance, Radius &&radius, Fn &&fn)
{
  using Block = typename topo::FaceBvh<C>::Block;
  /* coredcc's NearSink::radius() stays infinite for an infinite query even
   * once the sink is full, so the tree couldn't skip anything */
  const topo::FaceBvh<C> *tree = std::isfinite(radius()) ? face_tree(b, sc) : nullptr;
  if (!tree) {
    scan_face_rows(sc, fn);
    return;
  }
  FaceSearchState s(sc.tess.rows(), sc.face_search == FaceSearch::Auto);
  tree->treelets().traverse_near(
      [&](const spatial::Node &n, int c) { return s.spend() ? distance(node_box(n, c)) : double(NAN); }, radius,
      [&](const Block *blocks, uint32_t count) {
        for (uint32_t i = 0; i < count; i++) {
          if (s.add(blocks[i].face)) {
            fn(blocks[i].face);
          }
        }
      });
  if (s.left == 0) {
    scan_face_rows(sc, [&](uint32_t f) {
      if (!s.has(f)) {
        fn(f);
      }
    });
  }
}

} // namespace ubertopo::dcc::spatial_detail
