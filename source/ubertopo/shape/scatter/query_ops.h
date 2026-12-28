#pragma once

/* Ops that say where points lie (docs/plans/2026-12-27-vegetation-stand/ops.md, "Queries"). corridor.clearance is in
 * gen/road/clearance.h. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::shape {

/** Adds the ops `query.inside` and `query.distance`. The table needs the types `coll`, `column`, `frame`, `profile` and
 * `curve` first (add_profile_ops() and add_path_ops()).
 *
 * `query.inside` says of each point whether it is in the profile `area` or on a side of it. It agrees with
 * sample.lattice on every point.
 *
 * `query.distance` gives the distance in plan from the nearest place of all that is given: a curve, an area and the
 * places of a table. In the area it is 0. Of a bend it is right to 1 mm. What is farther away than `farthest` gets the
 * next number above `farthest` (level_distances()). */
bool add_query_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
