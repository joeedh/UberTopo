#pragma once

/* The table of ops and value types that a graph may use.
 *
 * It is ordinary data that a program makes and passes on; there is no global table. The bridge
 * makes coredcc node types from it, and the run side checks a text against it, so both read the
 * same signatures. proc/ knows no geometry: a body or a `Ref` to a face is a type with a name. */

#include "ubertopo/proc/object.h"
#include "ubertopo/proc/value.h"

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
  /** What ties a feedback.read to its feedback.write. */
  Pair,
};

struct TypeDef {
  /** An identifier, or several joined by dots. */
  string name;
  TypeKind kind = TypeKind::Opaque;
  /** Enum: its names, which are identifiers. */
  Vector<string> items;
  /** Snapshot: what its lines start with, and how many numbers a row has (1 to 4). */
  string row;
  int columns = 0;
  /** Opaque and Ref: all of them, or none if no graph with the type is run. */
  TypeFns fns;
};

/** The types every table has. */
inline constexpr TypeId kBool = 0;
inline constexpr TypeId kInt = 1;
inline constexpr TypeId kFloat = 2;
inline constexpr TypeId kString = 3;
inline constexpr TypeId kVec2 = 4;
inline constexpr TypeId kVec3 = 5;
inline constexpr TypeId kVec4 = 6;
inline constexpr TypeId kPair = 7;

/** What an op's function is called with (proc/op_call.h). */
class OpCall;
using OpFn = void (*)(OpCall &call);

struct InputDef {
  string name;
  TypeId type = kNoType;
  /** Whether it may be `none`. */
  bool optional = false;
  /** What a new node has; without a type, the type's zero. The text never relies on it. */
  Value default_value;
};
struct OutputDef {
  string name;
  TypeId type = kNoType;
};
struct ParamDef {
  string name;
  TypeId type = kNoType;
  /** Structural: part of the graph's text. Otherwise a value, which can change without the
   * graph being translated again. */
  bool structural = false;
  Value default_value;
};

enum class OpRole : uint8_t { Plain, FeedbackRead, FeedbackWrite };

struct OpDef {
  string name;
  uint32_t version = 1;
  Vector<InputDef> inputs;
  Vector<OutputDef> outputs;
  Vector<ParamDef> params;
  OpFn fn = nullptr;
  /** Set by OpTable::add_feedback. */
  OpRole role = OpRole::Plain;
};

class OpTable {
public:
  OpTable();

  /** The add functions return the new index, or -1 and say why in @p why. */
  TypeId add_type(TypeDef type, string &why);
  /** Refused: a `Ref` parameter, a parameter of a type without literals (a value parameter may
   * be a snapshot), a snapshot or pair socket, a name that is taken or isn't an identifier. */
  int add_op(OpDef op, string &why);
  /** Adds `feedback.read.<type>` (input `initial`; outputs `value`, `pair`) and
   * `feedback.write.<type>` (inputs `pair`, `value`). Returns the index of the read; the write
   * is the one after it. */
  int add_feedback(TypeId type, string &why);

  const TypeDef *type(TypeId id) const
  {
    return id >= 0 && size_t(id) < types_.size() ? &types_[id] : nullptr;
  }
  const OpDef *op(int index) const
  {
    return index >= 0 && size_t(index) < ops_.size() ? &ops_[index] : nullptr;
  }
  int op_count() const
  {
    return int(ops_.size());
  }
  int type_count() const
  {
    return int(types_.size());
  }
  TypeId find_type(std::string_view name) const;
  int find_op(std::string_view name) const;

  /** Whether the type's values can be written as a literal. */
  bool has_literal(TypeId id) const;
  /** Whether an output of @p from may feed an input of @p to: the same type, or int and float. */
  static bool converts(TypeId from, TypeId to)
  {
    return from == to || (from == kInt && to == kFloat) || (from == kFloat && to == kInt);
  }

private:
  int insert(OpDef op, string &why);
  bool valid_default(const Value &v, TypeId type) const;

  Vector<TypeDef> types_;
  Vector<OpDef> ops_;
};

/** Whether @p v is a value of @p type that a text can hold: the enum item exists, every number is
 * finite. `none` isn't. */
enum class ValueFault : uint8_t { Ok, WrongType, NotFinite };
ValueFault check_value(const OpTable &table, const Value &v, TypeId type);

} // namespace ubertopo::proc
