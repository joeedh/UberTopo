/* profile.make and profile.rect, and the table. frame.fit and profile.inset have files of their own. */

#include "ubertopo/shape/profile/profile_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/units.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;

/* ---- profile.make ---- */

static void profile_make(OpCall &call)
{
  constexpr int kBefore = 0;                             /* the input */
  constexpr int kKey = 0, kX = 1, kY = 2, kRing = 3;     /* the fields of a corner */
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List &list = *records.list;
  if (list.size() == 0) {
    return call.fail(op_says(call) + "there are no corners");
  }
  if (list.size() > kMaxCorners) {
    return call.fail(op_says(call) + "there are more than 4096 corners");
  }
  Vector<Corner> corners;
  for (int i = 0; i < list.size(); i++) {
    Corner c{list.text(i, kKey), call.make_id(records.names[i]), list.number(i, kX), list.number(i, kY),
             list.whole(i, kRing)};
    if (c.ring < 0) {
      string message = op_says(call) + "the corner ";
      append_excerpt(message, view(c.key));
      append(message, " has the ring ");
      append_int(message, c.ring);
      append(message, "; the outer ring is 0, and holes have higher numbers");
      return call.fail(std::move(message));
    }
    corners.append(std::move(c));
  }
  /* the holes by their numbers, which may leave some out; the corners of a ring stay in the list's order */
  std::stable_sort(corners.begin(), corners.end(), [](const Corner &a, const Corner &b) { return a.ring < b.ring; });
  if (corners[0].ring != 0) {
    return call.fail(op_says(call) + "no corner has the ring 0, which is the outer one");
  }
  int64_t rings = 0, number = 0;
  for (Corner &c : corners) {
    if (c.ring != number) {
      number = c.ring;
      rings++;
    }
    c.ring = rings;
  }
  string why;
  ObjectPtr made = make_profile(std::move(corners), why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* ---- profile.rect ---- */

static void profile_rect(OpCall &call)
{
  constexpr int kWidth = 0, kDepth = 1;
  for (const int side : {kWidth, kDepth}) {
    if (call.number(side) < kLeastLength) {
      string message = op_says(call);
      append(message, view(call.op().inputs[side].name));
      append(message, " is ");
      append_float(message, call.number(side));
      append(message, ", but has to be at least 0.01 m");
      return call.fail(std::move(message), side);
    }
  }
  const double w = call.number(kWidth), d = call.number(kDepth);
  const struct {
    const char *key;
    double x, y;
  } places[] = {{"a", 0, 0}, {"b", w, 0}, {"c", w, d}, {"d", 0, d}};
  Vector<Corner> corners;
  for (const auto &p : places) {
    corners.append(Corner{string(p.key), call.make_id(p.key), p.x, p.y, 0});
  }
  string why;
  ObjectPtr made = make_profile(std::move(corners), why);
  if (!made) {
    return call.fail(op_says(call) + why); /* beyond kMaxCoordinate */
  }
  call.give(0, std::move(made));
}

/* ---- The table ---- */

static TypeId add_corner_type(OpTable &table, string &why)
{
  ListDef def;
  def.name = kCornerType;
  def.key = "key";
  def.fields.append(FieldDef{"key", kString, Value()});
  def.fields.append(FieldDef{"x", kFloat, Value()});
  def.fields.append(FieldDef{"y", kFloat, Value()});
  def.fields.append(FieldDef{"ring", kInt, Value()});
  return table.add_list(std::move(def), why);
}

bool add_profile_ops(OpTable &table, string &why)
{
  const TypeId frame = table.find_type(kFrameType);
  if (table.find_type(kCollType) == kNoType || frame == kNoType) {
    why = "the ops on profiles need the types coll and frame in the table first";
    return false;
  }
  TypeDef type;
  type.name = kProfileType;
  type.fns = profile_fns();
  const TypeId profile = table.add_type(std::move(type), why);
  const TypeId corner = profile < 0 ? kNoType : add_corner_type(table, why);
  if (corner < 0) {
    return false;
  }
  const auto add = [&](const char *name, Vector<InputDef> inputs, Vector<OutputDef> outputs, Vector<ParamDef> params,
                       OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs = std::move(outputs);
    op.params = std::move(params);
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  Value ten;
  ten.type = kFloat;
  ten.f[0] = 10;
  return add("profile.make", {InputDef{"before", corner, true, Value()}}, {{"profile", profile}},
             {ParamDef{"corners", corner, false, Value()}}, profile_make) &&
         add("profile.rect", {InputDef{"width", kFloat, false, ten}, InputDef{"depth", kFloat, false, ten}},
             {{"profile", profile}}, {}, profile_rect) &&
         add("frame.fit", {InputDef{"profile", profile, false, Value()}}, {{"profile", profile}, {"frame", frame}}, {},
             frame_fit) &&
         add("profile.inset", {InputDef{"profile", profile, false, Value()}, InputDef{"distance", kFloat, false, Value()}},
             {{"profile", profile}}, {}, profile_inset);
}

} // namespace ubertopo::shape
