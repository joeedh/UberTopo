#pragma once

/* The values of a program: what can change without its graph being translated again. */

#include "ubertopo/proc/graph/ir.h"

namespace ubertopo::proc {

/** A place in a definition that takes a literal. */
struct ValueSlot {
  enum class Kind : uint8_t { Param, Input, Result };
  Kind kind = Kind::Param;
  /** Index into Definition::nodes; for a result, into `results`. */
  int at = 0;
  /** Index into OpDef::params, or Input::key. */
  int64_t key = 0;
  TypeId type = kNoType;
};

/** The places of a sorted definition, in the order their values are kept and written: by node, the
 * value parameters and then the inputs that are `value`; then such results. */
void value_slots(const Program &program, const OpTable &table, int def, Vector<ValueSlot> &out);

struct RunValues {
  /** By definition: a value for each of its slots. Empty for one the root doesn't reach. A large grid that
   * was read from a text has no samples (proc/value/data_source.h). */
  Vector<Vector<Value, 1>> defs;
  /** One for each input of the root. `none` where the input accepts it. */
  Vector<Value> inputs;
};

/** Checks that there is a value of the right type for every place. @p layout is check()'s. */
bool check_values(const Program &program, const OpTable &table, const Layout &layout, const RunValues &values,
                  Error &error);

/** The hash that stands in a snapshot's line: over the type's name, the ids and the bits of the
 * numbers. */
Hash128 snapshot_hash(const TypeDef &type, const Value &value);

} // namespace ubertopo::proc
