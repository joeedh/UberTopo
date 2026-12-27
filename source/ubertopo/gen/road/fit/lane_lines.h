#pragma once

/* The borders of a road's lanes as functions along its line. */

#include "ubertopo/gen/road/lanes.h"
#include "ubertopo/gen/road/road_build.h"
#include "ubertopo/shape/path/road_line.h"

namespace ubertopo::road {

/** A function over a part of its domain. It has no jump, also not of a last bit. */
curves::Fn1D cut_to(const curves::Fn1D &f, double lo, double hi);

/** The offsets and heights of the borders over [lo, hi], from the right to the left. The first and the last one are the
 * edges of the road. Null, or a reason. */
const char *lane_lines(const shape::RoadLine &line, const Lanes &lanes, double lo, double hi, curves::RoadBorders &out);

} // namespace ubertopo::road
