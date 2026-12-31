#pragma once

/** \file
 * Rounding a mesh to the grid, and the repair of what the rounding spoils. */

#include <cstdint>

#include "ubertopo/implicit/mesh/pieces.h"

namespace ubertopo::implicit {

/** Where the cells lie on the grid, in grid steps. */
struct CellGrid {
  double corner[3];
  double cell; /* the length of a cell */
};

/** Moves every vertex to the nearest grid point. False if one would lie beyond the range of a body, 2^26 steps. */
bool round_to_grid(const ContourMesh &from, const CellGrid &grid, TriangleMesh &out);

struct RepairReport {
  uint32_t bad_pairs = 0, collapsed = 0; /* before the repair */
  uint32_t moved = 0, joined = 0;        /* vertices moved to a neighboring grid point, and sides made into one vertex */
  uint32_t dropped = 0;                  /* pieces without a volume that couldn't be repaired */
  WidestDropped widest;
};

/** Changes the mesh near each fault until there is none: moves a corner by one grid step, or makes a side into one
 * vertex. The mesh stays closed and manifold, and no part of it moves further than half a cell. Only if that doesn't
 * help, pieces that have no volume or were turned inside out are dropped (drop_flat_and_inverted()).
 *
 * Triangles keep their numbers. Those that go get a mark in @p gone, which may have marks already. False if a fault is
 * left, with its place. It gives up after 2000 changes, which take a few seconds. */
bool repair_mesh(TriangleMesh &mesh, double cell, const Pieces &pieces, util::Vector<uint8_t> &gone,
                 RepairReport &report, FaultPlace &left);

} // namespace ubertopo::implicit
