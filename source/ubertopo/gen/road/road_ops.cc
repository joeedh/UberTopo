/* corridor.fit, and the table. The others are in lanes.cc, clearance.cc, keep_clear.cc,
 * mouth/road_mouth.cc, mouth/level_mouth.cc, mouth/corridor_apron.cc and place/place_ops.cc, and those of bridge/ add themselves. */

#include "ubertopo/gen/road/road_ops.h"

#include "ubertopo/gen/road/bridge/bridge_ops.h"
#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/gen/road/clearance.h"
#include "ubertopo/gen/road/fit_corridor.h"
#include "ubertopo/gen/road/gap_rows.h"
#include "ubertopo/gen/road/keep_clear.h"
#include "ubertopo/gen/road/mouth/corridor_apron.h"
#include "ubertopo/gen/road/mouth/level_mouth.h"
#include "ubertopo/gen/road/mouth/mouth.h"
#include "ubertopo/gen/road/mouth/road_mouth.h"
#include "ubertopo/gen/road/place/place_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/faces/shape_ops.h"

namespace ubertopo::road {

using namespace proc;

/* ---- corridor.fit ---- */

static void corridor_fit(OpCall &call)
{
  constexpr int kTerrain = 0, kCurve = 1, kLanes = 2, kCut = 3, kFill = 4, kVerge = 5, kLimit = 6, kStep = 7,
                kMaterial = 8, kGaps = 9, kWallMaterial = 10;
  constexpr double kMostRun = 100, kLeastVerge = 0.1, kMostVerge = 100, kMostLimit = 200, kLeastStep = 5,
                   kMostStep = 10000;
  FitSettings settings;
  settings.cut = call.number(kCut);
  settings.fill = call.number(kFill);
  settings.verge = call.number(kVerge);
  settings.limit = call.number(kLimit);
  settings.step = call.number(kStep);
  settings.material = call.input(kMaterial).value().s;
  settings.wall_material = call.input(kWallMaterial).value().s;
  if (!check_number(call, kCut, "the slope in a cut", 0, kMostRun, " m for each metre of height") ||
      !check_number(call, kFill, "the slope of a fill", 0, kMostRun, " m for each metre of height") ||
      !check_number(call, kVerge, "the verge", kLeastVerge, kMostVerge, " m") ||
      !check_number(call, kLimit, "the limit of a slope's width", settings.verge, kMostLimit, " m") ||
      !check_number(call, kStep, "the largest length of a piece", kLeastStep, kMostStep, " m"))
  {
    return;
  }
  if (call.given(kGaps) && !read_gaps(call, kGaps, settings.gaps)) {
    return;
  }
  Corridor corridor;
  FitFault fault;
  if (!fit_corridor(call.object<terrain::Terrain>(kTerrain), call.object<shape::Path>(kCurve),
                    call.object<Lanes>(kLanes), settings, corridor, fault))
  {
    const int input = fault.about == FitFault::About::Lanes   ? kLanes :
                      fault.about == FitFault::About::Terrain ? kTerrain :
                      fault.about == FitFault::About::Gaps    ? kGaps :
                                                                kCurve;
    return call.fail(op_says(call) + fault.text, input);
  }
  corridor.terrain = call.input(kTerrain).content_hash();
  const auto metres = [](double v) {
    Value out;
    out.type = kFloat;
    out.f[0] = v;
    return out;
  };
  Value deepest = metres(corridor.deepest_cut), highest = metres(corridor.highest_fill);
  call.give(0, make_object(std::move(corridor)));
  call.give(1, std::move(deepest));
  call.give(2, std::move(highest));
}

/* ---- The table ---- */

bool add_road_ops(OpTable &table, string &why)
{
  const TypeId curve = table.find_type(shape::kCurveType), terrain = table.find_type(terrain::kTerrainType);
  const TypeId coll = table.find_type(kCollType), body = table.find_type(shape::kBodyType);
  const TypeId check = table.find_type(shape::kBodyCheckType), column = table.find_type(kColumnType);
  const TypeId shape = table.find_type(shape::kShapeType);
  if (column == kNoType || curve == kNoType || terrain == kNoType || coll == kNoType || body == kNoType ||
      check == kNoType || shape == kNoType)
  {
    why = "the ops on roads need the types coll, column, curve, shape, body, body_check and terrain in the table first";
    return false;
  }
  const auto add_type = [&](const char *name, TypeFns fns) {
    TypeDef type;
    type.name = name;
    type.fns = std::move(fns);
    return table.add_type(std::move(type), why);
  };
  const TypeId lanes = add_type(kLanesType, lanes_fns());
  TypeDef sides;
  sides.name = kSideType;
  sides.kind = TypeKind::Enum;
  for (const char *name : kSideNames) {
    sides.items.append(name);
  }
  const TypeId side = lanes < 0 ? kNoType : table.add_type(std::move(sides), why);
  if (side < 0) {
    return false;
  }
  ListDef widths;
  widths.name = kLaneWidthType;
  widths.key = "key";
  widths.fields.append(FieldDef{"key", kString, Value()});
  widths.fields.append(FieldDef{"distance", kFloat, Value()});
  widths.fields.append(FieldDef{"width", kFloat, Value()});
  const TypeId width = table.add_list(std::move(widths), why);
  if (width < 0) {
    return false;
  }
  const TypeId corridor = add_type(kCorridorType, corridor_fns());
  if (corridor < 0) {
    return false;
  }
  const TypeId mouth = add_type(kMouthType, mouth_fns());
  if (mouth < 0) {
    return false;
  }
  const auto number = [](double v) {
    Value out;
    out.type = kFloat;
    out.f[0] = v;
    return out;
  };
  const auto text = [](const char *v) {
    Value out;
    out.type = kString;
    out.s = v;
    return out;
  };
  const auto in = [](const char *name, TypeId of, Value value = Value()) {
    return InputDef{name, of, false, std::move(value)};
  };
  OpDef lane;
  lane.name = "road.lane";
  lane.inputs = {InputDef{"before", lanes, true, Value()}, in("key", kString),
                 in("crossfall", kFloat, number(-0.02)),   in("class", kString, text("lane")),
                 in("material", kString, text("asphalt")), InputDef{"widths_before", width, true, Value()}};
  lane.params = {ParamDef{"side", side, false, Value()}, ParamDef{"widths", width, false, Value()}};
  lane.outputs = {OutputDef{"lanes", lanes}};
  lane.fn = road_lane;
  OpDef fit;
  fit.name = "corridor.fit";
  fit.version = 2; /* 2: `gaps` and `wall_material` */
  fit.inputs = {in("terrain", terrain),
                in("curve", curve),
                in("lanes", lanes),
                in("cut", kFloat, number(1.5)),
                in("fill", kFloat, number(2)),
                in("verge", kFloat, number(1)),
                in("limit", kFloat, number(40)),
                in("step", kFloat, number(50)),
                in("material", kString, text("grass")),
                InputDef{"gaps", coll, true, Value()},
                in("wall_material", kString, text("concrete"))};
  fit.outputs = {OutputDef{"corridor", corridor}, OutputDef{"deepest_cut", kFloat}, OutputDef{"highest_fill", kFloat}};
  fit.fn = corridor_fit;
  OpDef place;
  place.name = "corridor.place";
  place.inputs = {in("ground", body), in("corridor", corridor)};
  place.params = {ParamDef{"check", check, false, Value()}};
  place.outputs = {OutputDef{"body", body}, OutputDef{"faces", coll}};
  place.fn = corridor_place;
  OpDef clearance;
  clearance.name = "corridor.clearance";
  clearance.inputs = {in("points", coll), in("corridor", corridor), in("farthest", kFloat, number(50))};
  clearance.outputs = {OutputDef{"values", column}};
  clearance.fn = corridor_clearance;
  OpDef keep_clear;
  keep_clear.name = "corridor.keep_clear";
  keep_clear.inputs = {in("corridor", corridor), in("places", coll), in("widths", column), in("depths", column),
                       in("distance", kFloat, number(0))};
  keep_clear.outputs = {OutputDef{"corridor", corridor}};
  keep_clear.fn = corridor_keep_clear;
  OpDef join;
  join.name = "road.mouth";
  join.inputs = {in("lanes", lanes),
                 in("road", curve),
                 in("drive", curve),
                 in("width", kFloat, number(5)),
                 in("radius", kFloat, number(4)),
                 in("radius_after", kFloat, number(0)),
                 in("depth", kFloat, number(3)),
                 in("apron_length", kFloat, number(5)),
                 in("lane", kString, text(""))};
  join.outputs = {OutputDef{"lanes", lanes}, OutputDef{"mouth", mouth}, OutputDef{"line", curve},
                  OutputDef{"drive", curve}};
  join.fn = road_mouth;
  OpDef level;
  level.name = "terrain.level_mouth";
  level.inputs = {in("terrain", terrain), in("mouth", mouth), in("drive", curve), in("below", kFloat, number(0.15))};
  level.outputs = {OutputDef{"terrain", terrain}};
  level.fn = terrain_level_mouth;
  OpDef apron;
  apron.name = "corridor.apron";
  apron.inputs = {in("corridor", corridor), in("mouth", mouth), in("drive", curve),
                  in("thickness", kFloat, number(0.4)), in("material", kString, text("asphalt"))};
  apron.outputs = {OutputDef{"shape", shape}};
  apron.fn = corridor_apron;
  for (OpDef *op : {&lane, &fit, &place, &clearance, &keep_clear, &join, &level, &apron}) {
    op->tier = OpTier::Exact;
    if (table.add_op(std::move(*op), why) < 0) {
      return false;
    }
  }
  return add_bridge_ops(table, why);
}

} // namespace ubertopo::road
