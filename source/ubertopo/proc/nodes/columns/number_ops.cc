#include "ubertopo/proc/nodes/columns/number_ops.h"

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::proc {

bool add_number_ops(OpTable &table, string &why)
{
  const struct {
    const char *name;
    OpFn fn;
  } ops[] = {
      {"math.add", [](OpCall &c) { c.give_number(0, c.number(0) + c.number(1)); }},
      {"math.sub", [](OpCall &c) { c.give_number(0, c.number(0) - c.number(1)); }},
      {"math.mul", [](OpCall &c) { c.give_number(0, c.number(0) * c.number(1)); }},
      {"math.div", [](OpCall &c) { c.give_number(0, c.number(0) / c.number(1)); }},
  };
  for (const auto &op : ops) {
    OpDef def;
    def.name = op.name;
    def.inputs.append(InputDef{"a", kFloat, false, Value()});
    def.inputs.append(InputDef{"b", kFloat, false, Value()});
    def.outputs.append(OutputDef{"value", kFloat});
    def.fn = op.fn;
    def.tier = OpTier::Exact; /* one operation on doubles each */
    if (table.add_op(std::move(def), why) < 0) {
      return false;
    }
  }
  return true;
}

} // namespace ubertopo::proc
