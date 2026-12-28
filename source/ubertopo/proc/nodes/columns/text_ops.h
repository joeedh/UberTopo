#pragma once

/* Ops on columns of texts (docs/plans/2026-12-27-vegetation-stand/ops.md): `column.by_text` and `column.join_text`. Both
 * are exact: they compare and copy. `column.text` is in column_choice.h. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** The list type of column.by_text: a string `text`, which is the key, and a float `number`. */
inline constexpr const char *kTextNumberType = "text_number";

/* The table needs the types `coll` and `column` first (add_collection_types()). */

/** Adds the type kTextNumberType with its op `text_number.add`, and the op `column.by_text`: for each row of `keys`, a
 * column of texts, the number that the parameter `numbers` has for its text. The entries of the input `before` count
 * too. A text without a number is refused. */
bool add_column_by_text(OpTable &table, string &why);

/** Adds the op `column.join_text`: the text of `a`, then the text `between`, then that of `b`. The rows of the two
 * columns are matched by id, and both have to have the same ones. */
bool add_column_join_text(OpTable &table, string &why);

} // namespace ubertopo::proc
