#pragma once

/* Wires between two frames (docs/plans/2026-12-24-barriers-and-power-lines/ops.md, "wire.span"). */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::shape {

/** The longest span, and the least sag, in metres. */
inline constexpr double kMostSpan = 8000;
inline constexpr double kLeastSag = 0.001;

/** Adds the op wire.span. The table needs the ops on placements and on shapes first (add_placement_ops(),
 * add_shape_ops()). */
bool add_wire_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
