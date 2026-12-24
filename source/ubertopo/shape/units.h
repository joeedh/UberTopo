#pragma once

/* The lengths that everything in shape/ shares (docs/plans/2026-12-24-simple-building.md). */

#include <cmath>
#include <cstdint>

namespace ubertopo::shape {

/** The grid of a shape: 2^-13 m, about 0.12 mm. */
inline constexpr double kStep = 0x1p-13;

/** Lengths and coordinates of an outline that differ by less count as equal: a tenth of a step. The error that a turn
 * by any angle leaves in a building's coordinates is far smaller. */
inline constexpr double kNearly = kStep / 10;

/** The shortest side of an outline, and the least distance of a corner to a side that it isn't an end of: 1 cm. */
inline constexpr double kLeastLength = 0.01;

/** The nearest step. Half a step goes up, also below 0, so a whole outline is moved alike. */
inline int64_t to_steps(double metres)
{
  return int64_t(std::floor(metres * 0x1p13 + 0.5));
}

} // namespace ubertopo::shape
