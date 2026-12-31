#pragma once

/** \file
 * Makes the nodes of a graph: equal nodes are shared, constants are calculated at once, and what changes nothing is
 * left out. The evaluator needs all three: it sees a square only if both factors are the same node, and a minus sign
 * only in a constant. */

#include <cstdint>

#include "litestl/util/span.h"
#include "litestl/util/vector.h"
#include "ubertopo/implicit/eval/formula.h"

namespace ubertopo::implicit::lang {

inline constexpr int kMostNodes = 20000;
inline constexpr int kMostNumbers = 100000; /* of all nodes together */

class Builder {
public:
  /** After one of these, nothing more is made, and the nodes that are returned mean nothing. */
  enum class Problem : uint8_t { none, too_many_nodes, too_many_numbers, not_finite, division_by_zero };

  Builder();

  Problem problem() const
  {
    return problem_;
  }
  /** The line that the next nodes belong to. */
  void set_line(int32_t line)
  {
    line_ = line;
  }

  /** x, y or z. */
  int32_t coordinate(int axis) const
  {
    return axis;
  }
  int32_t constant(double value);
  bool is_constant(int32_t node) const
  {
    return made_.nodes[node].op == Op::constant;
  }
  /** Of a constant. */
  double value(int32_t node) const
  {
    return made_.numbers[made_.nodes[node].first_number];
  }

  /** Whether it is a comparison, or conditions combined. */
  bool is_condition_node(int32_t node) const
  {
    return is_condition(made_.nodes[node].op);
  }

  /** Any operation without numbers of its own. Operands of `both`, `either` and the first one of `where` can be any
   * numbers, which count as true if they aren't 0. `mod` needs a positive constant. */
  int32_t make(Op op, int32_t a, int32_t b = -1, int32_t c = -1);
  int32_t negative(int32_t a);
  /** @p exponent is finite and above 0. */
  int32_t pow(int32_t a, double exponent);
  /** The same as @p a, as the surface of a part. */
  int32_t mark(int32_t a, int32_t part);
  int32_t shape(Op op, const int32_t (&point)[3], util::span<const double> numbers);

  /** Moves the nodes that @p root needs to @p out, in the same order. @p lines: for each of them, the line that made it
   * first. False if the root doesn't depend on x, y or z. */
  bool finish(int32_t root, Formula &out, util::Vector<int32_t> &lines) const;

private:
  int32_t add(Op op, int32_t a, int32_t b, int32_t c, util::span<const double> numbers);
  /** The same, with numbers that count as true if they aren't 0, as a comparison or a constant. */
  int32_t condition(int32_t a);
  /** The node that stands for the operation without calculating it, or -1. */
  int32_t simpler(Op op, int32_t a, int32_t b, int32_t c);
  /** An operation with constants. */
  static double calculate(Op op, double a, double b, double c);
  size_t bucket(Op op, const int32_t (&arg)[3], util::span<const double> numbers) const;
  void grow();
  bool is(int32_t node, double value) const
  {
    return is_constant(node) && this->value(node) == value;
  }

  Formula made_;
  util::Vector<int32_t> lines_;
  util::Vector<int32_t> buckets_; /* a node's index + 1, or 0 */
  int32_t line_ = 0;
  Problem problem_ = Problem::none;
};

} // namespace ubertopo::implicit::lang
