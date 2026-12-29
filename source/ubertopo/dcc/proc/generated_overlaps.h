#pragma once

/** \file
 * The command `ubertopo.generated.overlaps`: which parts of generated objects stand in each other
 * (docs/plans/2026-12-29-parts-in-each-other.md, "The command"; docs/design/procedural-generated-block.md, "Parts that
 * stand in each other"). The kit `ubertopo.procedural` registers it.
 *
 * - Read-only: NoUndo, and every input is NotRemembered. It doesn't run the graph, so a host calls Generators::update()
 *   first.
 * - It gathers the parts of all objects in the scene that show a block `ubertopo.Generated`, hidden objects too, and
 *   places them by the matrix of their object. shape::find_part_overlaps() compares them.
 * - A block that isn't Ready isn't compared, and neither is an object without a usable matrix. `notCompared` says so.
 * - It doesn't decide what is a mistake: posts stand in the ground on purpose, and they are listed too. */

#include "coredcc/base/runtime.h"
#include "coredcc/base/status.h"

#include <cstdint>

namespace ubertopo::dcc {

inline constexpr const char *kGeneratedOverlapsCommand = "ubertopo.generated.overlaps";

/** PartOverlapOptions::total_work of a call: about 4 s at most. */
inline constexpr uint64_t kGeneratedOverlapsWork = 15'000'000;
/** Each list of the answer has at most this many entries. `notes` says how many more there are. */
inline constexpr int kGeneratedOverlapsListed = 50;

coredcc::Status register_generated_overlaps(coredcc::Runtime &rt);

} // namespace ubertopo::dcc
