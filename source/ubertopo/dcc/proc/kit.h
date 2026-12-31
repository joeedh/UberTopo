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

/** What the node types of procedural graphs were registered from. A ProcBridge and proc::run() for the Runtime's graphs
 * need exactly these. */
struct ProcOps {
  /** The ops of the product first, and after them those of plugins. */
  proc::OpTable table;
  /** How `terrain.grid` reads an `ubertopo.Heights`. */
  ProcSnapshots snapshots;
  /** Goes up with each change of the ops of plugins. A plugin that has only commands doesn't move it. */
  uint64_t revision = 0;
};

/** The ops of the kit in this Runtime, or null if it isn't loaded or failed to load. Each Runtime has its own. They stay
 * at this address as long as the Runtime lives, but the table changes when a plugin with nodes is loaded, replaced or
 * removed. `revision` tells that.
 *
 * - After a change, a ProcBridge that was made before must not be used again, since it keeps indices of ops and socket
 *   types. The same goes for a ProcGraph that it gave, and for any index of an op.
 * - The indices of the types stay, and so do those of the product's ops. A proc::Cache and a proc::State can be kept.
 * - The table doesn't change while a ProcOpsInUse is there. */
const ProcOps *kit_ops(const coredcc::Runtime &rt);

/** While one is there, loading, replacing or removing a plugin with nodes is Busy in this Runtime. For whoever runs graphs
 * with kit_ops() and calls somebody else in between, who might do that: Generators::update() has one, because it tells
 * watchers of new shapes between two blocks. Does nothing without the kit. */
class ProcOpsInUse {
public:
  explicit ProcOpsInUse(const coredcc::Runtime &rt);
  ~ProcOpsInUse();
  ProcOpsInUse(const ProcOpsInUse &) = delete;
  ProcOpsInUse &operator=(const ProcOpsInUse &) = delete;

private:
  int *count_ = nullptr;
};

} // namespace ubertopo::dcc
