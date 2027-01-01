#pragma once

/* The table of ops of buildings, barriers, power lines and vegetation. */

#include "ubertopo/proc/graph/op_table.h"

namespace ubertopo::shape {

/** Adds every op of proc/ and shape/ to @p table: those of proc/ (numbers, columns, collections, frames, prototypes,
 * placements, assemblies, noise, random numbers, spacing) and those of shape/ (outlines, shapes, bodies, roofs, paths,
 * sweeps, wires, body.realize, implicit surfaces, points in an outline), with their types. A program that needs only
 * some of them calls the add functions of the parts.
 *
 * - The table may have other ops and types already, but none with a name that is added here. So a second call for the
 *   same table is refused.
 * - If it returns false, @p why says what was refused. The table may then have some of the ops: don't use it.
 * - A saved text or document names ops and types, so their order here isn't part of it. data/proc/all_ops.txt in the
 *   tests has them, and those of gen/all_ops.h, with their versions, inputs, outputs and parameters. */
bool add_all_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
