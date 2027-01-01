/* curve.alignment and curve.profile: the line of a road (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road's
 * line"). The order of the operations is part of the results, so a change of it changes hashes. */

#include "ubertopo/shape/path/path_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/profile/corner_checks.h"
#include "ubertopo/shape/units.h"

#include "litestl/math/detmath.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* ---- curve.alignment ---- */

/* In radians. A line that turns by less goes straight on: over 10 km that makes 10 micrometres. */
constexpr double kNoTurn = 1e-9;

/* A point where two straight lines would meet, or an end of the line. */
struct BendPoint {
  string key;
  /* what the ids are made from */
  PersistentId name;
  double x = 0, y = 0;
  Bend bend;
  /* how much of the straight lines on both sides the bend takes away */
  double room = 0;
  /* to the next point */
  double length = 0;
  Direction direction;
};

/* For messages. */
static void append_rounded(string &out, double v)
{
  append_float(out, std::floor(v * 100 + 0.5) / 100);
}
static void append_degrees(string &out, double radians)
{
  append_rounded(out, std::fabs(radians) * (180 / 3.14159265358979323846));
  append(out, " degrees");
}

/* The length and the direction of the straight line behind each point. */
static bool measure_lines(Vector<BendPoint> &points, string &why)
{
  for (const BendPoint &p : points) {
    if (!(std::fabs(p.x) <= kMaxCoordinate && std::fabs(p.y) <= kMaxCoordinate)) {
      why = "the point ";
      append_excerpt(why, view(p.key));
      append(why, " is more than 67108864 m from the origin");
      return false;
    }
  }
  for (int i = 0; i + 1 < int(points.size()); i++) {
    BendPoint &a = points[i];
    const BendPoint &b = points[i + 1];
    const double x = b.x - a.x, y = b.y - a.y;
    a.length = std::sqrt(x * x + y * y);
    a.direction = {x / a.length, y / a.length};
    if (a.length < kLeastLength - kNearly) {
      why = "the points ";
      append_excerpt(why, view(a.key));
      append(why, " and ");
      append_excerpt(why, view(b.key));
      append(why, " are ");
      append_float(why, a.length);
      append(why, " m apart, which is less than 1 cm");
      return false;
    }
  }
  return true;
}

/* How far the line turns at a point between two others. */
static double turn_at(const BendPoint &before, const BendPoint &at)
{
  const Direction a = before.direction, b = at.direction;
  return litestl::math::detmath::atan2(a.x * b.y - a.y * b.x, a.x * b.x + a.y * b.y);
}

/* Whether nothing is wrong with the bend at a point, seen for itself. */
static bool check_bend(const BendPoint &p, double turn, string &why)
{
  const Bend &bend = p.bend;
  const double most = std::fabs(turn) * bend.radius;
  const auto refuse = [&](const char *what) {
    append(why, what);
    append(why, " at the point ");
    append_excerpt(why, view(p.key));
  };
  if (std::fabs(turn) > kMostTurn) {
    why = "the line turns by ";
    append_degrees(why, turn);
    refuse("");
    append(why, ", and can't turn by more than 150");
    return false;
  }
  if (!(bend.radius >= kLeastRadius)) {
    refuse("the radius");
    append(why, " is ");
    append_float(why, bend.radius);
    append(why, " m, but has to be at least 10 m");
    return false;
  }
  if (!(bend.transition >= 0)) {
    refuse("the transition");
    append(why, " is ");
    append_float(why, bend.transition);
    append(why, " m long, but can't be less than 0");
    return false;
  }
  if (bend.transition > most + kNearly) {
    refuse("the transition");
    append(why, " is ");
    append_float(why, bend.transition);
    append(why, " m long, and a turn of ");
    append_degrees(why, turn);
    append(why, " with the radius ");
    append_float(why, bend.radius);
    append(why, " m allows at most ");
    append_rounded(why, most);
    append(why, " m");
    return false;
  }
  if (std::fabs(turn) > kNoTurn && most + bend.transition < kStep) {
    refuse("the bend");
    append(why, " would be less than a step of 2^-13 m long, as the line turns by only ");
    append_float(why, std::fabs(turn));
    append(why, " radians; without the point the line is straight there");
    return false;
  }
  return true;
}

