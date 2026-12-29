#pragma once

/* merge: two tables become one (docs/plans/2026-12-29-merge-tables.md). It is exact: it compares and copies. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** Adds the op `merge`. Its output has the rows of `first` and after them those of `second`. The table needs
 * add_placement_ops() first, which doesn't call this function, so that the ops before it keep their places in the table.
 *
 * - Rows keep their ids, draw keys and values. An id that is in both tables is an error.
 * - A column that both have needs the same type in both. One that only one table has is an error, or is left out with
 *   `common_only`.
 * - If both tables have frames, a missing agreed column of placements (placement.h) or `copy_of` is filled with what its
 *   absence means, such as the size 1. Such a name with another type is an error, also with `common_only`.
 * - A table without rows follows the same rules. */
bool add_merge(OpTable &table, string &why);

} // namespace ubertopo::proc
