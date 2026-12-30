/* profile.make, profile.pick and profile.rect, and the table. frame.fit and profile.inset have files of their own. */

#include "ubertopo/shape/profile/profile_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/units.h"

#include "litestl/util/set.h"

#include <algorithm>

namespace ubertopo::shape {

using namespace proc;

/* ---- profile.make and profile.pick ---- */

/* A profile from corners as a user has typed them. Null, with a reason, if they aren't one. */
static ObjectPtr profile_from(Vector<Corner> corners, string &why)
{
  if (corners.size() == 0) {
    why = "there are no corners";
    return ObjectPtr();
  }
  if (corners.size() > kMaxCorners) {
    why = "there are more than 4096 corners";
    return ObjectPtr();
  }
  for (const Corner &c : corners) {
    if (c.ring < 0) {
      why = "the corner ";
      append_excerpt(why, view(c.key));
      append(why, " has the ring ");
      append_int(why, c.ring);
      append(why, "; the outer ring is 0, and holes have higher numbers");
      return ObjectPtr();
    }
  }
  /* the holes by their numbers, which may leave some out; the corners of a ring stay in the list's order */
  std::stable_sort(corners.begin(), corners.end(), [](const Corner &a, const Corner &b) { return a.ring < b.ring; });
  if (corners[0].ring != 0) {
    why = "no corner has the ring 0, which is the outer one";
    return ObjectPtr();
  }
  int64_t rings = 0, number = 0;
  for (Corner &c : corners) {
    if (c.ring != number) {
      number = c.ring;
      rings++;
    }
    c.ring = rings;
  }
  return make_profile(std::move(corners), why);
}

static void profile_make(OpCall &call)
{
  constexpr int kBefore = 0;                         /* the input */
  constexpr int kKey = 0, kX = 1, kY = 2, kRing = 3; /* the fields of a corner */
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List &list = *records.list;
  Vector<Corner> corners;
  for (int i = 0; i < list.size(); i++) {
    corners.append(Corner{list.text(i, kKey), call.make_id(records.names[i]), list.number(i, kX), list.number(i, kY),
                          list.whole(i, kRing)});
  }
  string why;
  ObjectPtr made = profile_from(std::move(corners), why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* The fields of an outline_corner. */
constexpr int kOutline = 1, kCorner = 2, kPickX = 3, kPickY = 4, kPickRing = 5;

/* `; the list has "office", "store" and 3 more`, each name once and in the order of the list. */
static void append_outlines(string &out, const List &list)
{
  constexpr int kMostNames = 20;
  litestl::util::Set<PersistentId> seen;
  int count = 0;
  for (int i = 0; i < list.size(); i++) {
    const string name = list.text(i, kOutline);
    if (!seen.add(ident::derive(ident::tag::ProcKey, view(name)))) {
      continue;
    }
    if (count < kMostNames) {
      append(out, count == 0 ? "; the list has " : ", ");
      append_excerpt(out, view(name));
    }
    count++;
  }
  if (count > kMostNames) {
    append(out, " and ");
    append_int(out, count - kMostNames);
    append(out, " more");
  }
}

static void profile_pick(OpCall &call)
{
  constexpr int kBefore = 0, kName = 1, kOtherwise = 2; /* the inputs */
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List &list = *records.list;
  const string name = call.input(kName).value().s;
  Vector<Corner> corners;
  for (int i = 0; i < list.size(); i++) {
    const string outline = list.text(i, kOutline), key = list.text(i, kCorner);
    if (outline.size() == 0) {
      string message = op_says(call) + "entry ";
      append_int(message, i);
      append(message, ", the corner ");
      append_excerpt(message, view(key));
      append(message, ", names no outline");
      return call.fail(std::move(message));
    }
    if (view(outline) == view(name)) {
      /* the id follows from the corner's key, as in profile.rect, so it doesn't depend on which of the two it is */
      const PersistentId id = call.make_id(view(key));
      corners.append(Corner{key, id, list.number(i, kPickX), list.number(i, kPickY), list.whole(i, kPickRing)});
    }
  }
  if (corners.size() == 0) {
    if (call.given(kOtherwise)) {
      return call.give(0, call.input(kOtherwise).shared_object());
    }
    string message = op_says(call);
    if (name.size() == 0) {
      append(message, "the name of the outline is empty");
    } else {
      append(message, "there is no outline ");
      append_excerpt(message, view(name));
    }
    if (list.size() == 0) {
      append(message, "; the list has no corners");
    }
    append_outlines(message, list);
    return call.fail(std::move(message), kName);
  }
  string why;
  ObjectPtr made = profile_from(std::move(corners), why);
  if (!made) {
    string message = op_says(call) + "the outline ";
    append_excerpt(message, view(name));
    append(message, ": ");
    return call.fail(message + why);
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

static TypeId add_outline_corner_type(OpTable &table, string &why)
{
  ListDef def;
  def.name = kOutlineCornerType;
  def.key = "key";
  for (const char *text : {"key", "outline", "corner"}) {
    def.fields.append(FieldDef{text, kString, Value()});
  }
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
  const TypeId outline_corner = corner < 0 ? kNoType : add_outline_corner_type(table, why);
  if (outline_corner < 0) {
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
         add("profile.pick",
             {InputDef{"before", outline_corner, true, Value()}, InputDef{"name", kString, false, Value()},
              InputDef{"otherwise", profile, true, Value()}},
             {{"profile", profile}}, {ParamDef{"corners", outline_corner, false, Value()}}, profile_pick) &&
         add("profile.rect", {InputDef{"width", kFloat, false, ten}, InputDef{"depth", kFloat, false, ten}},
             {{"profile", profile}}, {}, profile_rect) &&
         add("frame.fit", {InputDef{"profile", profile, false, Value()}}, {{"profile", profile}, {"frame", frame}}, {},
             frame_fit) &&
         add("profile.inset", {InputDef{"profile", profile, false, Value()}, InputDef{"distance", kFloat, false, Value()}},
             {{"profile", profile}}, {}, profile_inset);
}

} // namespace ubertopo::shape