/* Finds the turns, and the room that each bend takes. A point at which the line goes straight on is left out. */
static bool find_bends(Vector<BendPoint> &points, string &why)
{
  if (!measure_lines(points, why)) {
    return false;
  }
  Vector<BendPoint> out;
  for (int i = 0; i < int(points.size()); i++) {
    if (i == 0 || i + 1 == int(points.size())) {
      points[i].bend = Bend();
    }
    else {
      const double turn = turn_at(points[i - 1], points[i]);
      if (!check_bend(points[i], turn, why)) {
        return false;
      }
      if (std::fabs(turn) <= kNoTurn) {
        continue;
      }
    }
    out.append(points[i]);
  }
  points = std::move(out);
  if (!measure_lines(points, why)) {
    return false;
  }
  for (int i = 1; i + 1 < int(points.size()); i++) {
    Bend &bend = points[i].bend;
    bend.turn = turn_at(points[i - 1], points[i]);
    const double transition = std::min(bend.transition, std::fabs(bend.turn) * bend.radius);
    bend.transition = transition < kStep ? 0 : transition;
    points[i].room = bend_room(bend);
  }
  return true;
}

/* Whether the line between a point and the next one is long enough for their bends. A step may be missing: two bends
 * touch if there is less than a step between them, or if they overlap by less than one. */
static bool check_room(const BendPoint &a, const BendPoint &b, string &why)
{
  if (a.length - a.room - b.room >= -kStep) {
    return true;
  }
  why = a.bend && b.bend ? "the bends at the points " : "the bend at the point ";
  append_excerpt(why, view(a.bend ? a.key : b.key));
  if (a.bend && b.bend) {
    append(why, " and ");
    append_excerpt(why, view(b.key));
  }
  append(why, a.bend && b.bend ? " need " : " needs ");
  append_rounded(why, a.bend ? a.room : b.room);
  if (a.bend && b.bend) {
    append(why, " m and ");
    append_rounded(why, b.room);
  }
  append(why, " m of the line from ");
  append_excerpt(why, view(a.key));
  append(why, " to ");
  append_excerpt(why, view(b.key));
  append(why, ", which is ");
  append_rounded(why, a.length);
  append(why, " m long");
  return false;
}

static string with_ending(const string &key, std::string_view ending)
{
  string out = key;
  append(out, ending);
  return out;
}

