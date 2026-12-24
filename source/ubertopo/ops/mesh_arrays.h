#pragma once

/** \file
 * A mesh as flat arrays, and a complex built from them: the run part of
 * `ubertopo.complex.make` (forgedcc's docs/plans/2026-12-22-script-geometry.md
 * §3.7). No coredcc.
 *
 * - `positions` holds x, y, z a vertex; `loops` the vertex indices of every
 *   loop, back to back; `loop_sizes` the corners of each loop; `face_loops`
 *   the loops of each face, the outer loop first and then its holes. An empty
 *   `face_loops` means one loop a face.
 * - check_arrays() refuses arrays that don't describe a mesh (sizes that don't
 *   add up, an index out of range, a non-finite position) before anything is
 *   built. What remains wrong (a non-planar face, a hole wound like its outer
 *   loop) is the Builder's to say, in its report.
 * - Ids decide rows: the Builder fills each domain in sorted-id order
 *   (topo/builder.h), so the same arrays with other ids give other rows.
 */

#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/topo/builder.h"

namespace ubertopo::ops {

/** A mesh as flat arrays (see the file comment). */
struct MeshArrays {
  litestl::util::Vector<double> positions;
  litestl::util::Vector<uint32_t> loops;
  litestl::util::Vector<uint32_t> loop_sizes;
  litestl::util::Vector<uint32_t> face_loops;

  size_t vertex_count() const
  {
    return positions.size() / 3;
  }
  size_t face_count() const
  {
    return face_loops.isEmpty() ? loop_sizes.size() : face_loops.size();
  }
};

enum class ArraysCode : uint8_t {
  Ok,
  NoVertices,
  NoFaces,
  PositionCount,   /* positions isn't a multiple of 3 */
  NonFinite,       /* index: the vertex */
  TooLarge,        /* index: the vertex; a coordinate the exact predicates can't take */
  LoopSizes,       /* the loop sizes don't add up to the corners; count, expected */
  FaceLoops,       /* the face loops don't add up to the loops; count, expected */
  IndexOutOfRange, /* index: the corner; count: the index given */
  VertIdCount,     /* count: ids given; expected: vertices */
  FaceIdCount,     /* count: ids given; expected: faces */
  ZeroVertId,      /* index: the vertex */
  ZeroFaceId,      /* index: the face */
};

const char *arrays_code_name(ArraysCode c);

/** What check_arrays() found. `index`, `count` and `expected` are as each code says. */
struct ArraysIssue {
  ArraysCode code = ArraysCode::Ok;
  uint64_t index = 0;
  uint64_t count = 0;
  uint64_t expected = 0;

  bool ok() const
  {
    return code == ArraysCode::Ok;
  }
};

/** Whether @p a describes a mesh, with @p vert_ids and @p face_ids explicit
 * ids, or empty spans for none. The first fault, in the order of ArraysCode. */
ArraysIssue check_arrays(const MeshArrays &a,
                         std::span<const ident::PersistentId> vert_ids,
                         std::span<const ident::PersistentId> face_ids);

/** @p n ids under @p root: `derive_generator(root, tag, uint32_t(i))`. The
 * index is always uint32_t, since int, uint32_t and size_t hash differently. */
void derive_ids(ident::PersistentId root,
                std::string_view tag,
                size_t n,
                litestl::util::Vector<ident::PersistentId> &out);

/**
 * Builds @p out from arrays that pass check_arrays(), with one id per vertex
 * and per face. Edges and loops take the Builder's ids. False, with @p out
 * empty, when the Builder refuses; @p report lists its errors and warnings
 * either way. Regions aren't built (topo::build_regions).
 */
template <geom::CoordType C>
bool build_from_arrays(const MeshArrays &a,
                       std::span<const ident::PersistentId> vert_ids,
                       std::span<const ident::PersistentId> face_ids,
                       const topo::BuildPolicy &policy,
                       topo::Complex<C> &out,
                       topo::BuildReport &report);

/**
 * The id each input vertex has in the built complex: its own, or with
 * `weld_equal_positions` the smallest id of the vertices at its bitwise-equal
 * position, which is the one the Builder keeps. O(n log n).
 */
void welded_ids(const MeshArrays &a,
                std::span<const ident::PersistentId> vert_ids,
                bool weld_equal_positions,
                litestl::util::Vector<ident::PersistentId> &out);

extern template bool build_from_arrays<double>(const MeshArrays &,
                                               std::span<const ident::PersistentId>,
                                               std::span<const ident::PersistentId>,
                                               const topo::BuildPolicy &,
                                               topo::Complex<double> &,
                                               topo::BuildReport &);

} // namespace ubertopo::ops
