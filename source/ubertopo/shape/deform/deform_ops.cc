#include "ubertopo/shape/deform/deform_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/deform/volume_check.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

enum Input : int { kShape, kAxis, kAngle, kExtent, kBands };
enum Output : int { kChanged, kEnd };

/* How far away the axis may begin, and how long the changed part may be, in metres: 1,000 km. Farther away a double has
 * too few digits for a point's place on the grid, and the shape would come out wrong without a word. */
constexpr double kMostFar = 1e6;

} // namespace

double3 twist(const double3 &p, double length, double angle)
{
  if (angle == 0) {
    return p;
  }
  double s, c;
  litestl::math::detmath::sincos(angle / length * std::clamp(p[2], 0.0, length), &s, &c);
  return double3(c * p[0] - s * p[1], s * p[0] + c * p[1], p[2]);
}

/* How far along the axis the shape reaches. It has to have points. */
static double reach_along(const Shape &s, const Frame &axis)
{
  const FrameMatrix m = matrix_of(axis);
  double out = -1e300;
  for (int i = 0; i < s.places()->size(); i++) {
    const StepPoint &p = (*s.places())[i];
    const double from[3] = {p.x * kStep - m.m[0][3], p.y * kStep - m.m[1][3], p.z * kStep - m.m[2][3]};
    out = std::max(out, from[0] * m.m[0][2] + from[1] * m.m[1][2] + from[2] * m.m[2][2]);
  }
  return out;
}

/* Reads the axis, the angle, the extent and the number of bands. False if the call has failed. */
static bool read_bands(OpCall &call, const Shape &s, Bands &out)
{
  const int64_t count = call.input(kBands).value().i;
  out.axis = call.given(kAxis) ? call.object<FrameValue>(kAxis).frame : Frame();
  out.degrees = call.number(kAngle);
  out.length = call.number(kExtent);

  string message = op_says(call);
  const auto fail = [&](int input) {
    call.fail(std::move(message), input);
    return false;
  };
  if (!std::isfinite(out.degrees)) {
    append(message, "angle isn't a finite number");
    return fail(kAngle);
  }
  if (!(out.length >= 0 && out.length <= kMostFar)) {
    append(message, "extent is ");
    append_float(message, out.length);
    append(message, " m, but has to be from 0 to 1000000 m; 0 reaches to the end of the shape");
    return fail(kExtent);
  }
  if (count < 0 || count > kMostBands) {
    append(message, "bands is ");
    append_int(message, count);
    append(message, ", but has to be from 0 to ");
    append_int(message, kMostBands);
    append(message, "; 0 lets the op choose");
    return fail(kBands);
  }
  for (const double at : out.axis.at) {
    if (!(std::fabs(at) <= kMostFar)) {
      append(message, "the axis begins more than 1000000 m from the origin");
      return fail(kAxis);
    }
  }
  const double chosen = automatic_bands(out.degrees);
  if (count == 0 && chosen > kMostBands) {
    append(message, "angle is ");
    append_float(message, out.degrees);
    append(message, " degrees, which is too much for ");
    append_int(message, kMostBands);
    append(message, " bands of 10 degrees; use a smaller angle, or give the number of bands");
    return fail(kAngle);
  }
  out.count = int(count == 0 ? chosen : double(count));
  if (s.places()->size() == 0) {
    return true;
  }
  const double reach = reach_along(s, out.axis);
  if (!(reach > kOnCut)) {
    append(message, "nothing of the shape lies beyond the beginning of the axis: it ends at ");
    append_float(message, reach);
    append(message, " m along it");
    return fail(call.given(kAxis) ? int(kAxis) : int(kShape));
  }
  out.length = out.length == 0 ? reach : out.length;
  return true;
}

static void shape_twist(OpCall &call)
{
  const Shape &s = call.object<Shape>(kShape);
  Bands bands;
  if (!read_bands(call, s, bands)) {
    return;
  }
  Frame end = bands.axis;
  if (bands.length > 0) {
    Frame turn = turned_by(bands.degrees);
    turn.at[2] = bands.length;
    end = compose(bands.axis, turn);
  }
  else {
    /* an empty shape has no end. Any length does that is wide enough for the bands */
    bands.length = bands.count;
  }
  ObjectPtr made = move_bands(call, s, bands, twist);
  if (!made || !check_volumes(call, s, static_cast<const Shape &>(*made), bands.count)) {
    return;
  }
  call.give(kChanged, std::move(made));
  call.give(kEnd, make_object(FrameValue(end)));
}

/* ---- The table ---- */

bool add_deform_ops(OpTable &table, string &why)
{
  const TypeId shape = table.find_type(kShapeType), frame = table.find_type(kFrameType);
  if (shape == kNoType || frame == kNoType) {
    why = "shape.twist needs the types shape and frame in the table first";
    return false;
  }
  Value to_end, choose;
  to_end.type = kFloat;
  choose.type = kInt;
  OpDef op;
  op.name = "shape.twist";
  op.inputs = Vector<InputDef>{InputDef{"shape", shape, false, Value()}, InputDef{"axis", frame, true, Value()},
                               InputDef{"angle", kFloat, false, Value()}, InputDef{"extent", kFloat, false, to_end},
                               InputDef{"bands", kInt, false, choose}};
  op.outputs = Vector<OutputDef>{OutputDef{"shape", shape}, OutputDef{"end", frame}};
  op.tier = OpTier::Exact;
  op.fn = shape_twist;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::shape
