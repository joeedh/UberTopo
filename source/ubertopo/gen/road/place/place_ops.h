#pragma once

/* The op corridor.place (docs/design/procedural-terrain.md). */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::road {

/** Its inputs and outputs are in add_road_ops(). */
void corridor_place(proc::OpCall &call);

} // namespace ubertopo::road
