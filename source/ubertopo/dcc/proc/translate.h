#pragma once

/** \file
 * From a procedural GraphDef to the two texts of proc/ (plan 2026-12-23-bridge-spike §3.3): the
 * results and the errors, and a translation that keeps nothing. bridge.h has the one that does.
 *
 * What an input without a link gives:
 * - An input that needs a value: `value`, with the literal set on the node, or else the default.
 * - An optional input of an op: `none`, unless a literal is set and in use (GraphDef::usesLiteral),
 *   then `value`. coredcc keeps "set" apart from "at its default", so both can be said, and an
 *   input that nobody touched is one that isn't given.
 * - An input of a group node: `value` if a literal is in use there or the inner interface has a
 *   default. Otherwise `none` if everything it feeds inside accepts `none`, else the type's zero.
 * - An input of the root: as one of a group node, without the literal.
 * - An input of a list type is `none` in all of these places, as such a socket has no literal. A list that is
 *   written down stands in a parameter.
 * So setting the first literal of an optional input changes the graph text, though only
 * contentVersion() moves; and what an input feeds inside a group can change the text of a definition
 * that uses the group.
 *
 * A link to or from a socket that isn't there counts as no link, as it does in coredcc, and gives a
 * warning.
 *
 * A stored value of a parameter that doesn't fit the parameter's definition is an error (PD-016), and the
 * document keeps it. GraphDef::paramValue() would give the default without saying so. A field that a list's
 * entries don't have yet isn't one: they get the field's default.
 *
 * A stored name that isn't an item of its enum is an error in the same way, at an input without a link, an
 * optional one too, and in the interface's default where it is used. coredcc would take the default there, or
 * say that nothing is set.
 *
 * A stored value that has no place in its node gives a warning, and the document keeps it: one of an input or parameter
 * that the op doesn't have, one of an input of another kind of value, or one of a parameter that names a block now.
 *
 * A parameter that points to no block is an error for a snapshot type. For a grid type it is the grid without
 * samples, and the op decides whether that is an error.
 *
 * An entry of a list without a key, in a parameter or made by `NAME.add`, gives a warning if the list's type
 * has a key: the ids that are made from it, and its random picks, depend on its place in the list.
 */

#include "ubertopo/dcc/proc/snapshot.h"
#include "ubertopo/proc/text/format.h"

#include "coredcc/base/block_id.h"
#include "coredcc/lib/library.h"

namespace ubertopo::dcc {

/** What a GraphDef gives. */
struct ProcGraph {
  /** Its definitions may include some that the root doesn't reach. */
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  /** The block of each definition of `program`; null where there is none. */
  proc::Vector<coredcc::BlockId> blocks;
  proc::GraphText graph;
  /** The values text. */
  proc::string run;
};

/** Where something is in a document. */
struct ProcPlace {
  /** The definition: its block and the block's name. */
  coredcc::BlockId block;
  proc::string graph;
  /** The NodeId, or the id of an interface socket; 0 when it is about the whole definition. */
  int64_t node = 0;
  proc::string message;
  /** For an error of a run, the row for which its group ran: `for row 4 (key "store")` (proc::Error::row). */
  proc::string row = {};

  /** `ramp/12: input pair isn't linked to a feedback read`, or with a row `ramp/12 (for row 4 (key "store")): ...` */
  proc::string describe() const;
};

/** Why a GraphDef has no text. */
struct ProcError : ProcPlace {
  enum class Code : uint8_t {
    None,
    /** The block isn't a graph, or not a live one. */
    NotAGraph,
    /** A node, group or root of another kind. */
    WrongKind,
    /** A node type, or an interface socket's type, that isn't registered or isn't in the op table. */
    UnknownType,
    /** The node was saved with another version of its op, or its type was made from one. */
    OpVersion,
    MissingGroup,
    /** A script beside other nodes. */
    Script,
    /** A link to a socket inside a group (coredcc's graph/interior.h), which the IR doesn't have. */
    InteriorLink,
    /** proc::check() or check_values() refused it; `ir` says why. */
    Ir,
    /** A parameter points to a block that can't be read. Also one of a snapshot type that points to none. */
    Snapshot,
    /** A parameter's stored value doesn't fit its definition. */
    Param,
    /** A stored name isn't an item of the enum: an input's literal, with the node, or an interface's default,
     * with the socket's id. */
    Key,
    /** Only with ProcBridge::check_stamps(): a block's content is another one, and its stamp is the same. */
    Stamp,
    /** The graph was translated, but its run failed (run_error()). `ir` says why. */
    Run,
    /** The run succeeded, but its result can't be shown (generators.h). */
    Output,
  };
  Code code = Code::None;
  proc::ErrorCode ir = proc::ErrorCode::None;
};

/** Where in the document proc::run() failed for a graph that a translation gave: the block and the node, also if they
 * are inside a group. An error that isn't about one definition, such as a limit of the run, names the root. */
ProcError run_error(const coredcc::Library &lib, const ProcGraph &graph, const proc::Error &error);

/** The same trouble in the same place. The graph's name isn't compared, as a graph can be renamed. */
bool same_error(const ProcError &a, const ProcError &b);

/** @p table and @p snapshots must be those that the node types were registered from. @p out is only
 * complete when it returns true. @p warnings, when given, gets ProcBridge::warnings(). */
bool translate_proc_graph(const coredcc::Library &lib, coredcc::BlockHandle root, const proc::OpTable &table,
                          const proc::Limits &limits, ProcGraph &out, ProcError &error,
                          const ProcSnapshots &snapshots = ProcSnapshots(),
                          proc::Vector<ProcPlace> *warnings = nullptr);

} // namespace ubertopo::dcc
