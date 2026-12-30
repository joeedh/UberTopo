#pragma once

#include "ubertopo/shape/profile/outline.h"

namespace ubertopo::shape {

/** The outline without what the rounding of its corners to the grid (kStep) did to its sides. Sides that are parallel,
 * square to each other or on one line, but for that rounding, become exactly so.
 *
 * Otherwise the skeleton of a building that stands at an odd angle has very narrow slivers: its walls are slightly
 * crooked, so ridges that should meet in one point miss each other. A corner moves by a few steps at most, and stays if
 * its sides are nearly parallel. The rings and the numbers of the corners stay the same. */
Outline regular_outline(const Outline &outline);

} // namespace ubertopo::shape
