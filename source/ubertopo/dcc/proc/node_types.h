#pragma once

/** \file
 * Internal: the coredcc node types and socket types that the ops of a table need. Used where the kind is registered
 * (kind.cc) and where the ops of plugins come and go (plugin_ops.cc).
 */

#include "ubertopo/dcc/proc/snapshot.h"
#include "ubertopo/proc/graph/op_table.h"

#include "coredcc/base/runtime.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/socket_type.h"

namespace ubertopo::dcc::detail {

/** `proc.` and the op's name. */
proc::string node_type_name(const proc::string &op);

/** Whether coredcc can have sockets and parameters of the op's types. It finds everything that would make
 * add_socket_types() fail. @p used has an entry for each type of the table: those whose socket type the op needs are
 * set to 1. */
coredcc::Status check_op(coredcc::Runtime &rt, const proc::OpTable &table, const ProcSnapshots &snapshots,
                         const proc::OpDef &op, proc::Vector<uint8_t> &used);

/** The node type of an op. The kind and the socket types have to be registered. */
coredcc::NodeTypeDef node_type(const proc::OpTable &table, const ProcSnapshots &snapshots, const proc::OpDef &op);

/** The same for a check before the kind and the socket types are registered. Something else stands in for what isn't
 * there yet, so coredcc can check the rest. */
coredcc::NodeTypeDef node_type_to_check(coredcc::Runtime &rt, const proc::OpTable &table,
                                        const ProcSnapshots &snapshots, const proc::OpDef &op);

/** Registers the socket types in @p used that aren't there yet, and the conversions that links into and out of a group
 * for each row need, for all socket types that are there. The kit whose scope is open owns the socket types. */
coredcc::Status add_socket_types(coredcc::Runtime &rt, const proc::OpTable &table, const proc::Vector<uint8_t> &used);

} // namespace ubertopo::dcc::detail
