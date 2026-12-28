/* query.inside and query.distance. */

#include "ubertopo/shape/scatter/query_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/scatter/level_distance.h"

namespace ubertopo::shape {

using namespace proc;

static void query_inside(OpCall &call)
{
  constexpr int kPoints = 0, kArea = 1;
  Vector<LevelPoint, 1> points;
  if (!take_points(call, kPoints, points)) {
    return;
  }
  CellsBuilder flags(CellType::Bool, int(points.size()));
  for (const uint8_t inside : points_in_area(points, sides_of(call.object<Profile>(kArea)))) {
    flags.add_bool(inside != 0);
  }
  string why;
  give_column(call, 0, call.object<Collection>(kPoints).ids(), flags.finish(why));
}

static void query_distance(OpCall &call)
{
  constexpr int kPoints = 0, kCurve = 1, kArea = 2, kPlaces = 3, kFarthest = 4;
  if (!call.given(kCurve) && !call.given(kArea) && !call.given(kPlaces)) {
    return call.fail(op_says(call) + "there is nothing to measure from: it needs a curve, an area or places");
  }
  Vector<LevelPoint, 1> points, places;
  if (!check_farthest(call, kFarthest) || !take_points(call, kPoints, points) ||
      (call.given(kPlaces) && !take_points(call, kPlaces, places)))
  {
    return;
  }
  Vector<LevelLine> area, lines;
  if (call.given(kArea)) {
    area = sides_of(call.object<Profile>(kArea));
    lines = area;
  }
  if (call.given(kCurve) && !add_lines(call.object<Path>(kCurve), lines)) {
    string message = op_says(call) + "the bends of the curve are too long: they need more than ";
    append_int(message, kMaxLevelLines);
    append(message, " straight pieces");
    return call.fail(std::move(message), kCurve);
  }
  for (const LevelPoint &p : places) {
    lines.append(LevelLine{p, p});
  }
  give_distances(call, 0, kPoints, level_distances(points, lines, area, call.number(kFarthest)));
}

bool add_query_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const TypeId profile = table.find_type(kProfileType), curve = table.find_type(kCurveType);
  if (coll == kNoType || column == kNoType || profile == kNoType || curve == kNoType) {
    why = "the queries need the types coll, column, profile and curve in the table first";
    return false;
  }
  Value farthest;
  farthest.type = kFloat;
  farthest.f[0] = 50;
  const auto add = [&](const char *name, Vector<InputDef> inputs, OutputDef output, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs.append(std::move(output));
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  return add("query.inside", {InputDef{"points", coll, false, Value()}, InputDef{"area", profile, false, Value()}},
             OutputDef{"flags", column}, query_inside) &&
         add("query.distance",
             {InputDef{"points", coll, false, Value()}, InputDef{"curve", curve, true, Value()},
              InputDef{"area", profile, true, Value()}, InputDef{"places", coll, true, Value()},
              InputDef{"farthest", kFloat, false, farthest}},
             OutputDef{"values", column}, query_distance);
}

} // namespace ubertopo::shape
