#pragma once

/* Where the openings of a wall are (docs/plans/2026-12-24-simple-building/ops.md, "layout.grid"). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** Adds the op `layout.grid`: openings of one size in the walls `walls`, a collection with the columns `length` and
 * `height`. As many bays as fit at `spacing` between the two margins of a wall share the room evenly, and an opening
 * stands in the middle of each. A wall that is too short or too low gets none.
 *
 * The rows have the columns `wall` (a ref to the wall), `number` (the bay, from 0), `x` (the opening's middle, from the
 * wall's start), `y` (its lower edge), `width` and `height`. All lengths are in metres.
 *
 * An opening's draw key follows from its wall's and the number. The table needs the type `coll` first
 * (add_collection_types()). */
bool add_layout_grid(OpTable &table, string &why);

} // namespace ubertopo::proc
