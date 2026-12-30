#pragma once

/* All sides of an outline moved inwards or outwards by a distance, with what vanishes, joins or is cut on the way. */

#include "ubertopo/shape/profile/outline.h"

namespace ubertopo::shape {

/** A corner of the result, by the side of the old outline on whose line the next side lies. */
struct MovedCorner {
  OutlinePoint at;
  /** That side, by the corner of the old outline where it starts. */
  int side = 0;
  /** If the old side was cut: which piece of it this is, from its start on, beginning with 0. */
  int piece = 0;
};

struct MovedOutline {
  enum Fault : uint8_t {
    None,
    /** At `distance` it falls apart, so that one profile can't hold it any more. */
    FallsApart,
    /** At `distance` its last part vanishes. */
    NothingLeft,
    /** The calculation gives nothing that passes its checks. */
    NoResult,
  };
  Fault fault = None;
  /** For FallsApart and NothingLeft, as an amount: above 0. */
  double distance = 0;
  /** The outer ring first, counter-clockwise, and then the holes, clockwise. The holes that were there keep their
   * order. A ring starts at the corner with the smallest number. */
  Vector<MovedCorner> corners;
  /** Where each ring starts, and then the number of corners. */
  Vector<int> starts;
};

/** Moves every side by @p distance, inwards if it is above 0. It may not be 0, and @p outline has no faults and at most
 * kMaxSkeletonCorners corners, with the outer ring counter-clockwise and the holes clockwise.
 *
 * - Corners stay sharp. Each one is where the lines of its two sides meet. Only between nearly parallel sides it can be
 *   up to 1 mm beside them.
 * - A side shorter than kLeastLength is left out, and its neighbours meet, if that moves a corner by 5 cm at most.
 * - A wing or a gap that is narrower than 1 cm after the move is taken as gone, if the result has faults otherwise.
 * - The result can still have faults, such as corners that are too close to a side: see check_outline(). */
MovedOutline move_outline(const Outline &outline, double distance);

} // namespace ubertopo::shape
