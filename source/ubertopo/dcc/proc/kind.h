#pragma once

/** \file
 * Procedural graphs in a document: the coredcc graph kind, and node types made from an op table
 * (plan 2026-12-23-bridge-spike §3.2). coredcc compiles such a graph (it has no kernels);
 * translate.h turns it into the IR of proc/.
 *
 * register_complex doesn't call this, so no host sees the kind yet.
 */

#include "ubertopo/dcc/proc/snapshot.h"
#include "ubertopo/proc/op_table.h"

#include "coredcc/base/runtime.h"
#include "coredcc/graph/payload.h"

namespace ubertopo::dcc {

/** The kind of a procedural graph's GraphDef. */
inline constexpr const char *kProcKind = "ubertopo.procedural";

/** Before the name of an op or of a type without literals, where coredcc wants a name: node type
 * `proc.num.add`, socket type `proc.body`. */
inline constexpr const char *kProcPrefix = "proc.";

/** The node type of a script. A graph whose only node is one is a script: its interface is the
 * signature. The node has no sockets, and its one parameter is the text. */
inline constexpr const char *kProcScript = "proc.script";
inline constexpr const char *kProcScriptText = "text";
inline constexpr uint32_t kProcScriptVersion = 1;

/** What the link between a feedback read and its write carries: nothing. Only its socket type is
 * used, which keeps the `pair` sockets from linking to anything else. */
struct FeedbackPair {
};

/** The coredcc socket type of a type in the table; empty for one that no socket can have (an enum,
 * a snapshot, a grid). A list type has one, `proc.` and its name, as links carry lists. */
proc::string proc_socket_name(const proc::TypeDef &type);

/**
 * Registers the kind, a node type for every op in @p table, and that of scripts. Adds no node type if
 * it fails.
 *
 * - An opaque, `Ref` or list type of the table needs its socket type first: coredcc makes payload socket
 *   types from C++ types only. add_proc_payloads() (payload.h) makes them from a list of names; a caller
 *   with a C++ type of its own calls `addPayloadType<T>()` with `PayloadTraits<T>` naming `proc.` +
 *   the type's name. FailedPrecondition otherwise, with the name.
 * - A list parameter becomes a list of structs, with the type's fields and their defaults. So an author
 *   edits it with `core.list.insert`, `remove` and `move`, and sets a field by its path.
 * - A snapshot or grid parameter becomes a pointer to a block, of the type that its kind in @p snapshots
 *   names. The node keeps that block alive.
 * - Unsupported for an op with an enum input or output, since coredcc has no enum sockets, and for
 *   one with a snapshot or grid parameter whose type has no kind, or a kind that can't make it.
 * - Calling it again with the same ops, or with more, is fine. AlreadyExists for an op that is
 *   registered with another version, and for one that is named `script`.
 */
coredcc::Status register_proc_graphs(coredcc::Runtime &rt, const proc::OpTable &table,
                                     const ProcSnapshots &snapshots = ProcSnapshots());

} // namespace ubertopo::dcc

template <> struct coredcc::PayloadTraits<ubertopo::dcc::FeedbackPair> {
  static constexpr const char *name = "proc.pair";
};
