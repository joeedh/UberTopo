#pragma once

/* A list of places that someone types, as a table (docs/plans/2026-12-28-small-site/ops.md, "place.points"). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** The list type of place.points. Its fields are `key` (a string, the key of the entry), `x` and `y` in metres and
 * `direction` in degrees. */
inline constexpr const char *kPlacePointType = "place_point";

/** Adds the list type `place_point` with its op `place_point.add`, and the exact op `place.points`: a row for each entry,
 * with the columns `key` and `frame`. A frame has the height 0 and is turned to the left by `direction`, so that 90 lets
 * its x direction point along y. Quarter turns are exact.
 *
 * An entry's id and draw key follow from its key. Without a key they follow from its place in the list, so its random
 * choices differ from those of the other entries, and change if an entry before it comes or goes.
 *
 * The table needs the types `coll` and `frame` first (add_frame_ops()). */
bool add_place_points(OpTable &table, string &why);

} // namespace ubertopo::proc
