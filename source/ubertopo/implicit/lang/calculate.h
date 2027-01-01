#pragma once

/** \file
 * Calculations with values: on known numbers at once, and with nodes on values for each point. */

#include <cstdint>

#include "litestl/util/span.h"
#include "ubertopo/implicit/lang/context.h"
#include "ubertopo/implicit/lang/tokens.h"
#include "ubertopo/implicit/lang/value.h"

namespace ubertopo::implicit::lang {

/** What is done with each element by itself. */
enum class Fn : uint8_t {
  add, subtract, multiply, divide, floor_divide, modulo, power, minimum, maximum, hypot, arctan2,
  less, less_equal, greater, greater_equal, equal, not_equal,
  logic_and, logic_or, /* elements that aren't 0 are true */
  bits_and, bits_or,   /* of whole numbers */
  negate, logic_not, bits_not, abs, sign, floor, ceil, sqrt, exp, log, sin, cos, tan, arcsin, arccos, radians, degrees,
  length3,             /* of a vector with 3 coordinates */
  where,               /* (condition, value if true, value if false) */
};

/** Applies @p fn to up to 3 values with NumPy's rules for shapes. Lists count as arrays. */
bool apply(Context &context, Fn fn, util::span<const Value> values, Value &out);
inline bool apply(Context &context, Fn fn, const Value &a, Value &out)
{
  return apply(context, fn, util::span<const Value>(&a, 1), out);
}
bool apply(Context &context, Fn fn, const Value &a, const Value &b, Value &out);

/** An operator of the language: + - * / // % @ ** & | */
bool calculate(Context &context, Symbol symbol, const Value &a, const Value &b, Value &out);
/** One of < > <= >= == != */
bool compare(Context &context, Symbol symbol, const Value &a, const Value &b, Value &out);
/** -a, +a or ~a. */
bool calculate_sign(Context &context, Symbol symbol, const Value &a, Value &out);
/** `a @ b` */
bool matrix_product(Context &context, const Value &a, const Value &b, Value &out);

/** Whether a known value counts as true. */
bool truth(Context &context, const Value &a, bool &out);

} // namespace ubertopo::implicit::lang
