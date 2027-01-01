#pragma once

/* What the op face.openings knows about its openings while it checks them. openings.cc reads them and cuts the shape,
 * and openings_check.cc looks for those that would meet something
 * (docs/plans/2026-12-24-simple-building/ops.md, "face.openings"). */

#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/units.h"

namespace ubertopo::shape {

/** The least distance of an opening to the edges of its wall and to the other holes there: 2 cm. */
inline constexpr double kLeastGap = 0.02;

/** By how much kLeastGap may be missed, in steps. The points of a wall are rounded to the grid, so its edges are up to
 * a step away from where the graph has them. */
inline constexpr double kGapSlack = 2;

/** The least distance of a pane or a reveal to any other face, in steps. The holes of a slanted wall may lie up to a
 * step beside the wall's plane, so faces that are closer than this could touch. */
inline constexpr double kClear = 2;

/** An upright rectangular face that gets openings. Everything is in steps. Seen from the front, a position in it counts
 * from its left edge and from its lower one. */
struct WallFrame {
  int face = 0;
  /** The left edge in plan, and the heights of the lower and the upper edge. */
  int32_t x = 0, y = 0, low = 0, high = 0;
  /** Unit vectors in plan: to the right, and away from the viewer. */
  double along[2] = {1, 0}, inward[2] = {0, 1};
  double length = 0;
};

/** Returns false unless the face is an upright rectangle (four points, with two exactly above the other two). */
bool find_wall(const Shape &s, int face, WallFrame &out);

/** One row of the table. */
struct Opening {
  int wall = 0; /* in the list of WallFrames */
  /** Its edges in the wall, in steps, as the table has them. */
  double left = 0, right = 0, low = 0, high = 0;
  /** On the grid: the corners in plan (in front left and right, behind right and left), and the heights. Its pane and
   * its reveals have no other points. */
  int32_t x[4] = {}, y[4] = {}, bottom = 0, top = 0;
};

/** What an opening is too close to: another opening, a face of the shape, or, if both are -1, a hole that its wall has
 * already. */
struct OpeningClash {
  int opening = -1, other = -1, face = -1;
  /** In the wall's plane, in steps. 0 if they overlap. */
  double distance = 0;
};

/** Looks for an opening that is closer than kLeastGap to another one of the same wall or to a hole there. */
bool find_close(const Shape &s, const Vector<WallFrame> &walls, const Vector<Opening> &openings, OpeningClash &out);

/** Looks for an opening that comes closer than kClear to another face than its own, or to an opening of another wall.
 * Each opening counts as the whole box between its hole and its pane. The spaces of the faces make no difference. */
bool find_meeting(const Shape &s, const Vector<WallFrame> &walls, const Vector<Opening> &openings, OpeningClash &out);

/** The op without its checks of distances. A test uses it to count what they refuse without need. */
void face_openings_unchecked(proc::OpCall &call);

} // namespace ubertopo::shape
