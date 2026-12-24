#pragma once

/* Literals and other values that a text can hold. What flows between nodes at run time (bodies,
 * points) is the evaluator's and isn't here. */

#include "ubertopo/proc/object.h"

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
  /** Records of literals (proc/list.h). A value parameter, or a value on links; no literal. */
  List,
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
  /** List: a List (proc/list.h), which the value shares with its copies. Null is the empty list. */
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
  /** A list with too many entries. */
  TooLarge,
};

} // namespace ubertopo::proc
