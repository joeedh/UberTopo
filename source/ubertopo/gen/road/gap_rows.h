#pragma once

/* The gaps of a road as an op gets them: rows with the columns `from` and `to`, and `key` if there is one. */

#include "ubertopo/gen/road/fit_corridor.h"
#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::road {

/** Reads them from @p input, which has a value, in the order of their beginnings. Without a column `key` they are
 * called `1`, `2` and so on, in that order. The call fails, and the result is false, if a column is missing, if a key
 * is empty or there twice, or if a number is infinite. fit_corridor() checks everything else. */
bool read_gaps(proc::OpCall &call, int input, Vector<GapRow> &out);

} // namespace ubertopo::road
