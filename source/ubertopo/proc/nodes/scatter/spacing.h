#pragma once

/* Which of many circles stay when no two may overlap and the strongest come first (the rule of prune.spacing,
 * docs/plans/2026-12-27-vegetation-stand/ops.md). */

#include "litestl/util/vector.h"

#include <cstdint>
#include <span>

namespace ubertopo::proc {

struct Circle {
  double x = 0, y = 0;
  /** 0 or more, and finite. */
  double radius = 0;
};

/** Circles that overlap by up to this part of the sum of their radii only touch. Places are rounded, so without it
 * chance would decide about plants that stand exactly as far apart as they may. */
inline constexpr double kTouching = 1e-6;

/** Whether the distance of two circles is less than the sum of their radii, by more than kTouching of the sum. The
 * result is the same for (a, b) and (b, a), and on every machine. Two circles of radius 0 are never too close. */
inline bool too_close(const Circle &a, const Circle &b)
{
  constexpr double kLimit = (1 - kTouching) * (1 - kTouching);
  const double sum = a.radius + b.radius;
  if (!(sum > 0)) {
    return false;
  }
  /* divided first, so that no square of a very large or very small length is needed */
  const double x = (a.x - b.x) / sum, y = (a.y - b.y) / sum;
  return x * x + y * y < kLimit;
}

/** Goes through @p circles, the strongest first. Each one stays unless it is too close to one that stays already.
 *
 * - @p stays gets a 1 for each that stays, and a 0 for each other one.
 * - The time is about n log n, also if the radii are very different, and for places in clusters or on a line. There are
 *   inputs that need far more, such as many small circles just outside a large one that comes later. False if it takes
 *   more than @p most_steps steps. How many it takes follows from the circles and their order alone. */
bool keep_spaced(std::span<const Circle> circles, int64_t most_steps, litestl::util::Vector<uint8_t, 1> &stays);

} // namespace ubertopo::proc
