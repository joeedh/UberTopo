#include "ubertopo/proc/nodes/columns/compare.h"

#include "ubertopo/proc/run/op_call.h"

namespace ubertopo::proc {

/* Exact: it only compares. -0 and 0 are equal, and no input is NaN. */
static void compare(OpCall &call)
{
  const double a = call.number(0), b = call.number(1);
  Value flag;
  flag.type = kBool;
  switch (Compare(call.param(0).i)) {
  case Compare::Less:
    flag.b = a < b;
    break;
  case Compare::Equal:
    flag.b = a == b;
    break;
  case Compare::Greater:
    flag.b = a > b;
    break;
  }
  call.give(0, flag);
}

bool add_compare_op(OpTable &table, string &why)
{
  TypeDef type;
  type.name = kCompareType;
  type.kind = TypeKind::Enum;
  type.items = Vector<string>{"less", "equal", "greater"};
  const TypeId id = table.add_type(std::move(type), why);
  if (id < 0) {
    return false;
  }
  OpDef op;
  op.name = "math.compare";
  op.inputs.append(InputDef{"a", kFloat, false, Value()});
  op.inputs.append(InputDef{"b", kFloat, false, Value()});
  op.outputs.append(OutputDef{"flag", kBool});
  op.params.append(ParamDef{"op", id, true, Value()});
  op.fn = compare;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
