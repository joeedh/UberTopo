#pragma once

/** \file
 * The two commands of the block `ubertopo.Heights` (height_block.h). Each is one undo step. The kit
 * `ubertopo.procedural` registers them.
 *
 * Both take samples as `values`: f64 little-endian, `rows` x `columns` of them, row by row from the south-west corner,
 * in metres. In a script that is the buffer of a Float64Array. One call takes at most 64 MiB, which is 2,896 x 2,896
 * samples; a larger grid is made with zeros and then filled in parts. */

#include "coredcc/base/runtime.h"
#include "coredcc/base/status.h"

namespace ubertopo::dcc {

/** `name`, `rows`, `columns` and `values`. Without `values` all samples are 0. Output: `block`. To use it, point the
 * parameter `heights` of a node `proc.terrain.grid` to it. */
inline constexpr const char *kNewHeightsCommand = "ubertopo.heights.new";
/** Writes a rectangle of samples: `block`, `row` and `column` of its south-west corner (from 0), `rows`, `columns` and
 * `values`. The size of the grid stays. Undo keeps only the samples that were in the rectangle. */
inline constexpr const char *kSetHeightsCommand = "ubertopo.heights.set";

coredcc::Status register_height_commands(coredcc::Runtime &rt);

} // namespace ubertopo::dcc
