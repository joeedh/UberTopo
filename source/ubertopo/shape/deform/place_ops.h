#pragma once

/* The ops that let placed parts follow a shape that was twisted or bent
 * (docs/plans/2026-12-29-graph-bending/stage-5-places.md). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::shape {

/** Adds place.twist and place.bend. The table needs the types `coll` and `frame` first (add_placement_ops()).
 *
 * They do to the frames of placements what shape.twist and shape.bend do to the points of a shape, so with the same
 * `axis`, `angle`, `extent` and `bands` the parts stay on its walls. The inputs mean the same, and 0 bands are the
 * same number. Only an `extent` of 0 isn't allowed, as a table doesn't know where the shape ends.
 *
 * - **Where a part goes:** where a corner of the shape would go, by the same function (move_place()). A part between
 *   two cuts moves onto a straight line, just as the wall between those cuts does.
 * - **How it turns on a cut**, up to 1 mm from it: the part takes the angle of that cut, as floors and roofs on the cut
 *   do. On a bent wall, which has a corner there, that is the middle between both sides.
 * - **Between two cuts of a bend:** by the middle angle of the band. A wall along the axis is one flat piece there, and
 *   the part lies flat on it. So the turn changes by half a band at a cut, as the wall does.
 * - **Between two cuts of a twist:** by the angle at its height. A twisted wall isn't flat there.
 * - Before the beginning nothing changes, and beyond the extent all parts move as one piece with the shape.
 *
 * Parts are never deformed, and keep their ids, draw keys, sizes and all other columns. Mirrored ones stay mirrored.
 * The output `end` is the same as that of the shape's op.
 *
 * Between cuts a part can stand off its wall. On a twisted wall that is up to about width * angle of a band / 4. On a
 * bent one it happens only if the wall runs at a slant to the axis, with its length along x for the width. On the cuts
 * parts are exact.
 *
 * Refused, with the row: one that is attached to another part, one that would be more than 8192 m from the origin,
 * and in a bend one between two cuts that reaches the centre of the arc. */
bool add_place_deform_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
