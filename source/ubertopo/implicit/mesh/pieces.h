#pragma once

/** \file
 * The connected surfaces of a mesh: which are solid and which are hollows, and which lies in which. */

#include <cstdint>

#include "ubertopo/implicit/mesh/bad_pairs.h"

namespace ubertopo::implicit {

struct Piece {
  bool solid = true;   /* its triangles face outward; those of a hollow face inward */
  int32_t inside = -1; /* the piece that it lies directly in, or -1 */
};

struct Pieces {
  util::Vector<uint32_t> of_triangle;
  util::Vector<Piece> list; /* in the order of their first triangles */
};

/** Finds the pieces, and by their volumes which are solid. The mesh should be the one before the rounding, because that
 * can turn a small piece inside out. Leaves `inside` alone. */
void find_pieces(const ContourMesh &mesh, Pieces &out);
void find_pieces(const TriangleMesh &mesh, Pieces &out);

/** The box around the widest of the pieces that were dropped, in grid steps. */
struct WidestDropped {
  double lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
  double width = -1; /* along the axis where it is widest. -1: none was dropped */

  void add(const topo::TriangleTree::Box &box);
};

/** Marks the triangles of each piece that has no volume or has become the opposite of what Piece::solid says. Returns
 * how many pieces that were. */
uint32_t drop_flat_and_inverted(const TriangleMesh &mesh, const Pieces &pieces, util::Vector<uint8_t> &gone,
                                WidestDropped &widest);

struct NestingFault {
  enum class Kind : uint8_t { SolidInSolid, HollowInHollow, HollowInNothing };
  Kind kind = Kind::SolidInSolid;
  double at[3] = {0, 0, 0}; /* the middle of the piece, in grid steps */
  uint32_t piece = 0;
};

/** Finds which piece lies directly in which. A solid has to lie in a hollow or in nothing, and a hollow in a solid. A
 * piece that doesn't is dropped, so its triangles get a mark, if it fits in a cell along each axis. False if there is a
 * larger one. @p cell: grid steps in a cell. @p dropped gets the number of dropped pieces.
 *
 * The mesh must have no faults (bad_pairs.h). */
bool nest_pieces(const TriangleMesh &mesh, double cell, Pieces &pieces, util::Vector<uint8_t> &gone, uint32_t &dropped,
                 WidestDropped &widest, NestingFault &fault);

/** Takes out the triangles with a mark, and the vertices and pieces that nothing uses any more. The rest keeps its
 * order. */
void remove_gone(const util::Vector<uint8_t> &gone, TriangleMesh &mesh, Pieces &pieces);

} // namespace ubertopo::implicit
