#pragma once

/* Shapes that follow a path, are turned about an axis, or are mirrored, and what a graph adds to a body
 * (docs/plans/2026-12-24-barriers-and-power-lines/ops.md). */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::shape {

/** An enum: `yz`, `zx` or `xy` (shape.mirror). */
inline constexpr const char *kMirrorPlaneType = "mirror_plane";

/** Adds the types `section`, `section_corner` and `mirror_plane`, and the ops section.make, sweep, revolve,
 * shape.mirror, body.set_columns, section_corner.add and switch.section. The table needs the ops on collections, on
 * paths and on shapes first (add_collection_ops(), add_path_ops(), add_shape_ops()). */
bool add_sweep_ops(proc::OpTable &table, proc::string &why);

/* sweep.cc */
void sweep(proc::OpCall &call);
/* revolve.cc */
void revolve(proc::OpCall &call);
/* mirror.cc */
void shape_mirror(proc::OpCall &call);
/* body_columns.cc */
void body_set_columns(proc::OpCall &call);

} // namespace ubertopo::shape
