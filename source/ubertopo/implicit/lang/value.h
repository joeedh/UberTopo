#pragma once

/** \file
 * The values of the language. They refer to memory that belongs to the whole program, so copying one copies no content,
 * and two names can have the same list. */

#include <cstdint>
#include <string_view>

#include "litestl/util/string.h"
#include "ubertopo/implicit/lang/memory.h"
#include "ubertopo/implicit/lang/message.h"

namespace ubertopo::implicit::lang {

struct Function;
struct LibraryFunction;
struct Value;

struct List {
  Value *items = nullptr;
  int32_t count = 0, capacity = 0;
};

/** What a known number is. */
enum class NumberType : uint8_t { truth, whole, number };

/** Known numbers in 1 or 2 dimensions, row by row. An array doesn't change after it is made. */
struct Array {
  int32_t dimensions = 1;
  int32_t size[2] = {0, 1}; /* the second is 1 if there is one dimension */
  NumberType type = NumberType::number; /* or truth. Arrays don't tell whole numbers from others. */
  double *data = nullptr;

  int32_t count() const
  {
    return size[0] * size[1];
  }
  int32_t columns() const
  {
    return size[1];
  }
};

/** Values for each point, which depend on p or could: NumPy's shape (n,), or (n, k). */
struct Points {
  int32_t columns = 0; /* 0: (n,) */
  bool condition = false;
  int32_t *node = nullptr; /* in the graph, one for each column, or a single one */

  int32_t node_count() const
  {
    return columns ? columns : 1;
  }
};

struct Value {
  enum class Kind : uint8_t {
    unset, /* a name without a value, or an argument that was left out */
    none,
    truth,
    whole, /* from -(2^63 - 1) to 2^63 - 1 */
    number,
    text,
    function,
    library,
    list,
    tuple,
    range,
    rows, /* what np.stack makes of values for each point with axis=0: a list, but one can't calculate with it */
    array,
    points,
  };
  Kind kind = Kind::unset;
  int32_t text_size = 0;
  union {
    bool truth;
    int64_t whole;
    double number;
    const char *characters;
    const Function *function;
    const LibraryFunction *library;
    List *list; /* also of a tuple, a range and rows */
    const Array *array;
    const Points *points;
  };

  Value() : whole(0) {}
  static Value of_none()
  {
    Value v;
    v.kind = Kind::none;
    return v;
  }
  static Value of_truth(bool truth)
  {
    Value v;
    v.kind = Kind::truth;
    v.truth = truth;
    return v;
  }
  static Value of_whole(int64_t whole)
  {
    Value v;
    v.kind = Kind::whole;
    v.whole = whole;
    return v;
  }
  static Value of_number(double number)
  {
    Value v;
    v.kind = Kind::number;
    v.number = number;
    return v;
  }
  /** @p number has to fit to the type. */
  static Value of(NumberType type, double number)
  {
    return type == NumberType::truth ? of_truth(number != 0) :
           type == NumberType::whole ? of_whole(int64_t(number)) :
                                       of_number(number);
  }
  static Value of_text(std::string_view text)
  {
    Value v;
    v.kind = Kind::text;
    v.characters = text.data();
    v.text_size = int32_t(text.size());
    return v;
  }
  static Value of_function(const Function *function)
  {
    Value v;
    v.kind = Kind::function;
    v.function = function;
    return v;
  }
  static Value of_library(const LibraryFunction *library)
  {
    Value v;
    v.kind = Kind::library;
    v.library = library;
    return v;
  }
  /** @p kind: list, tuple, range or rows. */
  static Value of_list(Kind kind, List *list)
  {
    Value v;
    v.kind = kind;
    v.list = list;
    return v;
  }
  static Value of_array(const Array *array)
  {
    Value v;
    v.kind = Kind::array;
    v.array = array;
    return v;
  }
  static Value of_points(const Points *points)
  {
    Value v;
    v.kind = Kind::points;
    v.points = points;
    return v;
  }

  bool is(Kind k) const
  {
    return kind == k;
  }
  /** One known number, or True or False. */
  bool is_scalar() const
  {
    return kind == Kind::truth || kind == Kind::whole || kind == Kind::number;
  }
  bool is_sequence() const
  {
    return kind == Kind::list || kind == Kind::tuple || kind == Kind::range;
  }
  bool has_list() const
  {
    return is_sequence() || kind == Kind::rows;
  }
  /** Of a scalar. */
  double as_number() const
  {
    return kind == Kind::truth ? (truth ? 1 : 0) : kind == Kind::whole ? double(whole) : number;
  }
  NumberType type() const
  {
    return kind == Kind::truth ? NumberType::truth : kind == Kind::whole ? NumberType::whole : NumberType::number;
  }
  std::string_view text() const
  {
    return {characters, size_t(text_size)};
  }
};

/** Appends to a list, whose memory grows if needed. */
void append(Memory &memory, List &list, const Value &value);

/** What the value is, for an error's text: "a list with 3 elements". */
util::string describe(const Value &value);

} // namespace ubertopo::implicit::lang
