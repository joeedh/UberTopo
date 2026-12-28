#pragma once

/* Ops that scatter things over ground and need an outline (docs/plans/2026-12-27-vegetation-stand/ops.md). Those without
 * geometry are in proc/nodes/scatter/. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::shape {

/** The least `spacing` of sample.lattice, in metres. */
inline constexpr double kLeastLattice = 0.1;
/** Cells of a lattice in the box round the area. */
inline constexpr int64_t kMaxLatticeCells = 4000000;

/** Adds the ops `sample.lattice` and `profile.area`. The table needs the types `coll`, `frame` and `profile` first
 * (add_profile_ops()).
 *
 * `sample.lattice` gives one point for each square cell of a grid with cells of `spacing` metres, if the point is in the
 * profile `area` or on a side of it.
 * - A corner of the grid is the origin, so the area only says which points are given. Cell (i, j) goes from i to i + 1
 *   and from j to j + 1 spacings.
 * - The point lies anywhere in its cell: that follows from the cell, the spacing and `seed`.
 * - The rows are in the order of j, and those with one j in the order of i.
 *
 * `profile.area` gives a profile's area in square metres, without its holes. */
bool add_scatter_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
