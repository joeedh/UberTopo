#pragma once

/* Makes coredcc graphs from a graph text of proc/ and its values, with the text's node and socket ids.
 * So a test can write a document as text, and the fence (tests/data/proc) can come from a document. */

#include "proc_spike_dcc.h"

namespace {

/* The nodes of a graph's own inputs and outputs, which the text doesn't have. If it has these ids, others are used. */
constexpr int64_t kInputNode = 900, kOutputNode = 901;

inline cd::PropValue prop_of(const proc::Value &v, const proc::OpTable &table)
{
  using Kind = proc::TypeKind;
  switch (table.type(v.type)->kind) {
  case Kind::Bool:
    return cd::PropValue::ofBool(v.b);
  case Kind::Int:
    return cd::PropValue::ofInt(v.i);
  case Kind::Float:
    return cd::PropValue::ofFloat(v.f[0]);
  case Kind::Vec2:
    return cd::PropValue::ofVec2(v.f[0], v.f[1]);
  case Kind::Vec3:
    return cd::PropValue::ofVec3(v.f[0], v.f[1], v.f[2]);
  case Kind::Vec4:
    return cd::PropValue::ofVec4(v.f[0], v.f[1], v.f[2], v.f[3]);
  case Kind::Enum:
    return cd::PropValue::ofEnum(v.i);
  case Kind::List: {
    /* in an entry, the literal of an enum is the name of its item */
    litestl::util::Vector<cd::PropValue> rows;
    const proc::List *list = proc::as_list(v.object.get());
    for (int row = 0; list && row < list->size(); row++) {
      litestl::util::Vector<cd::PropValue::Field> entry;
      const auto &fields = list->type().fields;
      for (int i = 0; i < int(fields.size()); i++) {
        const proc::Value cell = list->value(row, i);
        entry.append({fields[i].name, fields[i].kind == Kind::Enum ?
                                          cd::PropValue::ofString(proc::view(fields[i].items[int(cell.i)])) :
                                          prop_of(cell, table)});
      }
      rows.append(cd::PropValue::ofStruct(std::move(entry)));
    }
    return cd::PropValue::ofList(std::move(rows));
  }
  default:
    return cd::PropValue::ofString(proc::view(v.s));
  }
}

struct TextGraphs {
  proc::Program program;
  proc::Layout layout;
  /* By index in `program`. */
  std::vector<Graph> graphs;
  /* The output node of each. */
  std::vector<int64_t> out_nodes;

