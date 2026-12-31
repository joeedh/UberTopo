/* The table, and what the ops share. */

#include "ubertopo/gen/water/water_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/body/body.h"

#include <cmath>

namespace ubertopo::water {

using namespace proc;
using terrain::kSteps;
using terrain::Terrain;

bool check_ground(OpCall &call, int input, const Terrain &terrain)
{
  if (call.object<Water>(input).ground() == ground_hash(terrain)) {
    return true;
  }
  call.fail(op_says(call) + "the water was made for another terrain. Its shore would be wrong on this one, so every op "
                            "on the water needs the terrain that water.lake got",
            input);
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
  const TypeId body = table.find_type(shape::kBodyType);
  if (coll == kNoType || column == kNoType || terrain == kNoType || body == kNoType) {
    why = "the ops on water need the types coll, column, body and terrain in the table first";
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
  OpDef at;
  at.name = "water.at";
  at.inputs = {in("water", water), in("terrain", terrain), in("at", coll),
               InputDef{"farthest", kFloat, false, farthest}};
  at.outputs = {OutputDef{"depth", column}, OutputDef{"distance", column}, OutputDef{"surface", column}};
  at.fn = water_at;
  at.tier = OpTier::Exact;
  OpDef made;
  made.name = "water.body";
  made.inputs = {in("terrain", terrain), in("water", water), InputDef{"steps", kInt, false, steps},
                 InputDef{"material", kString, false, material}};
  made.outputs = {OutputDef{"body", body}};
  made.fn = water_body;
  made.tier = OpTier::Exact;
  return table.add_op(std::move(lake), why) >= 0 && table.add_op(std::move(at), why) >= 0 &&
         table.add_op(std::move(made), why) >= 0;
}

} // namespace ubertopo::water
