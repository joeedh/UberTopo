#pragma once

/* The ops on collections and columns (docs/plans/2026-12-23-evaluator-core/collections.md, "The ops"). All are exact. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** The enum of column.math. The items are `add`, `sub`, `mul`, `div`, `min` and `max`, with these numbers. */
inline constexpr const char *kMathType = "math_op";
enum class MathOp : int64_t { Add, Sub, Mul, Div, Min, Max };

/** The list type of random.pick: what to pick, a string `item`, and its `weight`. */
inline constexpr const char *kChoiceType = "choice";

/** The list type of attr.remove: a string `name`, which is the key. */
inline constexpr const char *kColumnNameType = "column_name";

/** Adds the types `coll`, `column`, `math_op`, `choice` and `column_name`, and the ops vec.make2, vec.make3,
 * vec.split3, series, series.each, attr.get, attr.set, attr.remove, attr.join, filter, column.math, column.floor,
 * column.vec3, column.compare, column.is, column.has_ref, random.pick, choice.add and column_name.add. The table needs
 * math.compare first (add_compare_op()), as column.compare has its enum. The ops on frames are in nodes/frame.h. */
bool add_collection_ops(OpTable &table, string &why);

/** Adds the op `NAME.rows`, which makes a collection from a list of the type @p list: a row for each entry and a
 * column for each field. Returns its index, or -1 with a reason. */
int add_list_rows(OpTable &table, TypeId list, string &why);

} // namespace ubertopo::proc
