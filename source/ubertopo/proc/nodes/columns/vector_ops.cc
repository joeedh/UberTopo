#include "ubertopo/proc/nodes/columns/column_call.h"

namespace ubertopo::proc {

/* vec.make2, vec.make3 */
static void make_vector(OpCall &call)
{
  Value v;
  v.type = call.op().outputs[0].type;
  for (int c = 0; c < int(call.op().inputs.size()); c++) {
    v.f[c] = call.number(c);
  }
  call.give(0, std::move(v));
}

static void split_vector(OpCall &call)
{
  for (int c = 0; c < 3; c++) {
    call.give_number(c, call.input(0).value().f[c]);
  }
}

bool add_vector_ops(OpTable &table, string &why)
{
  constexpr const char *kAxes[] = {"x", "y", "z"};
  for (int count : {2, 3}) {
    OpDef op;
    op.name = count == 2 ? "vec.make2" : "vec.make3";
    for (int c = 0; c < count; c++) {
      op.inputs.append(InputDef{kAxes[c], kFloat, false, Value()});
    }
    op.outputs.append(OutputDef{"value", count == 2 ? kVec2 : kVec3});
    op.fn = make_vector;
    op.tier = OpTier::Exact; /* it copies numbers, as vec.split3 does */
    if (table.add_op(std::move(op), why) < 0) {
      return false;
    }
  }
  OpDef op;
  op.name = "vec.split3";
  op.inputs.append(InputDef{"value", kVec3, false, Value()});
  for (const char *axis : kAxes) {
    op.outputs.append(OutputDef{axis, kFloat});
  }
  op.fn = split_vector;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
