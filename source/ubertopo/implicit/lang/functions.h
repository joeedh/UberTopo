#pragma once

/** \file
 * The functions that a program can call without defining them. */

#include <string_view>

#include "litestl/util/span.h"
#include "ubertopo/implicit/lang/context.h"
#include "ubertopo/implicit/lang/value.h"

namespace ubertopo::implicit::lang {

inline constexpr int kMostParameters = 8;

/** Of a call, in the order of the function's parameters. */
struct Arguments {
  const Value *values = nullptr;
  int32_t count = 0; /* all parameters, or for a function with any number of arguments, how many there are */

  const Value &operator[](int i) const
  {
    return values[i];
  }
  bool given(int i) const
  {
    return i < count && !values[i].is(Value::Kind::unset);
  }
};

struct LibraryFunction {
  std::string_view name;
  /** Their names with spaces between them, and `?` after those that can be left out. `*`: any number of arguments
   * without names. */
  std::string_view parameters;
  bool (*call)(Context &context, const Arguments &arguments, Value &out);
};

/** Those of `np`, those of Python, and the shapes with their positions and joints. */
util::span<const LibraryFunction> np_functions();
util::span<const LibraryFunction> python_functions();
util::span<const LibraryFunction> shape_functions();

/** As a program writes it: `np.sin`, or `box`. */
util::string full_name(const LibraryFunction &function);

struct NamedValue {
  std::string_view name;
  int32_t number = -1; /* of the name in the program */
  Value value;
};

/** Finds the parameter of each argument and calls the function. */
bool call_library(Context &context, const LibraryFunction &function, util::span<const Value> values,
                  util::span<const NamedValue> named, Value &out);

} // namespace ubertopo::implicit::lang
