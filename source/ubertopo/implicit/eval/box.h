#pragma once

/** \file
 * Intervals, and boxes in space. */

#include <cstdint>
#include <limits>

namespace ubertopo::implicit {

/** All values of a node in a box lie in [lo, hi]. If the node could be infinite or not a number at a point of the box,
 * the interval is everything(), and so is that of each node calculated from it. Comparison nodes are the exception,
 * because a comparison always gives 0 or 1. */
struct Interval {
  double lo = -std::numeric_limits<double>::infinity();
  double hi = std::numeric_limits<double>::infinity();

  static Interval everything()
  {
    return {};
  }
  bool bounded() const
  {
    return lo > -std::numeric_limits<double>::infinity() && hi < std::numeric_limits<double>::infinity();
  }
  /** False: the box has no surface in it, if this is the root's interval. */
  bool has_zero() const
  {
    return !(lo > 0 || hi < 0);
  }
};

/** The points whose coordinates, as doubles, are in [lo, hi]. */
struct Box {
  double lo[3];
  double hi[3];

  static Box everything()
  {
    constexpr double inf = std::numeric_limits<double>::infinity();
    return {{-inf, -inf, -inf}, {inf, inf, inf}};
  }
  bool contains(const Box &b) const
  {
    return lo[0] <= b.lo[0] && lo[1] <= b.lo[1] && lo[2] <= b.lo[2] && hi[0] >= b.hi[0] && hi[1] >= b.hi[1] &&
           hi[2] >= b.hi[2];
  }
};

/** The cube of @p cells cells whose lowest corner is the grid point @p first, and @p margin more on each side.
 *
 * Grid point i has the coordinate origin + i * cell. Corners calculated that way are in the box without any allowance
 * for rounding, and a cube's box contains those of its parts, since rounding keeps the order of numbers. */
inline Box cube_box(const double (&origin)[3], double cell, const int32_t (&first)[3], int32_t cells, double margin)
{
  Box box;
  for (int i = 0; i < 3; i++) {
    box.lo[i] = (origin[i] + first[i] * cell) - margin;
    box.hi[i] = (origin[i] + (first[i] + cells) * cell) + margin;
  }
  return box;
}

} // namespace ubertopo::implicit
