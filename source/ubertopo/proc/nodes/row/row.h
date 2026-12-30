#pragma once

/* One row of a table, and the ops that read it (docs/plans/2026-12-28-small-site/ops.md, "Reading a row").
 *
 * Only the evaluator makes rows: a group node that has a table linked to an input of the type `row` runs once for each
 * row of the table (proc/graph/row_groups.h). */

#include "ubertopo/proc/nodes/columns/collection.h"

namespace ubertopo::proc {

inline constexpr const char *kRowType = "row";

/** The value of the type `row`. */
class Row : public Object {
public:
  /** @p table is a Collection with more than @p at rows. */
  Row(ObjectPtr table, int at) : at(at), table_(std::move(table)) {}
  /** The whole table, whose ids are those from outside the group. No op may give them away. */
  const Collection &table() const
  {
    return static_cast<const Collection &>(*table_);
  }
  /** Its place in the table, from 0. Two equal rows have different places, so no op may depend on it. */
  const int at;

private:
  ObjectPtr table_;
};

/** The hash of a row covers its draw key and its cells with the names of their columns, but not its id, its place or
 * its cells of the type `ref`. So a row that hasn't changed finds its results in the cache, wherever it is now.
 *
 * A row lists no ids and can't be saved. The table isn't among its parts: whoever makes rows has it as a value of its
 * own, where it counts. */
TypeFns row_fns();

/** Adds the type `row` and three exact ops. Each has a structural parameter `name`.
 * - `row.number` gives the row's number in the column `name`, which has floats or ints.
 * - `row.text` gives the row's text in the column `name`, which has strings. An empty text is one too.
 * - `row.seed` makes a seed from the row's draw key, the input `seed` and `name`. It isn't negative. Rows with one draw
 *   key get the same seed, whichever tables they are in.
 *
 * The table needs the types `coll` and `column` first (add_collection_types()). */
bool add_row_ops(OpTable &table, string &why);

} // namespace ubertopo::proc
