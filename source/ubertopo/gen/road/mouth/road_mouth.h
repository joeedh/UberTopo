#pragma once

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::road {

/** The function of the op road.mouth: a lane gets wider where a drive meets the road, and the drive's line ends there
 * (docs/design/procedural-terrain.md, "A drive that joins the road"). */
void road_mouth(proc::OpCall &call);

} // namespace ubertopo::road
