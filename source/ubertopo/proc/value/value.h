#pragma once

/* Literals and other values that a text can hold. The evaluator defines the run-time values
 * that pass between nodes (bodies, points), so this file omits those types. */

#include "ubertopo/proc/value/object.h"

namespace ubertopo::proc {

enum class TypeKind : uint8_t {
  Bool,
  Int,
  Float,
  String,
  Vec2,
  Vec3,
  Vec4,
  /** One of a list of names. */
  Enum,
  /** Made by nodes only: a body, points. */
  Opaque,
  /** Names an element by persistent id. Made by nodes only, never a literal (DEC-025). */
  Ref,
  /** Rows of an id and numbers, taken from the document. Only a parameter can be one. */
  Snapshot,
  /** Records of literals (proc/value/list.h). A value parameter, or a value on links; no literal. */
  List,
  /** Rows and columns of numbers without ids (proc/value/grid.h). Only a value parameter can be one. */
  Grid,
  /** What ties a feedback.read to its feedback.write. */
  Pair,
};

/** Index into OpTable's types. */
using TypeId = int32_t;
inline constexpr TypeId kNoType = -1;

/** One element of a snapshot: an id from the document and its numbers. */
struct SnapshotRow {
  PersistentId id;
  double v[4] = {0, 0, 0, 0};
};

/** Which grid a value is: the hash of the samples, and their size. */
struct GridName {
  Hash128 hash;
  int64_t rows = 0;
  int64_t columns = 0;

  /** The grid without samples. Its hash may be left out here. */
  bool empty() const
  {
    return rows == 0 && columns == 0;
  }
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
  /** Grid. An op doesn't rely on it: OpCall::grid() has the size of the samples that are there. */
  GridName grid;
  /** List: a List (proc/value/list.h), which the value shares with its copies. Null is the empty list.
   * Grid: a Grid (proc/value/grid.h), or null if there is only its name. */
  ObjectPtr object;

  bool is_none() const
  {
    return type == kNoType;
  }
};

/** How many numbers a literal of the kind has: 0 for one that isn't of numbers. */
inline int components(TypeKind kind)
{
  switch (kind) {
  case TypeKind::Float:
    return 1;
  case TypeKind::Vec2:
    return 2;
  case TypeKind::Vec3:
    return 3;
  case TypeKind::Vec4:
    return 4;
  default:
    return 0;
  }
}

/** What is wrong with a value, if a text can't hold it as one of its type. */
enum class ValueFault : uint8_t {
  Ok,
  WrongType,
  NotFinite,
  /** A list with too many entries, or a grid with too many samples. */
  TooLarge,
};

} // namespace ubertopo::proc
