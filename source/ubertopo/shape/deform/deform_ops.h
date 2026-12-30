#pragma once

/* The ops that turn or bend a shape along an axis (docs/plans/2026-12-29-graph-bending/ops.md). */

#include "ubertopo/shape/deform/move_bands.h"

namespace ubertopo::shape {

/** Adds shape.twist and shape.bend. The table needs the types `shape` and `frame` first (add_shape_ops(), add_frame_ops()).
 *
 * **shape.twist** turns a shape about the z direction of the frame `axis`, more and more from its position on. Without
 * `axis` that is the origin with z up, and not the middle of the shape.
 *
 * - `angle`: of the whole turn, in degrees. Seen from the end back to the beginning, a positive one turns to the left.
 * - `extent`: how long the part is that is twisted, in metres. 0 reaches to the end of the shape. What lies beyond moves as one piece.
 * - `bands`: how many equal bands it is cut into, up to 1,000. 0 takes one for each 10 degrees or part of them
 *   (automatic_bands()). With one for each storey no wall gets more cuts. A given number keeps the keys of all faces
 *   when the angle changes.
 * - The output `end` is where the axis ends: at `extent`, turned like the shape there.
 *
 * **shape.bend** has the same inputs and outputs. It bends the z direction of `axis` towards its x direction along an arc,
 * and a negative `angle` bends the other way.
 *
 * coredcc refuses an input called `length`.
 *
 * What a user has to know about a twist:
 *
 * - Twisted walls become triangles, so windows and doors have to be cut before.
 * - Wide thin plates whose sides differ need more bands than 0 gives: at least angle * width / thickness / 34.
 *   The op refuses a result only if the volume of a space is off by more than half.
 * - Walls can then cross each other, which only body.finish with `check` = `full` finds.
 *
 * And about a bend:
 *
 * - The plane through `axis` that is square to its x direction keeps its length. What lies towards the centre gets
 *   shorter, and what lies on the other side longer.
 * - The shape can't reach the centre of the arc, which is extent / angle (in radians) from the axis. The op refuses
 *   that. Faces that lie on a cut and parts before and beyond the bend may be wider.
 * - Walls that run along the x or y direction of `axis` stay flat between two cuts, so they can get windows
 *   afterwards too. If `axis` is level and its y is upright, that holds for all upright walls.
 * - At 360 degrees the two ends would meet, which the op refuses. Beyond that they stand in each other, which only
 *   `check` = `full` finds. The op doesn't check volumes. */
bool add_deform_ops(proc::OpTable &table, proc::string &why);

/** The formula of shape.twist (BandFormula). */
double3 twist(const double3 &p, double length, double angle);
/** The formula of shape.bend (BandFormula): z goes towards x. */
double3 bend(const double3 &p, double length, double angle);

} // namespace ubertopo::shape
