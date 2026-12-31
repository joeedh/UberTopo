#pragma once

/** \file
 * Step 7 of the mesher: where something may be missing because it is smaller than a cell. */

#include <cstdint>

#include "ubertopo/implicit/mesh/contour.h"

namespace ubertopo::implicit {

/** So many cells are sampled at most. If there are more, the bounds of the formula are of little use, or the cells are
 * tiny. Then the search ends early, so that it takes no longer than the body. */
inline int64_t most_small_cells(const Crossings &crossings)
{
  return 500'000 + 2 * int64_t(crossings.all.size());
}

/** Looks at the cells that the bounds can't prove empty and that have no change of sign, neither in themselves nor in a
 * cell beside them. They are sampled at a quarter of a cell. If the sign changes there, the cell belongs to a place.
 *
 * @p crossings may have no blocks, but kept_cubes has to be filled. The search ends after the cube that brings the
 * number of sampled cells above @p most_cells. */
void find_small_places(const MeshInput &input, const Crossings &crossings, int64_t most_cells, SmallPlaces &out);

} // namespace ubertopo::implicit
