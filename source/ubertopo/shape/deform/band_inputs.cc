#include "ubertopo/shape/deform/band_inputs.h"

#include "ubertopo/proc/nodes/columns/column_call.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* How far away the axis may begin, and how long the changed part may be, in metres: 1,000 km. Farther away a double has
 * too few digits for a point's place on the grid, and the shape would come out wrong without a word. */
static constexpr double kMostFar = 1e6;

double3 twist(const double3 &p, double length, double angle)
{
  if (angle == 0) {
    return p;
  }
  double s, c;
  litestl::math::detmath::sincos(angle / length * std::clamp(p[2], 0.0, length), &s, &c);
  return double3(c * p[0] - s * p[1], s * p[0] + c * p[1], p[2]);
}

double3 bend(const double3 &p, double length, double angle)
{
  /* the radius grows without end. An angle this small moves nothing by a grid step */
  constexpr double kNoBend = 1e-15;
  if (std::fabs(angle) < kNoBend) {
    return p;
  }
  const double k = angle / length, radius = length / angle;
  const double t = std::clamp(p[2], 0.0, length), beyond = p[2] - t;
  double s, c, s_half, c_half;
  litestl::math::detmath::sincos(k * t, &s, &c);
  litestl::math::detmath::sincos(k * t / 2, &s_half, &c_half);
  /* 2 sin(a / 2)^2 and not 1 - cos(a), which has no digits left for small angles */
  return double3(2 * radius * s_half * s_half + p[0] * c + beyond * s, p[1], (radius - p[0]) * s + beyond * c);
}

/* About the y direction, from z to x. Quarter turns are exact, as in turned_by(). */
static Frame tipped_by(double degrees)
{
  Frame out = turned_by(degrees);
  std::swap(out.turn[2], out.turn[3]);
  return out;
}

const BandMotion kTwist = {twist, turned_by}, kBend = {bend, tipped_by};

bool read_bands(OpCall &call, bool needs_extent, Bands &out)
{
  const int64_t count = call.input(kBandsInput).value().i;
  out.axis = call.given(kAxisInput) ? call.object<FrameValue>(kAxisInput).frame : Frame();
  out.degrees = call.number(kAngleInput);
  out.length = call.number(kExtentInput);

  string message = op_says(call);
  const auto fail = [&](int input) {
    call.fail(std::move(message), input);
    return false;
  };
  if (!std::isfinite(out.degrees)) {
    append(message, "angle isn't a finite number");
    return fail(kAngleInput);
  }
  const bool is_long_enough = needs_extent ? out.length > 0 : out.length >= 0;
  if (!is_long_enough || !(out.length <= kMostFar)) {
    append(message, "extent is ");
    append_float(message, out.length);
    append(message, needs_extent ? " m, but has to be above 0 and at most 1000000 m; give the one that the shape got, or if "
                                   "that was 0, how far the shape reaches along the axis" :
                                   " m, but has to be from 0 to 1000000 m; 0 reaches to the end of the shape");
    return fail(kExtentInput);
  }
  if (count < 0 || count > kMostBands) {
    append(message, "bands is ");
    append_int(message, count);
    append(message, ", but has to be from 0 to ");
    append_int(message, kMostBands);
    append(message, "; 0 lets the op choose");
    return fail(kBandsInput);
  }
  for (const double at : out.axis.at) {
    if (!(std::fabs(at) <= kMostFar)) {
      append(message, "the axis begins more than 1000000 m from the origin");
      return fail(kAxisInput);
    }
  }
  const double chosen = automatic_bands(out.degrees);
  if (count == 0 && chosen > kMostBands) {
    append(message, "angle is ");
    append_float(message, out.degrees);
    append(message, " degrees, which is too much for ");
    append_int(message, kMostBands);
    append(message, " bands of 10 degrees; use a smaller angle, or give the number of bands");
    return fail(kAngleInput);
  }
  out.count = int(count == 0 ? chosen : double(count));
  return true;
}

Frame end_of(const Bands &bands, const BandMotion &motion)
{
  Frame moved = motion.turned(bands.degrees);
  const double3 at = motion.formula(double3(0, 0, bands.length), bands.length, bands.degrees * kRadians);
  for (int i = 0; i < 3; i++) {
    moved.at[i] = at[i];
  }
  return compose(bands.axis, moved);
}

} // namespace ubertopo::shape
