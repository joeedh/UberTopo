#pragma once

/* How far points are from a road with its slopes (docs/plans/2026-12-27-vegetation-stand/ops.md, "Queries"). */

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/shape/scatter/level_line.h"

namespace ubertopo::road {

/** A place on the foot of a slope: how far along the road, in steps, and where, in metres. */
struct FootPoint {
  double s = 0;
  shape::LevelPoint at;
};

/** Adds the corners of a foot as straight sides within shape::kBendTolerance of it, in the direction of the road, from
 * the place @p lo along the road to @p hi. False, with a reason, if it can't be followed. */
bool follow_foot(const Corridor &corridor, int side, double lo, double hi, Vector<FootPoint> &out, string &why);

/** The outline of a road in plan, in metres, with the road on the left of each side: the foot of the right slope, straight
 * across to the left one, back along that, and straight across again. A side is within shape::kBendTolerance of the
 * foot.
 *
 * A gap counts as road, with the width that its slopes have there.
 *
 * It goes on beyond the edge of the tile, for at least 8 m along the road: as far as the corridor has borders. So a road
 * that leaves the tile at a flat angle is still beside the points at that edge. Where the terrain has no samples, a slope
 * is only as wide as the verge.
 *
 * False, with a reason, if a foot can't be followed. */
bool road_outline(const Corridor &corridor, Vector<shape::LevelLine> &out, string &why);

/** The op corridor.clearance. Its inputs and outputs are in add_road_ops(). */
void corridor_clearance(proc::OpCall &call);

} // namespace ubertopo::road
