#pragma once

/** \file
 * From a procedural GraphDef to the two texts of proc/ (plan 2026-12-23-bridge-spike §3.3).
 *
 * Reads the root and each group definition it uses once, from GraphDef::topology(), into a
 * proc::Program, and leaves everything the IR has a rule for to proc::check(). Nothing is kept
 * between calls: what has to be read again after an edit is stage 5's.
 *
 * What an input without a link gives:
 * - An input that needs a value: `value`, with the literal set on the node, or else the default.
 * - An optional input of an op: `none`, unless a literal is set and in use (GraphDef::usesLiteral),
 *   then `value`. coredcc keeps "set" apart from "at its default", so both can be said, and an
 *   input that nobody touched is one that isn't given.
 * - An input of a group node: `value` if a literal is in use there or the inner interface has a
 *   default. Otherwise `none` if everything it feeds inside accepts `none`, else the type's zero.
 * - An input of the root: as one of a group node, without the literal.
 * So setting the first literal of an optional input changes the graph text, though only
 * contentVersion() moves; and what an input feeds inside a group can change the text of a definition
 * that uses the group.
 */

#include "ubertopo/proc/format.h"

#include "coredcc/base/block_id.h"
#include "coredcc/lib/library.h"

namespace ubertopo::dcc {

/** What a GraphDef gives. */
struct ProcGraph {
  proc::Program program;
  proc::Layout layout;
  proc::RunValues values;
  /** The block of each definition of `program`. */
  proc::Vector<coredcc::BlockId> blocks;
  proc::GraphText graph;
  /** The values text. */
  proc::string run;
};

/** Why a GraphDef has no text. */
struct ProcError {
  enum class Code : uint8_t {
    None,
    /** The block isn't a graph, or not a live one. */
    NotAGraph,
    /** A node, group or root of another kind. */
    WrongKind,
    /** A node type, or an interface socket's type, that isn't registered or isn't in the op table. */
    UnknownType,
    /** The node type was made from another version of the op. */
    OpVersion,
    MissingGroup,
    /** A link that coredcc reports as not working. */
    BrokenLink,
    /** A link to a socket inside a group (coredcc's graph/interior.h), which the IR doesn't have. */
    InteriorLink,
    /** proc::check() or check_values() refused it; `ir` says why. */
    Ir,
  };
  Code code = Code::None;
  proc::ErrorCode ir = proc::ErrorCode::None;
  /** The definition: its block and the block's name. */
  coredcc::BlockId block;
  proc::string graph;
  /** The NodeId, or the id of an interface socket; 0 when it is about the whole definition. */
  int64_t node = 0;
  proc::string message;

  /** `ramp/12: input pair isn't linked to a feedback read` */
  proc::string describe() const;
};

/** @p table must be the one the node types were registered from. @p out is only complete when it
 * returns true. */
bool translate_proc_graph(const coredcc::Library &lib, coredcc::BlockHandle root, const proc::OpTable &table,
                          const proc::Limits &limits, ProcGraph &out, ProcError &error);

} // namespace ubertopo::dcc
