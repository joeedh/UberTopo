/* curve.polyline, and the table. */

#include "ubertopo/shape/path/path_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::shape {

using namespace proc;

static void curve_polyline(OpCall &call)
{
  constexpr int kBefore = 0, kClosed = 1;         /* the inputs */
  constexpr int kKey = 0, kX = 1, kY = 2, kZ = 3; /* the fields of a point */
  const Records records = call.records(0, kBefore);
  if (!records) {
    return;
  }
  const List &list = *records.list;
  Vector<Waypoint> points;
  for (int i = 0; i < list.size(); i++) {
    points.append(Waypoint{list.text(i, kKey), call.make_id(records.names[i]), list.number(i, kX), list.number(i, kY),
                           list.number(i, kZ)});
  }
  string why;
  ObjectPtr made = make_path(std::move(points), call.input(kClosed).value().b, why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

/* ---- The table ---- */

static TypeId add_waypoint_type(OpTable &table, string &why)
{
  ListDef def;
  def.name = kWaypointType;
  def.key = "key";
  def.fields.append(FieldDef{"key", kString, Value()});
  for (const char *name : {"x", "y", "z"}) {
    def.fields.append(FieldDef{name, kFloat, Value()});
  }
  return table.add_list(std::move(def), why);
}

bool add_path_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType || table.find_type(kFrameType) == kNoType) {
    why = "the ops on paths need the types coll and frame in the table first";
    return false;
  }
  TypeDef type;
  type.name = kCurveType;
  type.fns = path_fns();
  const TypeId curve = table.add_type(std::move(type), why);
  const TypeId waypoint = curve < 0 ? kNoType : add_waypoint_type(table, why);
  if (waypoint < 0) {
    return false;
  }
  TypeDef spreads;
  spreads.name = kSpreadType;
  spreads.kind = TypeKind::Enum;
  spreads.items = Vector<string>{"exact", "even"}; /* Spread */
  const TypeId spread = table.add_type(std::move(spreads), why);
  if (spread < 0) {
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
  Value open;
  open.type = kBool;
  const auto metres = [](double number) {
    Value out;
    out.type = kFloat;
    out.f[0] = number;
    return out;
  };
  return add("curve.polyline", {InputDef{"before", waypoint, true, Value()}, InputDef{"closed", kBool, false, open}},
             OutputDef{"curve", curve}, {ParamDef{"points", waypoint, false, Value()}}, curve_polyline) &&
         add("curve.stations",
             {InputDef{"curve", curve, false, Value()}, InputDef{"spacing", kFloat, false, metres(10)},
              InputDef{"anchor", kFloat, false, metres(0)}},
             OutputDef{"items", coll}, {ParamDef{"spread", spread, false, Value()}}, curve_stations) &&
         add("curve.chords",
             {InputDef{"curve", curve, false, Value()}, InputDef{"deviation", kFloat, false, metres(0.02)},
              InputDef{"angle", kFloat, false, metres(5)}, InputDef{"from", kFloat, false, metres(0)},
              InputDef{"to", kFloat, false, metres(0)}},
             OutputDef{"curve", curve}, {}, curve_chords) &&
         table.add_switch(curve, why) >= 0 && add_alignment_ops(table, why);
}

} // namespace ubertopo::shape
