#pragma once

/* math.compare: two floats `a` and `b` in, the bool `flag` out. Its structural parameter `op` says what is
 * asked: less, equal or greater. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

/** The enum less, equal, greater, which column.compare will use too. The items have these numbers. */
inline constexpr const char *kCompareType = "compare_op";
enum class Compare : int64_t { Less, Equal, Greater };

/** Adds math.compare, and the type kCompareType. */
bool add_compare_op(OpTable &table, string &why);

} // namespace ubertopo::proc
