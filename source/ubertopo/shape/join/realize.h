#pragma once

/* One body from placed parts (docs/plans/2026-12-24-barriers-and-power-lines/ops.md, "assembly.add and
 * body.realize"). */

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::shape {

/** Adds the op body.realize. The table needs the types `assembly` and `body` first (proc::add_assembly_ops(),
 * add_shape_ops()). */
bool add_realize_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
