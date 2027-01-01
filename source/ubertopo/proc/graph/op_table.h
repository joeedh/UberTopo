#pragma once

/* The table of ops and value types that a graph may use.
 *
 * It is ordinary data that a program makes and passes on; there is no global table. Ops and types are only added to it.
 * A program that replaces ops makes another table, from a copy of one with the ops that stay, so that the types keep
 * their indices.
 *
 * The bridge makes coredcc node types from it, and the run side checks a text against it, so both read the
 * same signatures. proc/ knows no geometry: a body or a `Ref` to a face is a type with a name. */

#include "ubertopo/proc/value/list.h"

namespace ubertopo::proc {

struct TypeDef {
  /** An identifier, or several joined by dots. */
  string name;
  TypeKind kind = TypeKind::Opaque;
  /** Enum: its names, which are identifiers. The first one is what a value that was never set means, so it stays the
   * first, under its old or a new name. */
  Vector<string> items;
  /** Enum: items that had another name, or were removed. A list type has those of its fields, from add_list(). */
  Vector<FormerName> former;
  /** Snapshot: what its lines start with, and how many numbers a row has (1 to 4). */
  string row;
  int columns = 0;
  /** List: its fields. Only add_list() makes these types. */
  ListTypePtr list;
  /** Opaque and Ref: all of them, or none if no graph with the type is run. A list type has them
   * from add_list(). */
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

/** What an op's function is called with (proc/run/op_call.h). */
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

/** What the evaluator does itself instead of calling the op's function. */
enum class OpRole : uint8_t {
  Plain,
  FeedbackRead,
  FeedbackWrite,
  /** Its value is one of two inputs, and only that one is evaluated. */
  Switch,
};

/** What an op promises about its results (DEC-025). */
enum class OpTier : uint8_t {
  /** The same bits on every machine and with every compiler: integers, hashes, comparisons, and on
   * doubles + - * / and std::sqrt, std::floor and the like, which are exact there. */
  Exact,
  /** No promise. A strict run (RunOptions::tier) refuses it. */
  FastOnly,
};

struct OpDef {
  string name;
  uint32_t version = 1;
  Vector<InputDef> inputs;
  Vector<OutputDef> outputs;
  Vector<ParamDef> params;
  OpFn fn = nullptr;
  /** The default is FastOnly, so no op counts as exact unless its definition explicitly declares that. */
  OpTier tier = OpTier::FastOnly;
  /** Set by OpTable::add_feedback and OpTable::add_switch. */
  OpRole role = OpRole::Plain;
  /** For an op that puts copies on the rows of a table: the index of the input with that table, a `coll`. Otherwise -1.
   * Its outputs then have to name the row of each copied part in the column `copy_of`. The evaluator reads it for
   * RunOptions::copy_row_keys only. It isn't part of the op's signature, and no hash and no text has it. */
  int copy_rows_input = -1;
  /** Which build of the code `fn` is, for an op that can be replaced while the program runs. 0 for the ops of the
   * product. An op of a plugin has the address of its function: code is never unloaded, so a corrected function has
   * another address, also if only something that it calls was corrected.
   *
   * Two ops with the same name, version and build have to be the same op. It is in the keys of the cache, so that a
   * replaced op doesn't give old results. It isn't part of the op's signature, and no text and no id has it, so that
   * ids of faces stay when an op is corrected. */
  uint64_t build = 0;
};

class OpTable {
public:
  OpTable();

  /** The add functions return the new index, or -1 and say why in @p why. The functions refuse a former name that is
   * also a current name or that appears twice. They also refuse a former name whose target isn't a current name. */
  TypeId add_type(TypeDef type, string &why);
  /** Refused: a `Ref` parameter, a parameter of a type without literals (a value parameter may
   * be a snapshot, a list or a grid), a snapshot, grid or pair socket, a default for a list input, a
   * default for a snapshot or grid parameter, a name that is taken or isn't an identifier. */
  int add_op(OpDef op, string &why);
  /** Adds a list type, and the op `NAME.add` that adds an entry to a list: the optional input
   * `before` of the type, an input for each field, and the output `items`. An enum field is a value
   * parameter of the op and not an input. The op's version is ListDef::version. An op that takes a list has a value
   * parameter of the type and an optional input `before` (OpCall::records()). */
  TypeId add_list(ListDef def, string &why);
  /** Adds `feedback.read.<type>` (input `initial`; outputs `value`, `pair`) and
   * `feedback.write.<type>` (inputs `pair`, `value`). Returns the index of the read; the write
   * is the one after it. Refused for a list or a grid, which a state can't hold. */
  int add_feedback(TypeId type, string &why);
  /** Adds `switch.<type>`: the inputs `choice` (a bool), `no` and `yes`, and the output `value`, which is
   * `yes` if the choice is true. A run evaluates only the side that is chosen, but check() looks at both, and
   * both have to be linked or have a literal. Refused for a snapshot or a grid, which can't be on a link. */
  int add_switch(TypeId type, string &why);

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
  bool valid_list_default(const Value &v, TypeId type) const;

  Vector<TypeDef> types_;
  Vector<OpDef> ops_;
};

/** Whether @p v is a value of @p type that a text can hold: the enum item exists, every number is
 * finite, a list isn't too long, a grid has a correct size and the samples that its hash and size name
 * (or none, if it is a large one). `none` isn't. Equal keys in a list are for check_values(). */
ValueFault check_value(const OpTable &table, const Value &v, TypeId type);

} // namespace ubertopo::proc