void curve_alignment(OpCall &call)
{
  constexpr int kBefore = 0;                                            /* the input */
  constexpr int kKey = 0, kX = 1, kY = 2, kRadius = 3, kTransition = 4; /* the fields of a point */
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List &list = *records.list;
  Vector<BendPoint> points;
  for (int i = 0; i < list.size(); i++) {
    BendPoint p;
    p.key = list.text(i, kKey);
    p.name = records.names[i];
    p.x = list.number(i, kX);
    p.y = list.number(i, kY);
    p.bend = {list.number(i, kRadius), list.number(i, kTransition)};
    points.append(std::move(p));
  }
  string why;
  if (points.size() < 2) {
    return call.fail(op_says(call) + "a line needs at least two points");
  }
  if (!find_bends(points, why)) {
    return call.fail(op_says(call) + why);
  }
  Vector<Waypoint> path;
  for (int i = 0; i < int(points.size()); i++) {
    const BendPoint &p = points[i];
    const BendPoint *before = i > 0 ? &points[i - 1] : nullptr;
    const BendPoint *after = i + 1 < int(points.size()) ? &points[i + 1] : nullptr;
    if (after && !check_room(p, *after, why)) {
      return call.fail(op_says(call) + why);
    }
    const bool touches_before = before && before->length - before->room - p.room < kStep;
    const bool touches_after = after && p.length - p.room - after->room < kStep;
    if (!p.bend) {
      /* a bend that reaches an end of the line begins or ends there */
      if (!touches_before && !touches_after) {
        path.append(Waypoint{p.key, call.make_id(p.name), p.x, p.y, 0});
      }
      continue;
    }
    if (touches_before && before->bend) {
      path.last().bend = p.bend; /* the point at the end of the other bend */
    }
    else {
      const double x = touches_before ? before->x : p.x - before->direction.x * p.room;
      const double y = touches_before ? before->y : p.y - before->direction.y * p.room;
      path.append(Waypoint{with_ending(p.key, kBendIn), call.make_id(p.name, "in"), x, y, 0, p.bend});
    }
    const bool at_end = touches_after && !after->bend;
    const double x = at_end ? after->x : p.x + p.direction.x * p.room;
    const double y = at_end ? after->y : p.y + p.direction.y * p.room;
    path.append(Waypoint{with_ending(p.key, kBendOut), call.make_id(p.name, "out"), x, y, 0});
  }
  ObjectPtr made = make_path(std::move(path), false, why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* ---- curve.profile ---- */

void curve_profile(OpCall &call)
{
  constexpr int kCurve = 0, kAt = 1, kDistance = 2, kHeight = 3;
  const Path &path = call.object<Path>(kCurve);
  if (path.closed()) {
    return call.fail(op_says(call) + "the curve is closed, and only one with a beginning and an end can have a profile",
                     kCurve);
  }
  const IdArrayPtr &ids = call.object<Collection>(kAt).ids();
  RowMap distance_at, height_at;
  if (!needs_numbers(call, kDistance) || !needs_numbers(call, kHeight) ||
      !match_column(call, *ids, kAt, kDistance, false, distance_at) ||
      !match_column(call, *ids, kAt, kHeight, false, height_at))
  {
    return;
  }
  const Cells &distances = call.object<ColumnValues>(kDistance).cells();
  const Cells &heights = call.object<ColumnValues>(kHeight).cells();
  if (ids->size() < 2) {
    return call.fail(op_says(call) + "a profile needs at least two rows", kAt);
  }
  /* in the order of their distances, whatever the order of the table is */
  Vector<int> order;
  for (int row = 0; row < ids->size(); row++) {
    order.append(row);
  }
  const auto distance = [&](int row) { return distances.as_float(distance_at[row]); };
  std::sort(order.begin(), order.end(),
            [&](int a, int b) { return distance(a) != distance(b) ? distance(a) < distance(b) : a < b; });
  const double length = Measured(path).length();
  const int last = int(order.size()) - 1;
  for (const int i : {0, last}) {
    const double at = distance(order[i]), wanted = i == 0 ? 0 : length;
    if (!(std::fabs(at - wanted) <= kEndTolerance)) {
      string what = "is at the distance ";
      append_float(what, at);
      append(what, i == 0 ? " m and is the first one, but the heights have to begin at 0 with the curve" :
                            " m and is the last one, but the heights have to end with the curve, at ");
      if (i > 0) {
        append_float(what, length);
        append(what, " m");
      }
      return fail_row(call, *ids, order[i], view(what), kDistance);
    }
  }
  Vector<HeightRow> rows;
  for (int i = 0; i <= last; i++) {
    const int row = order[i];
    rows.append({i == 0 ? 0 : i == last ? length : distance(row), heights.as_float(height_at[row])});
    if (i > 0 && rows[i].distance - rows[i - 1].distance < kLeastLength - kNearly) {
      string what = "is at the distance ";
      append_float(what, distance(row));
      append(what, " m, less than 1 cm behind row ");
      append_int(what, order[i - 1]);
      return fail_row(call, *ids, row, view(what), kDistance);
    }
  }
  set_grades(rows);
  HeightLine line(rows);
  const Steepest most = steepest(line);
  if (most.grade > kMostGrade) {
    const string what = string("comes before a place that is too steep: ") + grade_text(most);
    return fail_row(call, *ids, order[most.row], view(what), kHeight);
  }
  string why;
  ObjectPtr made = make_path(waypoints_of(path), false, why, std::move(line));
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* ---- The table ---- */

bool add_alignment_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const TypeId curve = table.find_type(kCurveType);
  if (coll == kNoType || column == kNoType || curve == kNoType) {
    why = "the ops on a road's line need the types coll, column and curve in the table first";
    return false;
  }
  ListDef points;
  points.name = kBendPointType;
  points.key = "key";
  points.fields.append(FieldDef{"key", kString, Value()});
  for (const char *name : {"x", "y", "radius", "transition"}) {
    points.fields.append(FieldDef{name, kFloat, Value()});
  }
  const TypeId point = table.add_list(std::move(points), why);
  if (point < 0) {
    return false;
  }
  OpDef alignment, profile, raise;
  alignment.name = "curve.alignment";
  alignment.inputs.append(InputDef{"before", point, true, Value()});
  alignment.params.append(ParamDef{"points", point, false, Value()});
  alignment.fn = curve_alignment;
  profile.name = "curve.profile";
  profile.inputs.append(InputDef{"curve", curve, false, Value()});
  profile.inputs.append(InputDef{"at", coll, false, Value()});
  profile.inputs.append(InputDef{"distance", column, false, Value()});
  profile.inputs.append(InputDef{"height", column, false, Value()});
  profile.fn = curve_profile;
  Value ramp;
  ramp.type = kFloat;
  ramp.f[0] = 60;
  raise.name = "curve.raise";
  raise.inputs.append(InputDef{"curve", curve, false, Value()});
  raise.inputs.append(InputDef{"spans", coll, false, Value()});
  raise.inputs.append(InputDef{"heights", column, false, Value()});
  raise.inputs.append(InputDef{"ramp", kFloat, false, ramp});
  raise.fn = curve_raise;
  for (OpDef *op : {&alignment, &profile, &raise}) {
    op->outputs.append(OutputDef{"curve", curve});
    op->tier = OpTier::Exact;
    if (table.add_op(std::move(*op), why) < 0) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::shape
