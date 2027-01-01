#pragma once

/** \file
 * What the values and the intervals of `pow`, `mod` and `smooth_union` share. */

#include <cmath>

#include "litestl/math/detmath.h"
#include "ubertopo/implicit/eval/shapes.h"

namespace ubertopo::implicit {

/** a to the power of @p exponent, which is above 0. The logarithm of 0 is minus infinity, so 0 gives 0. */
inline double power(double a, double exponent)
{
  return litestl::math::detmath::exp(exponent * litestl::math::detmath::log(a));
}

inline constexpr double kMostQuotient = 0x1p51;

/** floor(a) for |a| < kMostQuotient, in a form that SSE2 can do for two numbers at once. */
inline double floor_small(double a)
{
  constexpr double big = 0x1.8p52;
  const double nearest = (a + big) - big;
  return nearest - (nearest > a ? 1.0 : 0.0);
}

/** a - n q, cut off to [0, q]. With n = floor_small(a / q) it is a modulo q. For one n it never falls as a grows, so
 * the ends of a's interval give those of the result. */
inline double mod_remainder(double a, double n, double q)
{
  return smaller(larger(a - n * q, 0), q);
}

/** a modulo q for quotients that are too large for floor_small(). */
inline double mod_large(double a, double q)
{
  const double r = std::fmod(a, q);
  return smaller(larger(r < 0 ? r + q : r, 0), q);
}

inline constexpr double kLeastBlend = 1e-12;

inline double smooth_union(double a, double b, double k)
{
  const double size = larger(k, kLeastBlend);
  const double h = larger(size - std::fabs(a - b), 0);
  return smaller(a, b) - h * h / (4 * size);
}

} // namespace ubertopo::implicit
