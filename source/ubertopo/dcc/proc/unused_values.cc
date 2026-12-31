/* The values that a node keeps and its op doesn't use. They are from another version of the op, such as the one that a
 * plugin had before it was loaded again. */

#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/dcc/proc/read_definition.h"

namespace ubertopo::dcc::detail {

namespace cd = coredcc;
using proc::string;
using proc::Vector;
using proc::view;

namespace {

/* ` (2.5)`, or nothing for a long one. */
string shown(const cd::PropValue &v)
{
  const string text = v.toString().c_str();
  return text.size() > 60 ? string() : string(" (") + text + ")";
}

const proc::InputDef *input_of(const proc::OpDef &op, std::string_view name)
{
  for (const proc::InputDef &in : op.inputs) {
    if (view(in.name) == name) {
      return &in;
    }
  }
  return nullptr;
}

const proc::ParamDef *param_of(const proc::OpDef &op, std::string_view name)
{
  for (const proc::ParamDef &p : op.params) {
    if (view(p.name) == name) {
      return &p;
    }
  }
  return nullptr;
}

/* Why the value at an input isn't used; empty if it is, or if nothing is missing without it. */
string unused_literal(const cd::GraphTopology &topology, const cd::GraphTopology::Node &n, const cd::NodeValue &v,
                      const proc::OpDef &op, const proc::OpTable &table)
{
  const std::string_view name = view(v.name);
  const proc::InputDef *in = input_of(op, name);
  if (!in) {
    return param_of(op, name) ? "it is a parameter now" : "the node has no such input";
  }
  for (int i = 0; i < n.inCount; i++) {
    const cd::GraphTopology::Input &socket = topology.inputs[n.inBegin + i];
    if (view(socket.key) == name && socket.type && socket.fromNode < 0 && !n.node->storedLiteral(name, *socket.type)) {
      return string("the input has the type ") + table.type(in->type)->name + " now";
    }
  }
  return string();
}

} // namespace

Vector<Note> unused_values(const cd::GraphTopology &topology, const proc::OpTable &table)
{
  const std::string_view prefix = kProcPrefix;
  Vector<Note> out;
  for (const cd::GraphTopology::Node &n : topology.nodes) {
    const cd::GraphNode &node = *n.node;
    const std::string_view type = view(node.typeName());
    if (!n.type || n.role != cd::NodeRole::Kernel || !type.starts_with(prefix)) {
      continue;
    }
    const proc::OpDef *op = table.op(table.find_op(type.substr(prefix.size())));
    if (!op) {
      continue; /* a script */
    }
    const auto note = [&](const char *what, const string &name, const string &value, const string &why) {
      out.append(Note{n.id.value, string("the ") + what + " " + name + value + " is ignored: " + why});
    };
    for (const cd::NodeValue &v : node.literals()) {
      const string why = v.off ? string() : unused_literal(topology, n, v, *op, table);
      if (why.size() > 0) {
        note("value of input", v.name, shown(v.value), why);
      }
    }
    const auto no_param = [&](const string &name) -> string {
      return input_of(*op, view(name)) ? "it is an input now" : "the node has no such parameter";
    };
    for (const cd::NodeValue &v : node.params()) {
      const proc::ParamDef *p = param_of(*op, view(v.name));
      if (v.value.isUndefined()) {
        continue;
      }
      if (!p) {
        note("value of parameter", v.name, shown(v.value), no_param(v.name));
      }
      /* of a grid, that is an error (bridge.cc) */
      else if (table.type(p->type)->kind == proc::TypeKind::Snapshot) {
        note("value of parameter", v.name, shown(v.value), "the parameter names a block now");
      }
    }
    for (const cd::NodeBlockRef &ref : node.blockRefs()) {
      if (!param_of(*op, view(ref.name)) && !node.blockTarget(view(ref.name)).isNull()) {
        note("block of parameter", ref.name, string(), no_param(ref.name));
      }
    }
  }
  return out;
}

} // namespace ubertopo::dcc::detail
