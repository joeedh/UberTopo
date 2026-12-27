#pragma once

/* Small ops on columns that a building needs (docs/plans/2026-12-24-simple-building/ops.md): `logic`, `select` and
 * `column.text`. All are exact: they compare and copy. Each has a function of its own that adds it, so a host whose
 * table doesn't have them stays as it is. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** The enum of `logic`. The items are `and`, `or` and `not`, with these numbers. */
inline constexpr const char *kLogicType = "logic_kind";
enum class Logic : int64_t { And, Or, Not };

/* The table needs the types `coll` and `column` first (add_collection_types()). */

/** Adds the op `logic` and the type kLogicType: the columns of flags `a` and `b`, whose rows are matched by id, and the
 * structural parameter `kind` give the column `flags`. `not` takes no `b`. */
bool add_logic(OpTable &table, string &why);

/** Adds the op `select`: the column `values` has the value of `yes` in the rows where the column of flags `choice` is
 * true, and of `no` in the others. Each side is a column (`no`), a number (`no_number`) or a text (`no_text`) for all
 * rows. Both sides have values of one type; an int next to a float or a number becomes a float. */
bool add_select(OpTable &table, string &why);

/** Adds the op `column.text`: the same `text` for each row of the collection `rows`, as the column `values`. */
bool add_column_text(OpTable &table, string &why);

} // namespace ubertopo::proc
