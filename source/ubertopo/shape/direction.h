#pragma once

/* A direction in plan, for the ops that follow a path. */

#include <cmath>

namespace ubertopo::shape {

/** A direction this close to an axis lies along it. The rest is what rounding leaves, and without it the frame is an
 * exact quarter turn. Over 2^27 m, twice kMaxCoordinate, that makes 0.13 mm. */
inline constexpr double kAlongAxis = 1e-12;

/** In plan, of the length 1. */
struct Direction {
  double x = 0, y = 0;
};

inline Direction plain(Direction d)
{
  if (std::fabs(d.y) <= kAlongAxis * std::fabs(d.x)) {
    d.y = 0;
  }
  else if (std::fabs(d.x) <= kAlongAxis * std::fabs(d.y)) {
    d.x = 0;
  }
  return d;
}

} // namespace ubertopo::shape
