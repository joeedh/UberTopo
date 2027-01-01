#pragma once

/* A pitched roof over any outline, as slopes and gables on the grid, without a shape around it
 * (docs/plans/2026-12-30-other-outlines.md, "roof.pitched on any outline"). */

#include "ubertopo/shape/faces/shape.h"

namespace ubertopo::shape {

struct RoofSlopes {
  enum Fault : uint8_t {
    None,
    /** Set when the highest point rises less than 1 cm above the eaves. */
    TooLow,
    /** The highest point is above the end of the grid. */
    TooHigh,
    /** Every way to round it to the grid gave a fault. */
    NoResult,
  };
  Fault fault = None;
  /** The corners of the outline, and then the points above them. Two are never at one place. */
  Vector<StepPoint> points;
  /** The points around the face above each side of the outline, counter-clockwise from above. The first two are the
   * ends of the side. */
  Vector<Vector<int>> faces;
  /** Indexed by side. True if the face above the side is upright instead of sloped. */
  Vector<char> gable;
};

/** @p corners has the rings of the outline one after the other, all at one height: first the outer one,
 * counter-clockwise, and then the courtyards, clockwise. @p starts says where each ring starts, and then the number
 * of corners. Sides are at least about 1 cm long, and there are at most kMaxSkeletonCorners corners.
 *
 * Every side gets a slope that rises by @p pitch per metre. With @p gables, the ends of wings get an upright triangle
 * instead. A result has these properties:
 * - Seen from above, the slopes cover the outline, and none lies on another one. That is also true of the triangles
 *   that body.finish divides them into, so its full check finds no crossing slopes.
 * - No point is more than 5 mm beside the plane of a slope that it belongs to. */
RoofSlopes make_roof_slopes(const Vector<StepPoint> &corners, const Vector<int> &starts, bool gables, double pitch);

} // namespace ubertopo::shape
