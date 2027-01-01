#pragma once

/* The wall at each end of a culvert, above the opening: where it stands, how thick and how high it is. */

#include "ubertopo/gen/road/cross_section.h"

namespace ubertopo::road {

/** A wall that is straight in plan and has a level top. All in steps. */
struct HeadWall {
  /** Two places on its back, which is the side toward the road, at the ends of the gap. */
  Place from, to;
  int side = 0;
  double thickness = 0;
  /** The height of its upper edge. */
  double top = 0;

  /** Where a cut across the road meets the back or the front: as an offset from the road's line. */
  double offset(const LineSample &line, bool front) const;
};

/** Why there is no wall. */
struct HeadWallFault {
  enum class Kind { None, TooLow, TooBent };
  Kind kind = Kind::None;
  /** In steps: the place along the road's line, and for TooLow how much higher the road has to be. */
  double at = 0, missing = 0;
};

/** How far the parts of a culvert go into the dam at each end, in steps. */
inline constexpr double kCulvertInside = 0.05 * terrain::kSteps;

/** The height of the slope on @p side at an offset from the road's line. Beyond its foot it goes on evenly. */
double slope_height(const Corridor &corridor, const Vector<SectionPoint> &section, int side, double offset);

/** Finds the wall on @p side of a culvert in @p gap whose roof is @p roof high. The wall stands where the slope is
 * nearly level along the wall, as far from the road as possible while at least @p earth separates the roof from the
 * slope behind the wall. The wall moves closer to the roof only where it would otherwise reach into the lanes.
 * Lengths are in steps. */
HeadWallFault find_head_wall(const Corridor &corridor, const RoadFrame &frame, const Gap &gap, int side, double roof,
                             double earth, HeadWall &out);

} // namespace ubertopo::road