  const Graph &root() const
  {
    return graphs[size_t(program.root)];
  }
  /* "d3" */
  const Graph &at(const char *label) const
  {
    for (size_t i = 0; i < graphs.size(); i++) {
      if (proc::view(program.defs[i].label) == label) {
        return graphs[i];
      }
    }
    UT_CHECK(false);
    return graphs[0];
  }
};

/* @p id, or the next even or odd one that the text doesn't use: nodes and interface sockets share their ids. */
inline int64_t free_id(const proc::Definition &def, int64_t id)
{
  while (proc::find_node(def, id) || proc::find_socket(def.ins, id) || proc::find_socket(def.outs, id)) {
    id += 2;
  }
  return id;
}

/* A block for each definition, named as in the text. An input that is `value` gets its type's zero as a
 * literal. */
inline TextGraphs graphs_from_text(Doc &d, const std::string &text)
{
  TextGraphs t;
  proc::Error error;
  if (!proc::read_graph(text, d.table, proc::Limits(), t.program, t.layout, error)) {
    fprintf(stderr, "%s\n%s\n", error.describe().c_str(), text.c_str());
    UT_CHECK(false);
    exit(1);
  }
  t.graphs.resize(t.program.defs.size());
  t.out_nodes.resize(t.program.defs.size());
  auto socket_name = [&](proc::TypeId type) { return str(dcc::proc_socket_name(*d.table.type(type))); };
  for (int at : t.layout.order) {
    const proc::Definition &def = t.program.defs[at];
    const Graph g = t.graphs[size_t(at)] = d.make(def.label.c_str());
    for (const proc::InterfaceSocket &s : def.ins) {
      UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Input, proc::view(s.name), socket_name(s.type), -1, s.id).status()));
    }
    for (const proc::InterfaceSocket &s : def.outs) {
      UT_CHECK(ok(g.def->addInterface(cd::SocketSide::Output, proc::view(s.name), socket_name(s.type), -1, s.id).status()));
    }
    if (def.is_script) {
      UT_CHECK(ok(g.def->insertNode(node_state(10, dcc::kProcScript))) &&
               ok(g.def->setParam(cd::NodeId{10}, dcc::kProcScriptText, cd::PropValue::ofString(proc::view(def.script)))));
      continue;
    }
    const int64_t ins = free_id(def, kInputNode), outs = free_id(def, kOutputNode);
    t.out_nodes[size_t(at)] = outs;
    UT_CHECK(ok(g.def->insertNode(node_state(ins, cd::kGraphInputType))) &&
             ok(g.def->insertNode(node_state(outs, cd::kGraphOutputType))));
    for (const proc::Node &n : def.nodes) {
      const cd::NodeId id{n.id};
      if (n.group >= 0) {
        UT_CHECK(ok(g.def->insertNode(node_state(n.id, cd::kGraphGroupType))) &&
                 ok(g.def->setGroup(id, t.graphs[size_t(n.group)].id)));
        continue;
      }
      const proc::OpDef &op = *d.table.op(n.op);
      cd::NodeState s = node_state(n.id, (std::string(dcc::kProcPrefix) + op.name.c_str()).c_str());
      s.typeVersion = op.version;
      UT_CHECK(ok(g.def->insertNode(s)));
      for (const proc::Param &p : n.params) {
        UT_CHECK(ok(g.def->setParam(id, proc::view(op.params[p.index].name), prop_of(p.value, d.table))));
      }
    }
    auto feed = [&](const proc::Source &s, int64_t node, const std::string &input, proc::TypeId type) {
      if (s.kind == proc::Source::Kind::Value) {
        proc::Value zero;
        zero.type = type;
        UT_CHECK(ok(g.def->setLiteral(cd::NodeId{node}, input, prop_of(zero, d.table))));
      }
      else if (s.kind == proc::Source::Kind::In) {
        UT_CHECK(ok(g.def->link({cd::NodeId{ins}, key(s.id)}, {cd::NodeId{node}, input}).status()));
      }
      else if (s.kind == proc::Source::Kind::Node) {
        const proc::Node &from = *proc::find_node(def, s.id);
        const std::string out = from.group >= 0 ? key(s.output) : str(d.table.op(from.op)->outputs[int(s.output)].name);
        UT_CHECK(ok(g.def->link({cd::NodeId{s.id}, out}, {cd::NodeId{node}, input}).status()));
      }
    };
    for (const proc::Node &n : def.nodes) {
      for (const proc::Input &in : n.inputs) {
        if (n.group >= 0) {
          feed(in.source, n.id, key(in.key), proc::find_socket(t.program.defs[n.group].ins, in.key)->type);
        }
        else {
          const proc::InputDef &input = d.table.op(n.op)->inputs[int(in.key)];
          feed(in.source, n.id, str(input.name), input.type);
        }
      }
    }
    for (const proc::Input &r : def.results) {
      feed(r.source, outs, key(r.key), proc::find_socket(def.outs, r.key)->type);
    }
  }
  d.lib.setFlag(t.root().h, cd::BlockFlags::Root, true);
  return t;
}

/* Sets what a values text says. Every snapshot parameter gets the block @p path, and every grid the block of heights
 * that @p heights points to: a text can have only the name of a grid. */
inline void set_values(Doc &d, const TextGraphs &t, const std::string &text, proc::Hash128 graph, cd::BlockId path,
                       const cd::PropValue &heights = {})
{
  proc::RunValues values;
  proc::Error error;
  if (!proc::read_values(text, t.program, d.table, t.layout, graph, proc::Limits(), values, error)) {
    fprintf(stderr, "%s\n", error.describe().c_str());
    UT_CHECK(false);
    exit(1);
  }
  using Kind = proc::ValueSlot::Kind;
  for (int at : t.layout.order) {
    proc::Vector<proc::ValueSlot> slots;
    proc::value_slots(t.program, d.table, at, slots);
    cd::GraphDef &def = *t.graphs[size_t(at)].def;
    for (size_t i = 0; i < slots.size(); i++) {
      const proc::ValueSlot &s = slots[i];
      const proc::Value &v = values.defs[at][i];
      const proc::TypeKind kind = d.table.type(s.type)->kind;
      const cd::PropValue value = kind == proc::TypeKind::Grid     ? heights :
                                  kind == proc::TypeKind::Snapshot ? SpikeDoc::path_pointer(path) :
                                                                     prop_of(v, d.table);
      if (s.kind == Kind::Result) {
        UT_CHECK(ok(def.setLiteral(cd::NodeId{t.out_nodes[size_t(at)]}, key(s.key), value)));
        continue;
      }
      const proc::Node &n = t.program.defs[at].nodes[s.at];
      const proc::OpDef *op = d.table.op(n.op);
      if (s.kind == Kind::Param) {
        UT_CHECK(ok(def.setParam(cd::NodeId{n.id}, proc::view(op->params[int(s.key)].name), value)));
      }
      else {
        UT_CHECK(ok(def.setLiteral(cd::NodeId{n.id}, op ? str(op->inputs[int(s.key)].name) : key(s.key), value)));
      }
    }
  }
  const proc::Definition &root = t.program.defs[t.program.root];
  for (size_t i = 0; i < root.ins.size(); i++) {
    if (!values.inputs[i].is_none()) {
      UT_CHECK(ok(t.root().def->setInterfaceDefault(root.ins[i].id, prop_of(values.inputs[i], d.table))));
    }
  }
}

} // namespace
