#pragma once

/** \file
 * The kit `ubertopo.procedural`: procedural graphs with all ops of the product, for a host with coredcc
 * (docs/plans/2026-12-24-generated-output.md). A host that doesn't load it has none of this.
 */

#include "ubertopo/dcc/proc/snapshot.h"
#include "ubertopo/proc/graph/op_table.h"

#include "coredcc/base/kit.h"
#include "coredcc/base/runtime.h"

namespace ubertopo::dcc {

/** The kit's id. The graph kind has the same name (kProcKind, kind.h). */
inline constexpr const char *kProcKit = "ubertopo.procedural";

/** Loads the graph kind, a node type for each op of generators::add_all_ops(), the block `ubertopo.Generated`
 * (generated_block.h), the block `ubertopo.Heights` (height_block.h) and the commands of both (generated_commands.h,
 * generated_overlaps.h, height_commands.h). A host also needs a Generators for each document
 * (generators.h), or the blocks show nothing. The kit also registers coredcc's graph and scene blocks and the commands
 * on them, which stay coredcc's; a host may have done that before.
 *
 * It needs the kit `ubertopo` first: `rt.kits().add(ubertopo_kit())` (complex_api.h), then
 * `rt.kits().add(ubertopo_procedural_kit())`. */
coredcc::KitDef ubertopo_procedural_kit();

/** What the kit's node types were registered from. A ProcBridge and proc::run() for the Runtime's graphs need exactly
 * these. */
struct ProcOps {
  proc::OpTable table;
  /** How `terrain.grid` reads an `ubertopo.Heights`. */
  ProcSnapshots snapshots;
};

/** The ops of the kit in this Runtime, or null if it isn't loaded or failed to load. Each Runtime has its own. They
 * never change or move, and they live as long as the Runtime. */
const ProcOps *kit_ops(const coredcc::Runtime &rt);

} // namespace ubertopo::dcc
