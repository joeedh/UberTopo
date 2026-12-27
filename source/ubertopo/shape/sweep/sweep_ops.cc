/* section.make, and the table. */

#include "ubertopo/shape/sweep/sweep_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/body/body.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/path/path.h"
#include "ubertopo/shape/profile/section.h"

namespace ubertopo::shape {

using namespace proc;

static void section_make(OpCall &call)
{
  constexpr int kBefore = 0, kClosed = 1;             /* the inputs */
  constexpr int kKey = 0, kX = 1, kY = 2, kClass = 3; /* the fields of a corner */
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List &list = *records.list;
  Vector<SectionCorner> corners;
  for (int i = 0; i < list.size(); i++) {
    corners.append(SectionCorner{list.text(i, kKey), call.make_id(records.names[i]), list.number(i, kX),
                                 list.number(i, kY), list.text(i, kClass)});
  }
  string why;
  ObjectPtr made = make_section(std::move(corners), call.input(kClosed).value().b, why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* ---- The table ---- */

static TypeId add_corner_type(OpTable &table, string &why)
{
  ListDef def;
  def.name = kSectionCornerType;
  def.key = "key";
  def.fields.append(FieldDef{"key", kString, Value()});
  def.fields.append(FieldDef{"x", kFloat, Value()});
  def.fields.append(FieldDef{"y", kFloat, Value()});
  def.fields.append(FieldDef{"class", kString, Value()});
  return table.add_list(std::move(def), why);
}

bool add_sweep_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), names = table.find_type(kColumnNameType);
  const TypeId curve = table.find_type(kCurveType), shape = table.find_type(kShapeType);
  const TypeId body = table.find_type(kBodyType);
  if (coll == kNoType || names == kNoType || curve == kNoType || shape == kNoType || body == kNoType) {
    why = "sweep and the ops with it need the types coll, column_name, curve, shape and body in the table first";
    return false;
  }
  TypeDef type;
  type.name = kSectionType;
  type.fns = section_fns();
  const TypeId section = table.add_type(std::move(type), why);
  const TypeId corner = section < 0 ? kNoType : add_corner_type(table, why);
  if (corner < 0) {
    return false;
  }
  TypeDef planes;
  planes.name = kMirrorPlaneType;
  planes.kind = TypeKind::Enum;
  planes.items = Vector<string>{"yz", "zx", "xy"}; /* by the axis across */
  const TypeId plane = table.add_type(std::move(planes), why);
  if (plane < 0) {
    return false;
  }
  const auto add = [&](const char *name, Vector<InputDef> inputs, OutputDef output, Vector<ParamDef> params, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs.append(std::move(output));
    op.params = std::move(params);
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  Value closed, no_name, twelve;
  closed.type = kBool;
  closed.b = true;
  no_name.type = kString;
  twelve.type = kInt;
  twelve.i = 12;
  return add("section.make", {InputDef{"before", corner, true, Value()}, InputDef{"closed", kBool, false, closed}},
             OutputDef{"section", section}, {ParamDef{"corners", corner, false, Value()}}, section_make) &&
         add("sweep",
             {InputDef{"section", section, false, Value()}, InputDef{"curve", curve, false, Value()},
              InputDef{"material", kString, false, no_name}},
             OutputDef{"shape", shape}, {}, sweep) &&
         add("revolve",
             {InputDef{"section", section, false, Value()}, InputDef{"segments", kInt, false, twelve},
              InputDef{"material", kString, false, no_name}},
             OutputDef{"shape", shape}, {}, revolve) &&
         add("shape.mirror", {InputDef{"shape", shape, false, Value()}}, OutputDef{"shape", shape},
             {ParamDef{"plane", plane, false, Value()}}, shape_mirror) &&
         add("body.set_columns", {InputDef{"body", body, false, Value()}, InputDef{"faces", coll, false, Value()}},
             OutputDef{"body", body}, {ParamDef{"columns", names, false, Value()}}, body_set_columns) &&
         table.add_switch(section, why) >= 0;
}

} // namespace ubertopo::shape
