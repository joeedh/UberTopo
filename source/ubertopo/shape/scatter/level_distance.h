#pragma once

/* Where points lie in plan: which of them are in an area, and how far they are from lines, areas and places. Heights don't
 * count. The points can lie anywhere and in any order, and what one gets doesn't depend on the others. */

#include "ubertopo/proc/run/op_call.h"
#include "ubertopo/shape/path/path.h"
#include "ubertopo/shape/scatter/level_line.h"

namespace ubertopo::shape {

/** The limits of `farthest`, in metres. No two places of the world are as far apart as the largest one. */
inline constexpr double kLeastFarthest = 0.000001, kMostFarthest = 0x1p28;
/** How far the straight lines that stand for a bend can be from it, in metres: about half a millimetre. */
inline constexpr double kBendTolerance = 0x1p-11;
/** The lines that a distance can be measured to. A road of 2 km has about 3,000. */
inline constexpr int64_t kMaxLevelLines = 4000000;

/** The places of the frames of @p input. The call fails, with false, if it has none. */
bool take_points(proc::OpCall &call, int input, Vector<LevelPoint, 1> &out);

/** Which points are in an area or on a side of it: 1 for those, and 0 for the others. The decision is the one that
 * sample.lattice makes (AreaRows), and it is exact. */
Vector<uint8_t, 1> points_in_area(const Vector<LevelPoint, 1> &points, const Vector<LevelLine> &sides);

/** Adds the runs of a path. A bend becomes straight lines within kBendTolerance. False if there would be more than
 * kMaxLevelLines lines. */
bool add_lines(const Path &path, Vector<LevelLine> &out);

/** The distances from the nearest of @p lines, and 0 in the area. The sides of the area have to be in @p lines too.
 *
 * A distance of more than @p farthest becomes the next number above `farthest`. So all points that are too far away have
 * one value, and that is greater than each limit up to `farthest` itself. */
Vector<double, 1> level_distances(const Vector<LevelPoint, 1> &points, const Vector<LevelLine> &lines,
                                  const Vector<LevelLine> &area, double farthest);

/** Whether the input is a limit that level_distances() can use. If not, the call fails. */
bool check_farthest(proc::OpCall &call, int input);

/** Gives such a column for the rows of the collection of @p points. */
void give_distances(proc::OpCall &call, int output, int points, const Vector<double, 1> &distances);

} // namespace ubertopo::shape
