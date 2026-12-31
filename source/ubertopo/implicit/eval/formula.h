#pragma once

/** \file
 * The input of the evaluator: a graph as somebody wrote it, and its check. */

#include <cstdint>

#include "litestl/util/span.h"
#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/op.h"

namespace ubertopo::implicit {

namespace util = litestl::util;

/** Nodes in order: each takes its values from nodes before it. The surface is where the root is 0. */
struct Formula {
  struct Node {
    Op op = Op::constant;
    int32_t arg[3] = {-1, -1, -1};
    int32_t first_number = 0; /* in numbers: a constant, a part's number, an exponent, or a shape's constants */
    int32_t number_count = 0;
  };

  util::Vector<Node> nodes;
  util::Vector<double> numbers;
  int32_t root = -1;

  /** Appends a node, makes it the root and returns its index. */
  int32_t add(Op op, int32_t a = -1, int32_t b = -1, int32_t c = -1, util::span<const double> its_numbers = {});
  int32_t constant(double value);
  /** @p node to the power of @p exponent, which is finite and above 0. */
  int32_t pow(int32_t node, double exponent);
  /** The same as @p node, as the surface of part number @p part, which is 0 or more. */
  int32_t mark(int32_t node, int32_t part);
};

struct FormulaError {
  const char *message = nullptr; /* null: no error */
  int32_t node = -1;             /* -1: not about one node */

  explicit operator bool() const
  {
    return message != nullptr;
  }
};

/** What the evaluator can't take: arguments that don't come before their node, a wrong number of arguments or
 * constants, constants that aren't finite or are out of range, a part's number that isn't a whole number, an exponent
 * that isn't above 0, a condition that isn't a comparison, `mod` by anything but a positive constant, and an outline
 * with two equal vertices in a row. */
FormulaError check(const Formula &formula);

} // namespace ubertopo::implicit
