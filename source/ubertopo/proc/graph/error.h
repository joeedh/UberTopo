#pragma once

/* What is wrong with a graph or a text. A function that can fail returns false and fills an
 * Error: the first thing it found. */

#include "ubertopo/proc/text/text.h"

#include <memory>

namespace ubertopo::proc {

struct PartialMesh;

enum class ErrorCode : uint8_t {
  None,
  /** The text ends before its `end` line. */
  Truncated,
  /** A line that isn't one of the format's. */
  Malformed,
  /** Correct, but not written the one way the format allows (order, spacing, number form). */
  NotCanonical,
  /** Over one of the Limits. */
  TooLarge,
  UnknownOp,
  /** The op table has another version of the op. */
  OpVersion,
  UnknownType,
  MissingDefinition,
  MissingNode,
  /** No input, output, parameter or interface socket of that name or id. */
  MissingSocket,
  /** An input, parameter or result that has to be given and isn't. */
  MissingInput,
  /** A literal that isn't one of its type. */
  WrongType,
  /** A link between types that don't convert. */
  NoConversion,
  /** `value` on an input whose type has no literals. */
  NoLiteral,
  /** `value` on an input that takes a Ref: a Ref only comes from a node (DEC-025). */
  RefLiteral,
  /** `none` for something that needs a value. */
  NoneNotAllowed,
  /** NaN, infinity, or a number no double can hold. */
  NotFinite,
  /** Also two entries of a list with one key. */
  DuplicateId,
  Cycle,
  /** A definition that contains itself. */
  Recursion,
  /** A feedback node without exactly one partner of its type. */
  FeedbackPair,
  /** The values belong to another graph text. */
  WrongGraph,
  /** A script that can't be read. The message has the line and column in the script. */
  Script,
  /** An op or a type that is used in a run and has no functions. */
  NoFunction,
  /** What an op's function reported, or an output it didn't give. */
  OpFailed,
  /** Ids that break the rule of proc/run/ids.h, such as two elements with one id. */
  Ids,
  /** A grid that an op needs and that RunOptions::data didn't give: none, or another one. */
  Data,
  /** An op that isn't exact, in a strict run (RunOptions::tier). */
  NotStrict,
};

struct Error {
  ErrorCode code = ErrorCode::None;
  /** Index into Program::defs, or -1. */
  int def = -1;
  /** Definition::label of it. */
  string def_label;
  /** The node, or for a result the interface output; 0 where neither applies. */
  int64_t node = 0;
  /** In a run: the group nodes from the root to the node, and the node itself, as `30/9/41`. */
  string instance;
  /** In a run, inside a group that runs once for each row of a table: which row it was, as `for row 4 (key "store")`. If
   * several groups do that, the innermost comes first. */
  string row;
  /** From 1; 0 when the error isn't about a line. */
  int line = 0;
  string message;
  /** OpFailed: the op can show what it had made until then (OpCall::show_partial()). */
  bool partial_available = false;
  /** Only with RunOptions::partial_results: that, or null. */
  std::shared_ptr<const PartialMesh> partial;

  /** For people: `line 12, d1/41: ...`. */
  string describe() const;
};

} // namespace ubertopo::proc
