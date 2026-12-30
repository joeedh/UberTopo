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

constexpr double kRadians = 3.14159265358979323846 / 180;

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

/* What shape.twist and shape.bend have in common. @p turn is what happens to the directions at the end of the axis. */
static void change_shape(OpCall &call, BandFormula formula, BandCheck check, bool keeps_volume,
                         Frame (*turn)(double degrees))
{
  const Shape &s = call.object<Shape>(kShape);
  Bands bands;
  if (!read_bands(call, s, bands)) {
    return;
  }
  Frame end = bands.axis;
  if (bands.length > 0) {
    Frame moved = turn(bands.degrees);
    const double3 at = formula(double3(0, 0, bands.length), bands.length, bands.degrees * kRadians);
    for (int i = 0; i < 3; i++) {
      moved.at[i] = at[i];
    }
    end = compose(bands.axis, moved);
  }
  else {
    /* an empty shape has no end. Any length does that is wide enough for the bands */
    bands.length = bands.count;
  }
  ObjectPtr made = move_bands(call, s, bands, formula, check);
  if (!made || (keeps_volume && !check_volumes(call, s, static_cast<const Shape &>(*made), bands.count))) {
    return;
  }
  call.give(kChanged, std::move(made));
  call.give(kEnd, make_object(FrameValue(end)));
}

/* ---- shape.twist ---- */

static void shape_twist(OpCall &call)
{
  change_shape(call, twist, nullptr, true, turned_by);
}

/* ---- shape.bend ---- */

/* About the y direction, from z to x. Quarter turns are exact, as in turned_by(). */
static Frame tipped_by(double degrees)
{
  Frame out = turned_by(degrees);
  std::swap(out.turn[2], out.turn[3]);
  return out;
}

/* Whether everything in the bands lies on this side of the centre of the arc. A face that lies on a cut turns as it is
 * and may be larger, like the top of a foot. */
static bool check_reach(OpCall &call, const Shape &s, const Bands &bands, const BandCuts &cuts)
{
  const double angle = bands.degrees * kRadians, side = angle < 0 ? -1 : 1;
  double most = 0;
  int face = -1;
  for (const BandCuts::Piece &piece : cuts.pieces()) {
    if (piece.band < 0 || piece.band >= bands.count) {
      continue;
    }
    const uint32_t first = cuts.points()[piece.loops[0][0]].level;
    bool on_cut = first % 2 == 1;
    double reach = 0;
    for (const Vector<int> &loop : piece.loops) {
      for (const int point : loop) {
        const BandCuts::Point &p = cuts.points()[point];
        on_cut = on_cut && p.level == first;
        reach = std::max(reach, p.local[0] * side);
      }
    }
    if (!on_cut && reach > most) {
      most = reach;
      face = piece.face;
    }
  }
  const double needed = most * std::fabs(angle);
  if (needed < bands.length) {
    return true;
  }
  string message = op_says(call);
  append(message, "the bend reaches its centre: ");
  append_face(message, s, face);
  append(message, " reaches ");
  append_float(message, std::ceil(most * 1000) / 1000);
  append(message, " m towards it, and the radius is ");
  append_float(message, std::floor(bands.length / std::fabs(angle) * 1000) / 1000);
  append(message, " m; use an extent of more than ");
  append_float(message, std::ceil(needed * 1000) / 1000);
  append(message, " m, a smaller angle, or an axis that lies nearer to the inner side");
  call.fail(std::move(message));
  return false;
}

static void shape_bend(OpCall &call)
{
  change_shape(call, bend, check_reach, false, tipped_by);
}

/* ---- The table ---- */

bool add_deform_ops(OpTable &table, string &why)
{
  const TypeId shape = table.find_type(kShapeType), frame = table.find_type(kFrameType);
  if (shape == kNoType || frame == kNoType) {
    why = "shape.twist and shape.bend need the types shape and frame in the table first";
    return false;
  }
  Value to_end, choose;
  to_end.type = kFloat;
  choose.type = kInt;
  const struct {
    const char *name;
    void (*fn)(OpCall &);
  } ops[] = {{"shape.twist", shape_twist}, {"shape.bend", shape_bend}};
  for (const auto &o : ops) {
    OpDef op;
    op.name = o.name;
    op.inputs = Vector<InputDef>{InputDef{"shape", shape, false, Value()}, InputDef{"axis", frame, true, Value()},
                                 InputDef{"angle", kFloat, false, Value()}, InputDef{"extent", kFloat, false, to_end},
                                 InputDef{"bands", kInt, false, choose}};
    op.outputs = Vector<OutputDef>{OutputDef{"shape", shape}, OutputDef{"end", frame}};
    op.tier = OpTier::Exact;
    op.fn = o.fn;
    if (table.add_op(std::move(op), why) < 0) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::shape
