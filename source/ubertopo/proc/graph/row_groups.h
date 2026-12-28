#pragma once

/* The groups that run once for each row of a table (docs/plans/2026-12-28-small-site/ops.md).
 *
 * A definition can have one input of the type `row`. A group node that has a table linked to it runs the definition
 * once for each row, and each of its outputs is a column with the ids of the table's rows. Nothing marks such a node:
 * check() and run() recognise it by the two types, with table_input(). */

#include "ubertopo/proc/graph/ir.h"

namespace ubertopo::proc {

/** The types that the rule is about. Each is kNoType if the table of ops doesn't have it. */
struct RowTypes {
  TypeId row = kNoType, coll = kNoType, column = kNoType, proto = kNoType, frame = kNoType;

  explicit RowTypes(const OpTable &table);
  /** Whether an output of the type can come from a group that runs for each row: a column can hold its values, and no
   * ids come out with them. */
  bool can_be_cell(TypeId type) const
  {
    return type == kBool || type == kInt || type == kFloat || type == kString || type == kVec3 ||
           (type != kNoType && (type == proto || type == frame));
  }
};

/** For a group node of @p def that runs once for each row: which input gets the table, as an index into the inputs of
 * the group's interface. -1 for every other node. Both definitions have to be sorted (check() does that). A link that
 * leads nowhere gives -1. */
int table_input(const Program &program, const OpTable &table, const RowTypes &types, const Definition &def,
                const Node &node);

} // namespace ubertopo::proc
