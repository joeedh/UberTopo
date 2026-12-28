#pragma once

/* Places and straight lines in plan, for the ops that ask where things lie. */

#include "ubertopo/shape/profile/profile.h"

namespace ubertopo::shape {

/** In metres. */
struct LevelPoint {
  double x = 0, y = 0;
};

/** From `a` to `b`. The two may be the same place. */
struct LevelLine {
  LevelPoint a, b;
};

/** The sides of a profile, in the order of its corners. The inside is on the left of each. */
Vector<LevelLine> sides_of(const Profile &area);

} // namespace ubertopo::shape
