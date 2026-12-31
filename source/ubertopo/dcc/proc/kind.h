#pragma once

/** \file
 * Procedural graphs in a document: the coredcc graph kind, and node types made from an op table
 * (plan 2026-12-23-bridge-spike §3.2). coredcc compiles such a graph (it has no kernels);
 * translate.h turns it into the IR of proc/.
 *
 * A host gets the kind with all ops of the product by loading the kit `ubertopo.procedural` (kit.h).
 * register_complex doesn't call this, so a host without that kit doesn't have it.
 */

#include "ubertopo/dcc/proc/migrations.h"
#include "ubertopo/dcc/proc/snapshot.h"
#include "ubertopo/proc/graph/op_table.h"

#include "coredcc/base/runtime.h"

namespace ubertopo::dcc {

/** The kind of a procedural graph's GraphDef. */
inline constexpr const char *kProcKind = "ubertopo.procedural";

/** Before the name of an op, or of a type that coredcc doesn't have itself, where coredcc wants a name: node type
 * `proc.num.add`, socket type `proc.body`. */
inline constexpr const char *kProcPrefix = "proc.";

/** What the names of ops from C++ plugins start with (plugin_nodes.h), and no others, so a plugin `terrain` can't take a
 * name that the product needs later. The node `mytools.fin` of a plugin has the node type `proc.plugin.mytools.fin`. */
inline constexpr const char *kPluginOpPrefix = "plugin.";

/** The node type of a script. A graph whose only node is one is a script: its interface is the
 * signature. The node has no sockets, and its one parameter is the text. */
inline constexpr const char *kProcScript = "proc.script";
inline constexpr const char *kProcScriptText = "text";
inline constexpr uint32_t kProcScriptVersion = 1;

/** The coredcc socket type of a type in the table: coredcc's own for a number, a string and the like, and
 * `proc.` and its name for an enum, an opaque type, a `Ref`, a list (links carry lists) and `pair`. Empty
 * for a snapshot and a grid, which no socket can have. */
proc::string proc_socket_name(const proc::TypeDef &type);

/**
 * Registers the kind, the socket types that the ops of @p table use, a node type for every op, and that of
 * scripts. The checks come first: what can be known to fail before registering leaves nothing registered.
 *
 * - An opaque, `Ref` or list type, and `pair`, become payload types by name. A host that makes values of such
 *   a type may register its C++ type under the same name, before or after.
 * - An enum type becomes an enum socket type with its items in their order, whose numbers are their indices, and
 *   the first item as default. An input has the op's own default. The document stores the item's name.
 * - A type that only parameters use needs no socket type and gets none. An enum parameter is an Enum in
 *   coredcc, whose numbers are the items' indices.
 * - A list parameter becomes a list of structs, with the type's fields and their defaults. So an author
 *   edits it with `core.list.insert`, `remove` and `move`, and sets a field by its path.
 * - A snapshot or grid parameter becomes a pointer to a block, of the type that its kind in @p snapshots
 *   names. The node keeps that block alive.
 * - If the ops use the types `row`, `coll` and `column`, conversions are registered from `coll` to `row`, and to
 *   `column` from each type that a group which runs for each row can give (proc/graph/row_groups.h). coredcc
 *   refuses such links without one. Nobody calls them: translate.h reads only the definitions, and proc::check()
 *   refuses such a link where no group runs for each row. A conversion that is there already stays.
 * - Unsupported for an op with a snapshot or grid parameter whose type has no kind, or a kind that can't
 *   make it.
 * - InvalidArgument for an op whose name starts with `plugin.` (kPluginOpPrefix).
 * - Calling it again with the same ops, or with more, is fine, and two tables may have types in common.
 *   AlreadyExists for an op that is registered with another version, for one that is named `script`, and for a
 *   socket type of the name that has other items or is of another sort. What it registers can't be replaced; only the
 *   ops of plugins can (plugin_ops.h).
 * - Graphs that are read from then on have their old nodes migrated with @p steps and the former names in @p table
 *   (migrations.h). InvalidArgument for two steps of one version, and for one that would never run.
 */
coredcc::Status register_proc_graphs(coredcc::Runtime &rt, const proc::OpTable &table,
                                     const ProcSnapshots &snapshots = ProcSnapshots(),
                                     std::span<const MigrationStep> steps = {});

} // namespace ubertopo::dcc
