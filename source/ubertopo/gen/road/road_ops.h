#pragma once

/* The ops on roads (docs/design/procedural-terrain.md). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::road {

/** Adds the types `lanes`, `road_side`, `lane_width`, `corridor` and `mouth`, and the ops road.lane, corridor.fit,
 * corridor.place, corridor.clearance, corridor.keep_clear, road.mouth, terrain.level_mouth and corridor.apron, and
 * those for bridges (bridge/bridge_ops.h): corridor.deck, corridor.supports and corridor.edge. The table needs the types `coll`, `column`, `curve`, `shape` and `body` (shape::add_all_ops()) and `terrain`
 * (terrain::add_terrain_ops()) first. */
bool add_road_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::road
