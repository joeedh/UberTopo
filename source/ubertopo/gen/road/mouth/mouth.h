#pragma once

/* The value type `mouth`: the place where a drive meets a lane of a road (docs/plans/2026-12-30-drive-joins-road.md).
 * The op road.mouth makes it. terrain.level_mouth and corridor.apron of the plan's stage 2 take everything about the
 * road from it. Lengths are in metres. */

#include "ubertopo/gen/road/lanes.h"

namespace ubertopo::road {

inline constexpr const char *kMouthType = "mouth";

/** Limits of what a drive can be. */
inline constexpr double kLeastDrive = 0.5, kMostDrive = 100;
/** Of the piece between the end of the drive's body and the edge of the lane, along the middle of the drive. */
inline constexpr double kLeastApron = 0.5, kMostApron = 100;
/** The largest distance in plan between two neighbouring points of the edge. */
inline constexpr double kMostEdgeGap = 0.5;

/** How many columns a drive has across. It is an even number, and a column is at most 0.25 m wide. */
int mouth_columns(double width);

/** A point on the outer edge of the widened lane. */
struct MouthPoint {
  double x = 0, y = 0, z = 0;
  /** The slope of the lane's surface there: metres up for each metre along x and y. */
  double rise_x = 0, rise_y = 0;
};

/** The value. It has no ids. */
class Mouth : public proc::Object {
public:
  /** A RoadSide: from which side the drive comes. */
  int side = kLeft;
  /** The key of the lane that is wider there. */
  string lane;
  /** Of the drive. */
  double width = 0;
  /** How far before the edge the drive's body ends, along its middle. */
  double apron_length = 0;
  /** The direction of the drive's last piece in plan, towards the road. Its length is 1. */
  double toward_x = 0, toward_y = 0;
  /** mouth_columns(width) + 1 points, from the drive's right side to its left one, seen towards the road. Across the
   * drive their distances are equal. Between two neighbours there are at most kMostEdgeGap. */
  Vector<MouthPoint> edge;

  /** Where the middle of the drive meets the edge. */
  const MouthPoint &middle() const
  {
    return edge[edge.size() / 2];
  }
};

/** Whether a mouth is one that road.mouth could make. If not, @p why has the reason. */
bool check_mouth(const Mouth &mouth, string &why);

proc::TypeFns mouth_fns();

} // namespace ubertopo::road
