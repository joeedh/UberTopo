#pragma once

/* Lifts a line of heights over some stretches, such as the line of a road over rivers (docs/plans/2026-12-31-bridges.md,
 * "The height of the road"). All lengths are in metres, and distances are measured along the path. */

#include "ubertopo/shape/path/heights.h"

namespace ubertopo::shape {

/** A stretch in which a line has to be at least `height` high. */
struct RaisedSpan {
  double from = 0, to = 0;
  double height = 0;
};

/** The least and the largest length of a ramp. */
inline constexpr double kLeastRamp = 1, kMostRamp = 10000;

/** At most so many rows more has a line that raise_heights() lifts. */
double most_raised_rows(const Vector<RaisedSpan> &spans, double ramp, double length);

/** Lifts the line of @p rows to at least the height of each span, to a hundredth of a millimetre, and lets it down again
 * over @p ramp metres on both sides. What is added has no corners. False if the line is high enough already; then the
 * rows stay.
 *
 * - Farther than `ramp` from every span that needs it, the line stays as it is.
 * - Where the line is level and too low, it gets exactly the height of the span. On a slope it can get higher.
 * - Where two ramps overlap, the line is as high as the higher one asks for, and not as high as both together.
 * - The grade can get up to 1.8 times the height that is missing, divided by `ramp`, steeper. Nothing here checks it.
 *
 * There are at least two rows. The spans may overlap and have any order, but `from` can't be behind `to`. */
bool raise_heights(Vector<HeightRow> &rows, const Vector<RaisedSpan> &spans, double ramp);

/** The least height of a line between two distances on it. */
double lowest_between(const Vector<HeightRow> &rows, double from, double to);

} // namespace ubertopo::shape
