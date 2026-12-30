#include "ubertopo/shape/deform/place_ops.h"

#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/shape/deform/band_inputs.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

namespace {

constexpr int kItems = kChangedInput;

/* A row before the change. */
struct Stand {
  double3 local;
  uint32_t level;
};

} // namespace

/* By how many degrees the parts turn that have this level and height. */
static double turn_at(const Stand &at, const Bands &bands, bool by_band)
{
  const int cut = int(at.level / 2); /* the one that it is on, or the next one */
  if (cut > bands.count || (at.level % 2 == 1 && cut == bands.count)) {
    return bands.degrees;
  }
  if (at.level % 2 == 1) {
    return bands.degrees * cut / bands.count;
  }
  return by_band ? bands.degrees * (2 * cut - 1) / (2 * bands.count) : bands.degrees * (at.local[2] / bands.length);
}

/* Whether all parts between two cuts are on this side of the centre of the arc, as check_reach() in deform_ops.cc asks
 * it of the faces. */
static bool check_reach(OpCall &call, const Placements &in, const Bands &bands, const Vector<Stand> &stands)
{
  const double angle = bands.degrees * kRadians;
  double most = 0;
  int worst = -1;
  for (int row = 0; row < in.size(); row++) {
    const double reach = stands[row].local[0] * (angle < 0 ? -1 : 1);
    if (is_between_cuts(stands[row].level, bands) && reach > most) {
      most = reach;
      worst = row;
    }
  }
  const double needed = most * std::fabs(angle);
  if (needed < bands.length) {
    return true;
  }
  string what("the bend reaches its centre: the part stands ");
  append_float(what, std::ceil(most * 1000) / 1000);
  append(what, " m towards it, and the radius is ");
  append_float(what, std::floor(bands.length / std::fabs(angle) * 1000) / 1000);
  append(what, " m; use an extent of more than ");
  append_float(what, std::ceil(needed * 1000) / 1000);
  append(what, " m, a smaller angle, or an axis that lies nearer to the inner side");
  fail_placement(call, in, worst, view(what), kItems);
  return false;
}

/* What both ops have in common. @p by_band: a part between two cuts turns by the middle angle of its band. */
static void change_places(OpCall &call, const BandMotion &motion, bool by_band, bool has_centre)
{
  const Placements in = read_placements(call, kItems, PlacementRows::FramesOnly);
  Bands bands;
  if (!in || !only_one_frame(call, kItems) || !read_bands(call, true, bands) || !check_bands(call, bands)) {
    return;
  }
  const FrameMatrix axis = matrix_of(bands.axis);
  Vector<Stand> stands;
  for (int row = 0; row < in.size(); row++) {
    if (!is_free_row(call, in, row, kItems)) {
      return;
    }
    const Frame f = in.frame(row);
    Stand at;
    at.local = local_place(axis, double3(f.at[0], f.at[1], f.at[2]));
    at.level = bands.level_of(at.local[2]);
    stands.append(at);
  }
  if (has_centre && !check_reach(call, in, bands, stands)) {
    return;
  }
  Frame to_axis;
  std::copy_n(bands.axis.turn, 4, to_axis.turn);
  const Frame from_axis = inverse(to_axis);
  CellsBuilder frames(CellType::Frame, in.size());
  for (int row = 0; row < in.size(); row++) {
    const Stand &at = stands[row];
    Frame f = in.frame(row);
    /* so that nothing is rounded where nothing moves */
    if (bands.degrees != 0 && !(at.local[2] <= 0)) {
      double metres[3];
      if (!place_from_local(axis, move_place(at.local, at.level, bands, motion.formula), metres)) {
        return fail_placement(call, in, row, "it would be more than 8192 m from the origin", kItems);
      }
      const Frame turned = compose(compose(to_axis, motion.turned(turn_at(at, bands, by_band))), from_axis);
      std::fill_n(f.at, 3, 0.0);
      f = compose(turned, f);
      std::copy_n(metres, 3, f.at);
    }
    if (!add_new_frame(call, frames, in, row, f, kItems)) {
      return;
    }
  }
  string why;
  Collection out = *in.items;
  out.set(kFrameColumn, frames.finish(why));
  call.give(0, make_object(std::move(out)));
  call.give(1, make_object(FrameValue(end_of(bands, motion))));
}

static void place_twist(OpCall &call)
{
  change_places(call, kTwist, false, false);
}

static void place_bend(OpCall &call)
{
  change_places(call, kBend, true, true);
}

bool add_place_deform_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), frame = table.find_type(kFrameType);
  if (coll == kNoType || frame == kNoType) {
    why = "place.twist and place.bend need the types coll and frame in the table first";
    return false;
  }
  Value choose;
  choose.type = kInt;
  const struct {
    const char *name;
    void (*fn)(OpCall &);
  } ops[] = {{"place.twist", place_twist}, {"place.bend", place_bend}};
  for (const auto &o : ops) {
    OpDef op;
    op.name = o.name;
    op.inputs = Vector<InputDef>{InputDef{"items", coll, false, Value()}, InputDef{"axis", frame, true, Value()},
                                 InputDef{"angle", kFloat, false, Value()}, InputDef{"extent", kFloat, false, Value()},
                                 InputDef{"bands", kInt, false, choose}};
    op.outputs = Vector<OutputDef>{OutputDef{"items", coll}, OutputDef{"end", frame}};
    op.tier = OpTier::Exact;
    op.fn = o.fn;
    if (table.add_op(std::move(op), why) < 0) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::shape
