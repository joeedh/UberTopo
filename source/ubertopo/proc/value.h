#pragma once

/* Literals and other values that a text can hold. What flows between nodes at run time (bodies,
 * points) is the evaluator's and isn't here. */

#include "ubertopo/proc/text.h"

namespace ubertopo::proc {

/** Index into OpTable's types. */
using TypeId = int32_t;
inline constexpr TypeId kNoType = -1;

/** One element of a snapshot: an id from the document and its numbers. */
struct SnapshotRow {
  PersistentId id;
  double v[4] = {0, 0, 0, 0};
};

/** A value of one of the types in an OpTable. Which member holds it follows from the type's
 * kind. A Value without a type is `none`. */
struct Value {
  TypeId type = kNoType;
  bool b = false;
  /** Int, and Enum: the item's index. */
  int64_t i = 0;
  /** Float: f[0]. A vector: its components. */
  double f[4] = {0, 0, 0, 0};
  string s;
  /** Snapshot. */
  Vector<SnapshotRow, 1> rows;

  bool is_none() const
  {
    return type == kNoType;
  }
};

} // namespace ubertopo::proc
