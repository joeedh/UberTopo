#include "ubertopo/gen/road/bridge/bridge_ops.h"

#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::road {

using namespace proc;

bool add_bridge_ops(OpTable &table, string &why)
{
  const TypeId corridor = table.find_type(kCorridorType), side = table.find_type(kSideType);
  const TypeId terrain = table.find_type(terrain::kTerrainType), curve = table.find_type(shape::kCurveType);
  const TypeId shape = table.find_type(shape::kShapeType), coll = table.find_type(kCollType);
  const TypeId column = table.find_type(kColumnType);
  const auto required = [](const char *name, TypeId of) { return InputDef{name, of, false, Value()}; };
  const auto number = [](const char *name, double v) {
    Value value;
    value.type = kFloat;
    value.f[0] = v;
    return InputDef{name, kFloat, false, std::move(value)};
  };
  const auto text = [](const char *name, const char *v) {
    Value value;
    value.type = kString;
    value.s = v;
    return InputDef{name, kString, false, std::move(value)};
  };
  OpDef deck;
  deck.name = "corridor.deck";
  deck.inputs = {required("corridor", corridor), number("thickness", 0.8),       number("edge_width", 0.4),
                 number("edge_height", 0.3),     text("material", "concrete"), text("gap", "")};
  deck.outputs = {OutputDef{"shape", shape}};
  deck.fn = corridor_deck;
  OpDef supports;
  supports.name = "corridor.supports";
  supports.inputs = {required("corridor", corridor), required("terrain", terrain), number("most_span", 20),
                     number("thickness", 0.8),       number("pier_length", 1),     number("below", 0.3),
                     text("gap", "")};
  supports.outputs = {OutputDef{"items", coll}};
  supports.fn = corridor_supports;
  OpDef edge;
  edge.name = "corridor.edge";
  edge.inputs = {required("corridor", corridor), required("gap", kString), number("beside", 0.2),
                 number("height", 0.3)};
  edge.params = {ParamDef{"side", side, false, Value()}};
  edge.outputs = {OutputDef{"curve", curve}};
  edge.fn = corridor_edge;
  OpDef culvert;
  culvert.name = "corridor.culvert";
  culvert.inputs = {required("corridor", corridor), required("gaps", coll),   required("roofs", column),
                    number("wall_height", 0.3),     number("most_width", 12), text("material", "concrete")};
  culvert.outputs = {OutputDef{"shape", shape}};
  culvert.fn = corridor_culvert;
  for (OpDef *op : {&deck, &supports, &edge, &culvert}) {
    op->tier = OpTier::Exact;
    if (table.add_op(std::move(*op), why) < 0) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::road
