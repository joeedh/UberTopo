#pragma once

/* Which water is on a straight line across a road. */

#include "ubertopo/gen/road/fit/tile_edge.h"
#include "ubertopo/gen/water/shore.h"

namespace ubertopo::water {

/** The waters on a line. */
struct WaterOnLine {
  /** In the order in which they were met, each once. Empty if the line is dry. */
  Vector<int> sources;
  /** The highest one, in metres. */
  double level = -HUGE_VAL;
};

/** Looks for water in the tile. The object can be used by several threads. */
class NearWater {
public:
  /** Both have to stay as long as this, and the shore can't be too long (Shore::is_too_long()). */
  NearWater(const terrain::Terrain &terrain, const Water &water, const Shore &shore);

  /** Looks at places between @p a and @p b, both included, at most 25 cm apart. All in steps. */
  WaterOnLine between(road::Place a, road::Place b) const;

private:
  /* Whether a place in the tile has a wet node of the fine grid close enough that it could be in water. */
  bool is_possible(road::Place p) const;

  const Shore *shore_;
  road::TileEdge tile_;
  double x0_, y0_, gap_; /* of the fine grid */
  int rows_, columns_;   /* of its cells */
  Vector<uint8_t> possible_;
};

} // namespace ubertopo::water
