#pragma once

/* Whether the ends of the gaps can have their walls, the abutments. A wall goes straight across the road, from its
 * surface down to the ground, so the ground has to be lower than the road everywhere along it. */

#include "ubertopo/curves/heightfield.h"
#include "ubertopo/gen/road/cross_section.h"

namespace ubertopo::road {

/** The lanes have to be so far above the ground at a wall, in metres. */
inline constexpr double kLeastWall = 0.05;

/** False, with a reason that names the gap, if the ground is too high at one of its ends. */
bool check_abutments(const Corridor &corridor, const RoadFrame &frame, const curves::HeightfieldView &ground,
                     string &why);

} // namespace ubertopo::road
