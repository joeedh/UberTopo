#pragma once

/** \file
 * Internal: ops of plugins in the table of the kit `ubertopo.procedural` (kit_ops()), with their node types in coredcc
 * (docs/design/procedural-plugin-ops.md). They can be added, replaced and removed while no graph runs.
 *
 * Each plugin always gives all of its ops, so the same call adds the new ones, replaces those that differ, and removes
 * those that are missing. No ops at all removes the plugin's.
 *
 * Both functions belong inside the scope of the plugin's kit (coredcc::KitScope), which owns the node types. For
 * check_plugin_ops() that scope may have no kit yet, as it is while coredcc checks a plugin for the first time.
 */

#include "ubertopo/proc/graph/op_table.h"

#include "coredcc/base/runtime.h"
#include "coredcc/base/status.h"

#include <span>
#include <string_view>

namespace ubertopo::dcc::detail {

/**
 * Finds everything that could make set_plugin_ops() fail for these ops now, and changes nothing. @p owner is the
 * plugin's id. The types of the ops are indices in the kit's table: those of the product, which no change of plugins
 * moves. OpDef::build may be 0, and is then the address of the function. That is right as long as the code of a plugin is
 * never unloaded, which coredcc promises.
 *
 * - Busy while a ProcOpsInUse is there (a Generators updates a document), a command runs, an undo group is open or
 *   coredcc evaluates a graph.
 * - FailedPrecondition without the kit `ubertopo.procedural`.
 * - AlreadyExists for a name that the product, another plugin or another kit has; the error names it.
 * - InvalidArgument for an op without a function, and for what OpTable::add_op() refuses. The ops are tried on those of
 *   the product and of the other plugins, without the old ones of this plugin.
 * - What coredcc says about a socket type or a node type that it can't have.
 */
coredcc::Status check_plugin_ops(coredcc::Runtime &rt, std::string_view owner, std::span<const proc::OpDef> ops);

/**
 * Makes these the ops of the plugin, after the same checks. A refusal by them changes nothing.
 *
 * - The kit has a new table, the product's ops first, and ProcOps::revision goes up. If the plugin has the same ops
 *   already, nothing changes, not even the revision.
 * - coredcc gets the node types. One whose sockets and parameters are the same stays as it is, so a corrected function
 *   changes nothing in any document.
 * - A socket type that no op had before is registered, and belongs to the kit `ubertopo.procedural`. It stays when the op
 *   goes.
 * - The function isn't expected to fail after the checks. If the function does fail, the plugin is left with no ops and
 *   no node types.
 * - The function skips a node type of the plugin that is gone already (or that the plugin's kit doesn't own any more).
 */
coredcc::Status set_plugin_ops(coredcc::Runtime &rt, std::string_view owner, std::span<const proc::OpDef> ops);

/** Whether the plugin has exactly these ops, and coredcc has their node types: set_plugin_ops() would change nothing.
 * Inside the scope of the plugin's kit too. */
bool has_plugin_ops(const coredcc::Runtime &rt, std::string_view owner, std::span<const proc::OpDef> ops);

} // namespace ubertopo::dcc::detail
