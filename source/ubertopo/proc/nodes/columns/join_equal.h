#pragma once

/* attr.join_equal: a join by columns that are equal, for tables that have no ref to each other
 * (docs/plans/2026-12-29-wires-between-copies.md, "The ops"). It is exact: it compares, counts and copies. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** The list type of attr.join_equal: which columns have to be equal. Its fields are `column` (a string, the key of the
 * entry), a column of `items`, and `other` (a string), the one of `from`. An empty `other` means the same name. */
inline constexpr const char *kColumnPairType = "column_pair";

/** Adds the list type `column_pair` with its op `column_pair.add`, and the op `attr.join_equal`. The table needs
 * add_collection_ops() first, which doesn't call this function, so that the ops before it keep their places in the
 * table.
 *
 * - The partner of a row of `items` is the row of `from` that is equal to it in all these columns. Refs, texts, whole
 *   numbers and flags can be compared. An empty ref and an empty text are equal to nothing.
 * - `match` has the rows with a partner, with the partner's columns after `prefix`, and if `ref` isn't empty, a column
 *   of that name with a ref to the partner. `rest` has the other rows. Both keep ids, draw keys and order.
 * - Two partners for one row are an error, and with `one_to_one` also two rows with one partner. */
bool add_join_equal(OpTable &table, string &why);

} // namespace ubertopo::proc
