#pragma once

/* The numbers of a stand of plants: stand.measure and stand.layers (docs/plans/2026-12-27-vegetation-stand/ops.md). */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::shape {

/** Layers that stand.layers makes at most. */
inline constexpr int kMaxLayers = 1000;

/** Adds the ops `stand.measure` and `stand.layers`. The table needs the types `coll`, `column`, `frame` and `body`
 * first (add_shape_ops()).
 *
 * `stand.measure` gives every plant the columns `height`, `crown_base` and `crown_radius` in metres: those of its
 * prototype (PlantSize) times its size. They are along the plant's own axis, so a turn or a tilt changes nothing.
 *
 * `stand.layers` divides the air above the plants' feet into layers, as many as the highest plant needs, and says how
 * much of each is crown and how much leaf area is in it. Every plant stands with its frame at height 0. No layer
 * includes the parts of a plant that lie below its frame.
 *
 * Both look only at the body of a row's own prototype. Parts that are attached to a plant are rows of their own. */
bool add_stand_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
