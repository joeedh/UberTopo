/* The table, and what the ops share. */

#include "ubertopo/gen/water/water_ops.h"

#include "ubertopo/gen/road/lanes.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/path/path.h"

#include <cmath>

namespace ubertopo::water {

using namespace proc;
using terrain::kSteps;
using terrain::Terrain;

bool check_size(OpCall &call, int input, const Terrain &terrain)
{
  if (int64_t(terrain.rows()) * terrain.columns() <= kMostSamples) {
    return true;
  }
  string message = op_says(call) + "the terrain has ";
  append_int(message, int64_t(terrain.rows()) * terrain.columns());
  append(message, " samples, and one with water can have at most ");
  append_int(message, kMostSamples);
  call.fail(std::move(message), input);
  return false;
}

void append_source(string &out, const Water &water, int source)
{
  const WaterSource &it = water.sources()[source - 1];
  append(out, it.kind == WaterKind::River ? "the river " : "the lake ");
  if (it.key.size() > 0) {
    append_excerpt(out, view(it.key));
    return;
  }
  append(out, "with the id ");
  append_hash(out, it.id);
}

bool check_ground(OpCall &call, int input, const Terrain &terrain)
{
  const Water &water = call.object<Water>(input);
  if (water.ground() == ground_hash(terrain)) {
    return true;
  }
  const int count = int(water.sources().size());
  const bool river = count > 0 && water.sources()[count - 1].kind == WaterKind::River;
  string message = op_says(call) + "the water was made for another terrain. Its shore would be wrong on this one, so "
                                   "every op on the water needs the terrain that ";
  append(message, river ? "water.river got" : "water.lake got");
  call.fail(std::move(message), input);
  return false;
}

bool check_on_samples(OpCall &call, int input, const Terrain &terrain, double x, double y, const string &name)
{
  const curves::Heightfield &field = terrain.field();
  /* the origin is in the middle of the samples; the products are exact */
  if (std::fabs(x * kSteps) <= -field.x0 && std::fabs(y * kSteps) <= -field.y0) {
    return true;
  }
  string message = op_says(call) + name + " is at x ";
  append_float(message, x);
  append(message, " and y ");
  append_float(message, y);
  append(message, " m, outside the samples of the terrain, which go to ");
  append_float(message, -field.x0 / kSteps);
  append(message, " and ");
  append_float(message, -field.y0 / kSteps);
  append(message, " m on both sides of the middle");
  call.fail(std::move(message), input);
  return false;
}

bool add_water_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const TypeId terrain = table.find_type(terrain::kTerrainType);
  const TypeId body = table.find_type(shape::kBodyType), curve = table.find_type(shape::kCurveType);
  const TypeId lanes = table.find_type(road::kLanesType);
  if (coll == kNoType || column == kNoType || terrain == kNoType || body == kNoType || curve == kNoType ||
      lanes == kNoType)
  {
    why = "the ops on water need the types coll, column, curve, body, terrain and lanes in the table first";
    return false;
  }
  TypeDef type;
  type.name = kWaterType;
  type.fns = water_fns();
  const TypeId water = table.add_type(std::move(type), why);
  if (water < 0) {
    return false;
  }
  const auto in = [](const char *name, TypeId of) { return InputDef{name, of, false, Value()}; };
  Value closed;
  closed.type = kBool;
  closed.b = true;
  Value farthest;
  farthest.type = kFloat;
  farthest.f[0] = 50;
  Value steps;
  steps.type = kInt;
  steps.i = kFine;
  Value material;
  material.type = kString;
  material.s = "water";
  OpDef lake;
  lake.name = "water.lake";
  lake.inputs = {in("terrain", terrain), InputDef{"before", water, true, Value()}, in("places", coll),
                 in("levels", column), InputDef{"closed", kBool, false, closed}};
  lake.outputs = {OutputDef{"water", water}, OutputDef{"areas", column}, OutputDef{"volumes", column},
                  OutputDef{"deepest", column}};
  lake.fn = water_lake;
  lake.tier = OpTier::Exact;
  Value reach;
  reach.type = kFloat;
  reach.f[0] = 30;
  OpDef river;
  river.name = "water.river";
  river.inputs = {in("terrain", terrain), InputDef{"before", water, true, Value()}, in("curve", curve),
                  InputDef{"reach", kFloat, false, reach}};
  river.outputs = {OutputDef{"water", water}, OutputDef{"widest", kFloat}};
  river.fn = water_river;
  river.tier = OpTier::Exact;
  OpDef at;
  at.name = "water.at";
  at.inputs = {in("water", water), in("terrain", terrain), in("at", coll),
               InputDef{"farthest", kFloat, false, farthest}};
  at.outputs = {OutputDef{"depth", column}, OutputDef{"distance", column}, OutputDef{"surface", column}};
  at.fn = water_at;
  at.tier = OpTier::Exact;
  OpDef cover;
  cover.name = "water.cover";
  cover.inputs = {in("terrain", terrain), in("water", water)};
  cover.outputs = {OutputDef{"terrain", terrain}};
  cover.fn = water_cover;
  cover.tier = OpTier::Exact;
  OpDef made;
  made.name = "water.body";
  made.inputs = {in("terrain", terrain), in("water", water), InputDef{"steps", kInt, false, steps},
                 InputDef{"material", kString, false, material}};
  made.outputs = {OutputDef{"body", body}};
  made.fn = water_body;
  made.tier = OpTier::Exact;
  const auto number = [](const char *name, double value) {
    Value v;
    v.type = kFloat;
    v.f[0] = value;
    return InputDef{name, kFloat, false, v};
  };
  OpDef channel;
  channel.name = "terrain.channel";
  channel.inputs = {in("terrain", terrain), in("curve", curve), number("width", 8), number("depth", 1),
                    number("slope", 0.5)};
  channel.outputs = {OutputDef{"terrain", terrain}, OutputDef{"deepest_cut", kFloat}};
  channel.fn = terrain_channel;
  channel.tier = OpTier::Exact;
  OpDef crossings;
  crossings.name = "water.crossings";
  crossings.inputs = {in("terrain", terrain), in("water", water),  in("curve", curve),
                      in("lanes", lanes),     number("room", 2),   number("margin", 3),
                      number("ramp", 60),     number("cut", 1.5),  number("fill", 2),
                      number("verge", 1),     number("limit", 40)};
  crossings.outputs = {OutputDef{"items", coll}};
  crossings.fn = water_crossings;
  crossings.tier = OpTier::Exact;
  return table.add_op(std::move(lake), why) >= 0 && table.add_op(std::move(river), why) >= 0 &&
         table.add_op(std::move(at), why) >= 0 && table.add_op(std::move(cover), why) >= 0 &&
         table.add_op(std::move(made), why) >= 0 && table.add_op(std::move(channel), why) >= 0 &&
         table.add_op(std::move(crossings), why) >= 0;
}

} // namespace ubertopo::water
