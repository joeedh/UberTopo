#pragma once

/* Whether the runs of a path with a width stay apart from each other, seen from above. */

#include "ubertopo/shape/path/measured.h"

namespace ubertopo::shape {

struct PlanPoint {
  double x = 0, y = 0;
};

/** The area that a run covers in plan, in metres: four corners, two at each end. All of them can lie on one line. */
struct Footprint {
  PlanPoint corners[4];
  /** Unit vectors at right angles to its sides and to its two ends. Two footprints that don't meet have a gap along one
   * of these, of one or the other. */
  Direction across[3];
};

/** Finds two footprints with less than @p gap between them that aren't neighbours, or returns false. The last one of a
 * closed path is also a neighbour of the first. The time grows with their number, and with how many lie next to each
 * other in x. */
bool find_close_footprints(const Vector<Footprint> &all, bool closed, double gap, int &a, int &b);

} // namespace ubertopo::shape
