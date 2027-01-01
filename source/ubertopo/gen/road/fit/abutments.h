#pragma once

/* Whether the ends of the gaps can have their walls, the abutments. A wall goes straight across the road, from its
 * surface down to the ground, so the ground has to be lower than the road everywhere along it. */

#include "ubertopo/curves/heightfield.h"
#include "ubertopo/gen/road/cross_section.h"

namespace ubertopo::road {

/** The lanes have to be so far above the ground at a wall, in metres. */
inline constexpr double kLeastWall = 0.05;

/** The place along a wall where the road has the smallest margin above its required height. */
struct LowestPlace {
  /** How much it is above that, in steps. */
  double up = HUGE_VAL;
  /** To the left of the line, in steps. */
  double offset = 0;
  /** Of the section, from the right. */
  int strip = 0;
  /** On a slope: how far the place is from the foot to the edge of the road, from 0 to 1. On a lane it is 1. */
  double part = 1;
};

/** Looks at the ground along a cut through the road, at least every 5 cm. The function requires the lanes to be @p wall
 * steps above the ground. For a slope, the function only requires the slope to be above the ground, with the slope's
 * foot on the ground. */
LowestPlace lowest_place(const Vector<SectionPoint> &section, const curves::HeightfieldView &ground, double wall);

/** False, with a reason that names the gap, if the ground is too high at one of its ends. */
bool check_abutments(const Corridor &corridor, const RoadFrame &frame, const curves::HeightfieldView &ground,
                     string &why);

} // namespace ubertopo::road
