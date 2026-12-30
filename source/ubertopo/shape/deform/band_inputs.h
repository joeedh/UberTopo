#pragma once

/* What the ops that twist or bend have in common, for shapes (deform_ops.h) and for placed parts (place_ops.h): their
 * inputs, the two formulas, and how directions turn. */

#include "ubertopo/shape/deform/move_bands.h"

namespace ubertopo::shape {

/** The inputs of all these ops. The first one is the shape or the table. */
enum BandInput : int { kChangedInput, kAxisInput, kAngleInput, kExtentInput, kBandsInput };

/** The formula of a twist (BandFormula). */
double3 twist(const double3 &p, double length, double angle);
/** The formula of a bend (BandFormula): z goes towards x. */
double3 bend(const double3 &p, double length, double angle);

/** One way to change something along an axis. */
struct BandMotion {
  BandFormula formula;
  /** What an angle does to directions, in the frame of the axis. It has no position. Quarter turns are exact. */
  proc::Frame (*turned)(double degrees);
};
extern const BandMotion kTwist, kBend;

/** Reads the axis, the angle, the extent and the number of bands, and lets 0 bands be automatic_bands(). An extent of 0
 * is refused if @p needs_extent, and otherwise left as it is. False if the call has failed. */
bool read_bands(proc::OpCall &call, bool needs_extent, Bands &out);

/** Where the axis ends after the change, turned like what stands there. The length has to be above 0. */
proc::Frame end_of(const Bands &bands, const BandMotion &motion);

} // namespace ubertopo::shape
