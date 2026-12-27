#pragma once

/* The places where the faces of a road end, and their names (docs/plans/2026-12-25-terrain-and-road/ops.md, "The
 * road"). They are measured from the middles of the bends, so that a change at one place doesn't rename all faces
 * behind it. */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/shape/path/road_line.h"

namespace ubertopo::road {

/** The stations of a road that is in the tile over [first, last]. The road has pieces of at most @p step between them.
 * Everything is in steps. */
Vector<Station> make_stations(const Vector<shape::RoadLine::Bend> &bends, double first, double last, double step);

} // namespace ubertopo::road
