#pragma once

/* The straight pieces with which the edge of the tile cuts the strips of a road. */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/fit/road_frame.h"

namespace ubertopo::road {

/** Cuts all strips of a corridor that has its borders and their crossings. @p curves are its curves in @p store. False,
 * with a reason, if a piece can't be made exact enough. */
bool make_cuts(Corridor &corridor,
               const CorridorCurves &curves,
               const curves::attr::PoolStore &store,
               const RoadFrame &frame,
               const TileEdge &tile,
               string &why);

} // namespace ubertopo::road
