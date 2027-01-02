#pragma once

/** \file
 * From a rounded mesh to one that encloses solids: the repair and the check of the pieces, in the right order. */

#include <cstdint>

#include "ubertopo/implicit/mesh/pieces.h"
#include "ubertopo/implicit/mesh/repair.h"

namespace ubertopo::implicit {

struct CleanReport {
  RepairReport repair;
  uint32_t flat_or_inverted = 0; /* pieces dropped because they had no volume any more, or were turned inside out */
  uint32_t nested_wrongly = 0;   /* pieces smaller than a cell that were dropped because of what is around them */
  WidestDropped widest;          /* of all these */
};

struct CleanFault {
  enum class Kind : uint8_t {
    Meeting, /* `count` places near this one where triangles meet or have collapsed can't be repaired */
    SolidInSolid,
    HollowInHollow,
    HollowInNothing,
  };
  Kind kind = Kind::Meeting;
  double at[3] = {0, 0, 0}; /* in grid steps */
  uint32_t count = 1;
};

/** @p pieces: from find_pieces() with the mesh before the rounding. Afterwards the mesh has no faults, and solids and
 * hollows alternate from outside to inside. It is empty if all pieces were dropped. False, with a mesh that is of no use,
 * if that isn't possible. */
bool clean_mesh(TriangleMesh &mesh, double cell, Pieces &pieces, CleanReport &report, CleanFault &fault);
/** @p faulty: if given and there is a fault, the mesh can be shown. It is as it was when the fault was found, without
 * the pieces that were dropped until then, and @p faulty has a 1 for each triangle to look at: those that meet or have
 * collapsed, with the ones around them, because a collapsed triangle can't be seen; or the whole piece that lies in the
 * wrong place. All others have a 0. */
bool clean_mesh(TriangleMesh &mesh, double cell, Pieces &pieces, CleanReport &report, CleanFault &fault,
                RepairBudget &budget, util::Vector<uint8_t> *faulty = nullptr);

/** The same for a mesh whose vertices can lie outside their cells, which can make the surface cross itself so badly that
 * the repair fails or a piece is dropped. Then the vertices near that place go part of the way to where @p safe has them,
 * and all starts again. If that doesn't help after a few rounds, the result is that of @p safe.
 *
 * @p safe: the same vertices in their cells, and the same quads (contour.h). Only its vertices and corners are used, and
 * it is empty afterwards. @p pieces: from find_pieces() with the safe mesh before the rounding. */
bool clean_mesh(TriangleMesh &mesh, TriangleMesh &safe, double cell, Pieces &pieces, CleanReport &report,
                CleanFault &fault, util::Vector<uint8_t> *faulty = nullptr);

} // namespace ubertopo::implicit
