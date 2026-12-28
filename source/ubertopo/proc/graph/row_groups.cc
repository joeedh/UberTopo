#include "ubertopo/proc/graph/row_groups.h"

#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/proc/nodes/row/row.h"

namespace ubertopo::proc {

RowTypes::RowTypes(const OpTable &table)
    : row(table.find_type(kRowType)), coll(table.find_type(kCollType)), column(table.find_type(kColumnType)),
      proto(table.find_type(kProtoType)), frame(table.find_type(kFrameType))
{
}

/* What the definition says that a source gives. */
static TypeId type_of(const Program &program, const OpTable &table, const Definition &def, const Source &source)
{
  if (source.kind == Source::Kind::In) {
    const InterfaceSocket *in = find_socket(def.ins, source.id);
    return in ? in->type : kNoType;
  }
  const Node *from = source.kind == Source::Kind::Node ? find_node(def, source.id) : nullptr;
  if (from && from->group >= 0) {
    const InterfaceSocket *out = find_socket(program.defs[from->group].outs, source.output);
    return out ? out->type : kNoType;
  }
  const OpDef *op = from ? table.op(from->op) : nullptr;
  const bool known = op && source.output >= 0 && uint64_t(source.output) < op->outputs.size();
  return known ? op->outputs[int(source.output)].type : kNoType;
}

int table_input(const Program &program, const OpTable &table, const RowTypes &types, const Definition &def,
                const Node &node)
{
  if (node.group < 0 || types.row == kNoType || types.coll == kNoType || types.column == kNoType) {
    return -1;
  }
  const Vector<InterfaceSocket, 1> &ins = program.defs[node.group].ins;
  for (size_t i = 0; i < ins.size(); i++) {
    if (ins[i].type != types.row) {
      continue;
    }
    for (const Input &in : node.inputs) {
      if (in.key == ins[i].id) {
        return type_of(program, table, def, in.source) == types.coll ? int(i) : -1;
      }
    }
    return -1;
  }
  return -1;
}

} // namespace ubertopo::proc
