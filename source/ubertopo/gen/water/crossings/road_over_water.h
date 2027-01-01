#pragma once

/* Where a road is over water, and how high it has to be there (docs/plans/2026-12-31-bridges.md, "Where the gaps are").
 *
 * The slopes beside a road reach farther than its lanes, and they get wider if the road is raised. So the stretches and
 * their heights are found together, in rounds:
 * 1. The first stretches are those where the lanes or the least slopes are over water.
 * 2. The line is raised as curve.raise does it, and the feet of the slopes are found as corridor.fit does it. Where
 *    a slope reaches water outside of the stretches, they get longer, or there is another one.
 * 3. When no slope reaches water any more, the ends of the stretches must allow walls. If the ground is too high at one,
 *    the height there grows.
 * 4. When the ends allow walls too, all places inside the stretches are looked at again, as the slopes there can have got
 *    wider since a stretch was found. If they reach water that is more than 1 mm higher, its level grows, and the height
 *    with it.
 * It is done when a round changes nothing. Stretches, levels and heights only grow, so this comes to an end. */

#include "ubertopo/gen/road/fit/road_samples.h"
#include "ubertopo/gen/water/shore.h"
#include "ubertopo/shape/path/raise.h"

namespace ubertopo::water {

/** What a road over water needs. Lengths are in metres. */
struct CrossingSettings {
  /** The least height of the lanes above the water. */
  double room = 2;
  /** The least dry road between the water and the end of a stretch. Beside the edge of the tile it can be less. */
  double margin = 3;
  /** Of curve.raise. */
  double ramp = 60;
  /** Of corridor.fit: metres to the side for each metre of height, and the least and the largest width of a slope. */
  double cut = 1.5, fill = 2, verge = 1, limit = 40;
};

/** A stretch of the road that is over water. */
struct OverWater {
  /** In metres along the curve, from its first point. */
  double from = 0, to = 0;
  /** The highest water in it, and the least height of the road's line, in metres. */
  double level = 0, height = 0;
  /** The first one of its waters in their order, from 1 on, and how many separate stretches of that water come before
   * this one. */
  int source = 0, earlier = 0;
};

/** Finds all stretches, in their order along the road. @p rows gets the heights of the raised line. False, with the
 * fault, if the road can't be made or if water is too close to where the road leaves the tile. @p water has to be the
 * water of @p terrain. */
bool find_over_water(const terrain::Terrain &terrain, const Water &water, const shape::Path &path,
                     const road::Lanes &lanes, const CrossingSettings &settings, Vector<OverWater> &out,
                     Vector<shape::HeightRow> &rows, road::FitFault &fault);

} // namespace ubertopo::water
