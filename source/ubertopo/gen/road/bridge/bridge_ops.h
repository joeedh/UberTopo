#pragma once

/* The ops for beam bridges and culverts in the gaps of a road (docs/design/procedural-bridges.md and
 * procedural-culverts.md; plan 2026-12-31-bridges, stages 3 and 4). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::road {

/** corridor.deck, in deck_op.cc: a slab for each gap, with the road on it. */
void corridor_deck(proc::OpCall &call);

/** corridor.supports, in supports_op.cc: a row for each pier. */
void corridor_supports(proc::OpCall &call);

/** corridor.edge, in edge_op.cc: a line along one side of a deck. */
void corridor_edge(proc::OpCall &call);

/** corridor.culvert, in culvert_op.cc: the dam above a river, with the roof and the head walls of a tunnel. */
void corridor_culvert(proc::OpCall &call);

/** Adds the four ops. The table needs the types `corridor`, `road_side`, `terrain`, `curve`, `shape`, `coll` and
 * `column` first. */
bool add_bridge_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::road
