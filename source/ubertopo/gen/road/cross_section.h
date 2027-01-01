#pragma once

/* A road cut straight across. For what stands at the ends of a gap: the abutments, and a bridge or a tunnel between
 * them. Corridor::gaps() says where those ends are. */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/fit/road_frame.h"

namespace ubertopo::road {

/** Where the cut meets a border. In steps. */
struct SectionPoint {
  /** The distance to the left of the line. */
  double offset = 0;
  double x = 0, y = 0, z = 0;
};

/** One point for each of Corridor::borders, so from the foot on the right to the one on the left. Between two of them
 * the surface of the road is straight. @p frame is that of the corridor's line, and @p s a place along it. */
Vector<SectionPoint> cross_section(const Corridor &corridor, const RoadFrame &frame, double s);

} // namespace ubertopo::road
