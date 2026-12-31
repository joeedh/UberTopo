#pragma once

/* The table of ops of the product: buildings, barriers, power lines, ground, roads and water. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::generators {

/** Adds every op of the product to @p table: those of shape::add_all_ops(), and those of gen/ (terrain, road and water). A
 * program that needs only some of them calls the add functions of the parts. The kit ubertopo.procedural has this table.
 *
 * - The table may have other ops and types already, but none with a name that is added here. So a second call for the
 *   same table is refused.
 * - If it returns false, @p why says what was refused. The table may then have some of the ops: don't use it.
 * - A saved text or document names ops and types, so their order here isn't part of it. data/proc/all_ops.txt in the
 *   tests has all of them with their versions, inputs, outputs and parameters. */
bool add_all_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::generators
