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
    int32_t first_number = 0; /* in numbers: the value of a constant, or the constants of a shape */
    int32_t number_count = 0;
  };

  util::Vector<Node> nodes;
  util::Vector<double> numbers;
  int32_t root = -1;

  /** Appends a node, makes it the root and returns its index. */
  int32_t add(Op op, int32_t a = -1, int32_t b = -1, int32_t c = -1, util::span<const double> its_numbers = {});
  int32_t constant(double value);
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
 * constants, constants that aren't finite or are out of range, a condition that isn't a comparison, `mod` by anything
 * but a positive constant, and an outline with two equal vertices in a row. */
FormulaError check(const Formula &formula);

} // namespace ubertopo::implicit
