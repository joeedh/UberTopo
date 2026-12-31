#pragma once

/* How much land there is between a water with a surface that falls and the other ones. */

#include "ubertopo/gen/water/joined.h"

namespace ubertopo::water {

/** Two waters that are too close. */
struct CloseWaters {
  /** Marks: a river or a lake with one in it, and the other water. */
  int falling = 0, other = 0;
  /** A node of the first one, next to the other. */
  int node = -1;
  /** Gaps of the fine grid between the two, along x or along y, whichever are more, and how many it needs to be: kLeastGap
   * beside a lake with one level, and kLeastRiverGap beside the others. A river and the lakes that it touches need none. */
  int gaps = 0, needed = 0;
};
/** Finds the pair with the most gaps missing, and of several the first one. False if there is none. Two lakes with a level
 * surface are not looked at (find_close_lakes does that). */
bool find_close_waters(const Vector<WaterSource> &sources, const JoinedWaters &joined, const Vector<uint16_t> &marks,
                       int fine_columns, CloseWaters &out);

} // namespace ubertopo::water
