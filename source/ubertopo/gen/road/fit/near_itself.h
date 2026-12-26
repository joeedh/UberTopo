#pragma once

/* Whether the feet of a road's slopes come close to each other or to the edge of the tile where they shouldn't. */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/fit/tile_edge.h"

namespace ubertopo::road {

/** The places are along the road. */
struct Closeness {
  enum class Fault { None, RunsAlongEdge, NearItself, NoOutline } fault = Fault::None;
  /** Of RunsAlongEdge: a RoadSide. */
  int side = 0;
  double at = 0, other = 0;
};

/** Looks at the feet as lines that are off by at most 5 cm. */
Closeness check_closeness(const Corridor &corridor,
                          const CorridorCurves &curves,
                          const curves::attr::PoolStore &store,
                          const TileEdge &tile);

} // namespace ubertopo::road
