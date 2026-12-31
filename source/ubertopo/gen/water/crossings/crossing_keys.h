#pragma once

/* The keys of the stretches of a road that are over water. */

#include "ubertopo/gen/water/crossings/road_over_water.h"

namespace ubertopo::water {

/** A key for each stretch. All are different, and they don't depend on where the stretches are:
 *
 * - A stretch over one lake has the key of the lake. Rivers have none, so the first one is `river`, and the others are
 *   `river B`, `river C` and so on, in the order in which they were added to the water. Lakes without a key are `lake`,
 *   `lake B` and so on.
 * - Where a road is over the same water again, the second stretch ends in ` 2`, and the third one in ` 3`.
 * - A stretch over several waters has the key of the one that was added first. */
Vector<string> crossing_keys(const Water &water, const Vector<OverWater> &stretches);

} // namespace ubertopo::water
