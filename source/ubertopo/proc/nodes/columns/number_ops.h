#pragma once

/* math.add, math.sub, math.mul and math.div: two floats a and b in, one float `value` out. Scripts
 * are made of them. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::proc {

bool add_number_ops(OpTable &table, string &why);

} // namespace ubertopo::proc
