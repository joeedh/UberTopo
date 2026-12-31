#pragma once

/** \file
 * Lists and arrays: making, indexing, stacking and combining them along an axis. */

#include <cstdint>

#include "litestl/util/span.h"
#include "ubertopo/implicit/lang/context.h"
#include "ubertopo/implicit/lang/tokens.h"
#include "ubertopo/implicit/lang/value.h"

namespace ubertopo::implicit::lang {

/** Makes a list, tuple, range or rows with @p count unset elements. False if that is too long. */
bool make_list(Context &context, Value::Kind kind, int64_t count, Value &out);
/** @p dimensions: 1 or 2. With 1, @p columns is 1. The type `whole` becomes `number`. */
bool make_array(Context &context, int dimensions, int64_t rows, int64_t columns, NumberType type, Array *&out);
/** Instead of a count of columns: the shape is (n,). */
inline constexpr int64_t kOneNumber = -1;
/** False if @p columns is 0. */
bool make_points(Context &context, int64_t columns, bool condition, Points *&out);

/** How many elements a loop over the value has. False if there can't be a loop over it. */
bool length(Context &context, const Value &value, int32_t &out);
/** Element @p i of a value that has a length. */
bool element(Context &context, const Value &value, int32_t i, Value &out);

/** Whether a list has values for each point, itself or in one of its lists. */
bool has_points(Context &context, const Value &list, bool &out);
/** A list of numbers, or of lists of equal length, as an array. */
bool to_array(Context &context, const Value &value, const Array *&out);
/** Conditions become the numbers 0 and 1. Anything else stays as it is. */
bool to_numbers(Context &context, const Value &value, Value &out);
/** A known number that is whole, as in `range(n)`. @p what: "the index". */
bool to_whole(Context &context, const Value &value, std::string_view what, int64_t &out);

/** One of the indices between the brackets. */
struct Index {
  enum class Kind : uint8_t { value, slice };
  Kind kind = Kind::value;
  Value value;    /* a number, None, or a list */
  Value bound[3]; /* of a slice: first, end and step, unset or None if they were left out */
};
/** `value[index, index]` */
bool subscript(Context &context, const Value &value, util::span<const Index> indices, Value &out);

/** `np.stack`; @p axis is 0 or 1. */
bool stack(Context &context, const Value &values, int axis, Value &out);
/** `np.array` */
bool array_of(Context &context, const Value &value, Value &out);

enum class Combine : uint8_t { sum, mean, minimum, maximum, norm };
/** `np.sum` and the like; @p axis may be unset. */
bool combine(Context &context, Combine how, const Value &value, const Value &axis, Value &out);
/** `np.cross` */
bool cross(Context &context, const Value &a, const Value &b, Value &out);

} // namespace ubertopo::implicit::lang
