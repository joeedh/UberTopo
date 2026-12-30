#include "ubertopo/shape/deform/deform_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/deform/volume_check.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

constexpr int kShape = kChangedInput;
enum Output : int { kChanged, kEnd };

} // namespace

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

/* An extent of 0 becomes the end of the shape. False if the call has failed. An empty shape keeps the 0. */
static bool find_extent(OpCall &call, const Shape &s, Bands &bands)
{
  if (s.places()->size() == 0) {
    return true;
  }
  const double reach = reach_along(s, bands.axis);
  if (!(reach > kOnCut)) {
    string message = op_says(call);
    append(message, "nothing of the shape lies beyond the beginning of the axis: it ends at ");
    append_float(message, reach);
    append(message, " m along it");
    call.fail(std::move(message), call.given(kAxisInput) ? int(kAxisInput) : kShape);
    return false;
  }
  bands.length = bands.length == 0 ? reach : bands.length;
  return true;
}

/* What shape.twist and shape.bend have in common. */
static void change_shape(OpCall &call, const BandMotion &motion, BandCheck check, bool keeps_volume)
{
  const Shape &s = call.object<Shape>(kShape);
  Bands bands;
  if (!read_bands(call, false, bands) || !find_extent(call, s, bands)) {
    return;
  }
  Frame end = bands.axis;
  if (bands.length > 0) {
    end = end_of(bands, motion);
  }
  else {
    /* an empty shape has no end. Any length does that is wide enough for the bands */
    bands.length = bands.count;
  }
  ObjectPtr made = move_bands(call, s, bands, motion.formula, check);
  if (!made || (keeps_volume && !check_volumes(call, s, static_cast<const Shape &>(*made), bands.count))) {
    return;
  }
  call.give(kChanged, std::move(made));
  call.give(kEnd, make_object(FrameValue(end)));
}

/* ---- shape.twist ---- */

static void shape_twist(OpCall &call)
{
  change_shape(call, kTwist, nullptr, true);
}

/* ---- shape.bend ---- */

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
  change_shape(call, kBend, check_reach, false);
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
