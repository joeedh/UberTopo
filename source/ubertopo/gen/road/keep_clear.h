#pragma once

/* Whether a road digs into level places (docs/plans/2026-12-28-small-site-outcome/stage-5b-roads.md). */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::road {

/** The largest `distance` that corridor.keep_clear takes, in metres. */
inline constexpr double kMostDistance = 1000;

/** A road that covers less than this of a place, in metres from its edge, lies beside it. The outline that the op
 * calculates is within half a millimetre of the road, and the corners of a body are in whole steps of an eighth of a
 * millimetre. */
inline constexpr double kBeside = 0.001;

/** The op corridor.keep_clear. Its inputs and outputs are in add_road_ops(). */
void corridor_keep_clear(proc::OpCall &call);

} // namespace ubertopo::road
