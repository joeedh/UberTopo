/* The types and ops of shapes and bodies, for the table. */

#include "ubertopo/shape/faces/shape_ops.h"

#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/profile/profile.h"

namespace ubertopo::shape {

using namespace proc;

static Value number_value(double v)
{
  Value out;
  out.type = kFloat;
  out.f[0] = v;
  return out;
}

static TypeId add_enum(OpTable &table, const char *name, Vector<string> items, string &why)
{
  TypeDef type;
  type.name = name;
  type.kind = TypeKind::Enum;
  type.items = std::move(items);
  return table.add_type(std::move(type), why);
}

bool add_shape_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), profile = table.find_type(kProfileType);
  if (coll == kNoType || profile == kNoType || table.find_type(kProtoType) == kNoType) {
    why = "the ops on shapes need the types coll, profile and proto in the table first";
    return false;
  }
  const auto add_type = [&](const char *name, TypeFns fns) {
    TypeDef type;
    type.name = name;
    type.fns = fns;
    return table.add_type(std::move(type), why);
  };
  const TypeId shape = add_type(kShapeType, shape_fns());
  const TypeId body = shape < 0 ? kNoType : add_type(kBodyType, body_fns());
  const TypeId occupancy = body < 0 ? kNoType : add_enum(table, "occupancy", {"empty", "solid", "unknown"}, why);
  const TypeId check = occupancy < 0 ? kNoType : add_enum(table, kBodyCheckType, {"quick", "full"}, why);
  const TypeId roof = check < 0 ? kNoType : add_enum(table, "roof_kind", {"gable", "hip", "shed"}, why);
  if (roof < 0) {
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
  Value empty, gable; /* the first items */
  empty.type = occupancy;
  gable.type = roof;
  return add("extrude",
             {InputDef{"profile", profile, false, Value()}, InputDef{"storeys", coll, false, Value()},
              InputDef{"base", kFloat, false, number_value(0)}, InputDef{"parapet", kFloat, false, number_value(0)}},
             {{"shape", shape}}, {}, extrude) &&
         add("shape.faces", {InputDef{"shape", shape, false, Value()}}, {{"faces", coll}}, {}, shape_faces) &&
         add("shape.set_faces", {InputDef{"shape", shape, false, Value()}, InputDef{"faces", coll, false, Value()}},
             {{"shape", shape}}, {}, shape_set_faces) &&
         add("shape.empty", {}, {{"shape", shape}}, {}, shape_empty) &&
         add("face.openings",
             {InputDef{"shape", shape, false, Value()}, InputDef{"openings", coll, false, Value()},
              InputDef{"depth", kFloat, false, number_value(0.15)}},
             {{"shape", shape}}, {}, face_openings) &&
         add("roof.pitched",
             {InputDef{"shape", shape, false, Value()}, InputDef{"kind", roof, false, gable},
              InputDef{"pitch", kFloat, false, number_value(0.75)}},
             {{"shape", shape}}, {}, roof_pitched) &&
         add("body.finish", {InputDef{"shape", shape, false, Value()}, InputDef{"inside", occupancy, false, empty}},
             {{"body", body}, {"bent", kInt}}, {ParamDef{"check", check, false, Value()}}, body_finish) &&
         table.add_switch(shape, why) >= 0 && table.add_switch(body, why) >= 0 && add_prototypes(table, body, why) >= 0;
}

} // namespace ubertopo::shape
