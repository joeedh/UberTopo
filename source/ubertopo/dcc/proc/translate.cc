#include "ubertopo/dcc/proc/translate.h"

#include "ubertopo/dcc/proc/kind.h"

#include "coredcc/graph/provider.h"
#include "coredcc/graph/topology.h"

#include "litestl/util/map.h"

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::Source;
using proc::string;
using proc::Vector;
using proc::view;

string ProcError::describe() const
{
  string out = graph;
  if (node != 0) {
    out += '/';
    proc::append_int(out, node);
  }
  return out + ": " + message;
}

namespace {

using Code = ProcError::Code;

proc::Value value_of(const cd::PropValue &v, const proc::TypeDef &type, proc::TypeId id)
{
  proc::Value out;
  out.type = id;
  switch (type.kind) {
  case proc::TypeKind::Bool:
    out.b = v.asBool();
    break;
  case proc::TypeKind::Int:
    out.i = v.asInt();
    break;
  case proc::TypeKind::Float:
    out.f[0] = v.asFloat();
    break;
  case proc::TypeKind::String:
    out.s = v.asString();
    break;
  case proc::TypeKind::Enum:
    out.i = v.asEnum(); /* the items' values are their indices (kind.cc) */
    break;
  default:
    for (int i = 0; i < v.componentCount(); i++) {
      out.f[i] = v.component(i);
    }
  }
  return out;
}

class Translator {
public:
  Translator(const cd::Library &lib, const proc::OpTable &table, ProcGraph &out, ProcError &error)
      : lib_(lib), table_(table), out_(out), error_(error)
  {
  }

  bool run(cd::BlockHandle root, const proc::Limits &limits);

private:
  struct TypePair {
    const cd::SocketType *socket;
    proc::TypeId type;
  };
  /* An input of a group node with neither a link nor a value of its own. */
  struct Open {
    int def, node, input;
  };

  bool fail(Code code, int def, int64_t node, string message);
  bool fail(const proc::Error &e);
  int index_of(const cd::GraphDef &g);
  proc::TypeId type_of(const cd::SocketType *socket) const;
  const cd::SocketType *socket_of(proc::TypeId type) const;

  bool read(int def);
  bool check_nodes(int def, const cd::GraphTopology &topo);
  bool check_links(int def);
  bool read_interface(int def, cd::SocketSide side, Vector<proc::InterfaceSocket, 1> &out);
  Source source_of(const cd::GraphTopology &topo, const cd::GraphTopology::Input &in) const;
  void close_open_inputs();
  bool accepts_none(int def, int64_t input) const;
  void read_values();

  const cd::Library &lib_;
  const proc::OpTable &table_;
  ProcGraph &out_;
  ProcError &error_;
  Vector<TypePair> types_;
  Vector<const cd::GraphDef *> graphs_; /* of each definition */
  litestl::util::Map<cd::BlockId, int> index_;
  Vector<Open> open_;
  Vector<Vector<uint8_t, 1>> accepts_none_; /* by definition and input, as Definition::ins */
};

bool Translator::fail(Code code, int def, int64_t node, string message)
{
  error_ = ProcError();
  error_.code = code;
  if (def >= 0) {
    error_.block = out_.blocks[def];
    error_.graph = out_.program.defs[def].label;
  }
  error_.node = node;
  error_.message = std::move(message);
  return false;
}

bool Translator::fail(const proc::Error &e)
{
  fail(Code::Ir, e.def, e.node, e.message);
  error_.ir = e.code;
  return false;
}

/* A definition's index in Program::defs, a new one when it is met first. */
int Translator::index_of(const cd::GraphDef &g)
{
  if (const int *known = index_.lookup_ptr(g.self())) {
    return *known;
  }
  const int index = int(graphs_.size());
  index_.add(g.self(), index);
  graphs_.append(&g);
  out_.blocks.append(g.self());
  proc::Definition def;
  def.label = lib_.get(lib_.find(g.self()))->name();
  out_.program.defs.append(std::move(def));
  return index;
}

proc::TypeId Translator::type_of(const cd::SocketType *socket) const
{
  for (const TypePair &p : types_) {
    if (p.socket == socket) {
      return p.type;
    }
  }
  return proc::kNoType;
}
const cd::SocketType *Translator::socket_of(proc::TypeId type) const
{
  for (const TypePair &p : types_) {
    if (p.type == type) {
      return p.socket;
    }
  }
  return nullptr;
}

bool Translator::check_nodes(int d, const cd::GraphTopology &topo)
{
  for (const cd::GraphTopology::Node &n : topo.nodes) {
    const string &name = n.node->typeName();
    if (!n.type) {
      return fail(Code::UnknownType, d, n.id.value, string("the node type ") + name + " isn't registered");
    }
    if (!n.type->belongsTo(kProcKind)) {
      return fail(Code::WrongKind, d, n.id.value, string("a node of type ") + name + " can't be in a procedural graph");
    }
    if (n.role == cd::NodeRole::Group) {
      const cd::GraphDef *target = graphs_[d]->groupTarget(*n.node);
      if (!target) {
        return fail(Code::MissingGroup, d, n.id.value, "the group has no graph, or its graph is gone");
      }
      if (view(target->kind()) != kProcKind) {
        return fail(Code::WrongKind, d, n.id.value, "the group's graph isn't a procedural one");
      }
      continue;
    }
    if (n.role != cd::NodeRole::Kernel) {
      continue;
    }
    const std::string_view prefix = kProcPrefix;
    const int op = view(name).starts_with(prefix) ? table_.find_op(view(name).substr(prefix.size())) : -1;
    if (op < 0) {
      return fail(Code::UnknownType, d, n.id.value, string("the node type ") + name + " isn't in the op table");
    }
    if (n.type->version != table_.op(op)->version) {
      return fail(Code::OpVersion, d, n.id.value, string("the node type ") + name + " has another version of its op");
    }
  }
  return true;
}

/* The links are in no order here, so the error is about the one with the lowest id. */
bool Translator::check_links(int d)
{
  const cd::GraphDef &g = *graphs_[d];
  const cd::GraphLink *interior = nullptr;
  g.forEachLink([&](const cd::GraphLink &l) {
    if ((cd::isInteriorKey(view(l.fromKey)) || cd::isInteriorKey(view(l.toKey))) &&
        (!interior || l.id.value < interior->id.value))
    {
      interior = &l;
    }
  });
  if (interior) {
    return fail(Code::InteriorLink, d, interior->to->id().value,
                string("the link from ") + interior->fromKey + " to " + interior->toKey +
                    " goes to a socket inside a group");
  }
  if (g.diagnostics().size() > 0) {
    const cd::LinkDiagnostic &broken = g.diagnostics()[0];
    const cd::GraphLink &l = *g.link(broken.link);
    return fail(Code::BrokenLink, d, l.to->id().value,
                string("the link to input ") + l.toKey + " is broken: " + broken.status.message());
  }
  return true;
}

bool Translator::read_interface(int d, cd::SocketSide side, Vector<proc::InterfaceSocket, 1> &out)
{
  const cd::SocketTypeRegistry &registry = graphs_[d]->runtime().ext<cd::SocketTypeRegistry>();
  for (const cd::InterfaceSocket &s : graphs_[d]->interfaceSockets(side)) {
    const cd::SocketType *socket = registry.find(view(s.typeName));
    const proc::TypeId type = socket ? type_of(socket) : proc::kNoType;
    if (type == proc::kNoType) {
      return fail(Code::UnknownType, d, s.id,
                  string("the interface socket's type ") + s.typeName + " isn't in the op table");
    }
    out.append(proc::InterfaceSocket{s.id, type, s.name});
  }
  return true;
}

/* What a linked input reads. Its link works and isn't an interior one. */
Source Translator::source_of(const cd::GraphTopology &topo, const cd::GraphTopology::Input &in) const
{
  const cd::GraphTopology::Node &from = topo.nodes[in.fromNode];
  const cd::GraphDef &g = from.node->def();
  switch (from.role) {
  case cd::NodeRole::Input:
    return Source::in(g.interfaceSockets(cd::SocketSide::Input)[in.fromOutput].id);
  case cd::NodeRole::Group: {
    const cd::GraphDef &inner = *g.groupTarget(*from.node);
    return Source::node(from.id.value, inner.interfaceSockets(cd::SocketSide::Output)[in.fromOutput].id);
  }
  default:
    return Source::node(from.id.value, in.fromOutput);
  }
}

bool Translator::read(int d)
{
  const cd::GraphDef &g = *graphs_[d];
  const std::shared_ptr<const cd::GraphTopology> topology = g.topology();
  const cd::GraphTopology &topo = *topology;
  if (!check_nodes(d, topo) || !check_links(d)) {
    return false;
  }
  proc::Definition def;
  def.label = out_.program.defs[d].label;
  if (!read_interface(d, cd::SocketSide::Input, def.ins) || !read_interface(d, cd::SocketSide::Output, def.outs)) {
    return false;
  }

  for (const cd::GraphTopology::Node &n : topo.nodes) {
    if (n.role == cd::NodeRole::Input || n.role == cd::NodeRole::Output) {
      continue;
    }
    proc::Node node;
    node.id = n.id.value;
    const proc::OpDef *op = nullptr;
    const cd::GraphDef *inner = nullptr;
    if (n.role == cd::NodeRole::Group) {
      inner = g.groupTarget(*n.node);
      node.group = index_of(*inner);
    }
    else {
      node.op = table_.find_op(view(n.node->typeName()).substr(std::string_view(kProcPrefix).size()));
      op = table_.op(node.op);
      for (size_t i = 0; i < op->params.size(); i++) {
        const proc::ParamDef &p = op->params[i];
        if (p.structural) {
          node.params.append(
              proc::Param{int(i), value_of(g.paramValue(*n.node, view(p.name)), *table_.type(p.type), p.type)});
        }
      }
    }
    for (int i = 0; i < n.inCount; i++) {
      const cd::GraphTopology::Input &in = topo.inputs[n.inBegin + i];
      const int64_t key = inner ? inner->interfaceSockets(cd::SocketSide::Input)[i].id : i;
      if (in.fromNode >= 0) {
        node.inputs.append(proc::Input{key, source_of(topo, in)});
        continue;
      }
      bool given = g.usesLiteral(*n.node, view(in.key));
      if (inner && !given) {
        cd::GraphValue unused;
        given = in.type->hasLiteral() && cd::usableInterfaceDefault(*inner, i, *in.type, unused);
        if (!given) {
          open_.append(Open{d, int(def.nodes.size()), i});
        }
      }
      if (op && !op->inputs[i].optional) {
        given = in.type->hasLiteral();
      }
      node.inputs.append(proc::Input{key, given ? Source::value() : Source::none()});
    }
    def.nodes.append(std::move(node));
  }

  for (size_t i = 0; i < def.outs.size(); i++) {
    Source source = table_.has_literal(def.outs[i].type) ? Source::value() : Source::none();
    if (topo.outputNode >= 0) {
      const cd::GraphTopology::Input &in = topo.inputs[topo.nodes[topo.outputNode].inBegin + int(i)];
      if (in.fromNode >= 0) {
        source = source_of(topo, in);
      }
    }
    def.results.append(proc::Input{def.outs[i].id, source});
  }
  out_.program.defs[d] = std::move(def);
  return true;
}

bool Translator::accepts_none(int d, int64_t input) const
{
  const auto &ins = out_.program.defs[d].ins;
  for (size_t i = 0; i < ins.size(); i++) {
    if (ins[i].id == input) {
      return accepts_none_[d][i] != 0;
    }
  }
  return true;
}

/* Gives the group inputs that nothing says a value for `none` or `value`. An interface input accepts
 * `none` until something it feeds doesn't, so this repeats until nothing changes, which also ends for
 * a graph that check() will refuse as recursive. */
void Translator::close_open_inputs()
{
  Vector<proc::Definition> &defs = out_.program.defs;
  accepts_none_.resize(defs.size());
  for (size_t d = 0; d < defs.size(); d++) {
    for (size_t i = 0; i < defs[d].ins.size(); i++) {
      accepts_none_[d].append(1);
    }
  }
  bool changed = true;
  auto refuse = [&](int d, const Source &s) {
    for (size_t i = 0; s.kind == Source::Kind::In && i < defs[d].ins.size(); i++) {
      if (defs[d].ins[i].id == s.id && accepts_none_[d][i]) {
        accepts_none_[d][i] = 0;
        changed = true;
      }
    }
  };
  while (changed) {
    changed = false;
    for (int d = int(defs.size()) - 1; d >= 0; d--) {
      for (const proc::Node &n : defs[d].nodes) {
        for (const proc::Input &in : n.inputs) {
          const bool optional =
              n.group >= 0 ? accepts_none(n.group, in.key) : table_.op(n.op)->inputs[int(in.key)].optional;
          if (!optional) {
            refuse(d, in.source);
          }
        }
      }
      for (const proc::Input &r : defs[d].results) {
        refuse(d, r.source);
      }
    }
  }
  for (const Open &o : open_) {
    proc::Node &n = defs[o.def].nodes[o.node];
    const proc::InterfaceSocket &socket = defs[n.group].ins[o.input];
    if (!accepts_none_[n.group][o.input] && table_.has_literal(socket.type)) {
      n.inputs[o.input].source = Source::value();
    }
  }
}

/* After check(), which sorts what the slots are numbered by. */
void Translator::read_values()
{
  const proc::Program &p = out_.program;
  out_.values.defs.resize(p.defs.size());
  Vector<proc::ValueSlot> slots;
  for (int d : out_.layout.order) {
    const cd::GraphDef &g = *graphs_[d];
    const std::shared_ptr<const cd::GraphTopology> topo = g.topology();
    slots.clear();
    proc::value_slots(p, table_, d, slots);
    for (const proc::ValueSlot &s : slots) {
      const proc::TypeDef &type = *table_.type(s.type);
      const bool result = s.kind == proc::ValueSlot::Kind::Result;
      const cd::GraphNode *node = nullptr;
      const proc::OpDef *op = nullptr;
      if (!result) {
        const proc::Node &n = p.defs[d].nodes[s.at];
        node = g.node(cd::NodeId{n.id});
        op = table_.op(n.op);
      }
      else if (topo->outputNode >= 0) {
        node = topo->nodes[topo->outputNode].node;
      }
      if (s.kind == proc::ValueSlot::Kind::Param) {
        out_.values.defs[d].append(value_of(g.paramValue(*node, view(op->params[int(s.key)].name)), type, s.type));
        continue;
      }
      const string key = op ? op->inputs[int(s.key)].name : cd::interfaceKey(s.key);
      const cd::SocketType &socket = *socket_of(s.type);
      const cd::GraphValue v = node ? g.literalValue(*node, view(key), socket) : socket.defaultValue;
      out_.values.defs[d].append(value_of(v.toProp(), type, s.type));
    }
  }

  const cd::GraphDef &root = *graphs_[p.root];
  for (size_t i = 0; i < p.defs[p.root].ins.size(); i++) {
    const proc::InterfaceSocket &in = p.defs[p.root].ins[i];
    if (!table_.has_literal(in.type)) {
      out_.values.inputs.append(proc::Value());
      continue;
    }
    const cd::SocketType &socket = *socket_of(in.type);
    cd::GraphValue v = socket.defaultValue;
    int index = 0; /* in the interface's order, where the program's is by id */
    while (root.interfaceSockets(cd::SocketSide::Input)[index].id != in.id) {
      index++;
    }
    const bool given = cd::usableInterfaceDefault(root, index, socket, v) != nullptr;
    out_.values.inputs.append(!given && out_.layout.root_accepts_none[i]
                                  ? proc::Value()
                                  : value_of(v.toProp(), *table_.type(in.type), in.type));
  }
}

bool Translator::run(cd::BlockHandle h, const proc::Limits &limits)
{
  const cd::GraphDef *root = cd::graphDefOf(lib_, h);
  if (!root) {
    return fail(Code::NotAGraph, -1, 0, "the block isn't a graph");
  }
  const cd::SocketTypeRegistry &registry = root->runtime().ext<cd::SocketTypeRegistry>();
  for (proc::TypeId t = 0; t < table_.type_count(); t++) {
    const string name = proc_socket_name(*table_.type(t));
    if (const cd::SocketType *socket = name.size() ? registry.find(view(name)) : nullptr) {
      types_.append(TypePair{socket, t});
    }
  }
  out_.program.root = index_of(*root);
  if (view(root->kind()) != kProcKind) {
    return fail(Code::WrongKind, 0, 0, "the graph isn't a procedural one");
  }
  /* read() appends the definitions it meets, so this doesn't recurse */
  for (int d = 0; d < int(graphs_.size()); d++) {
    if (!read(d)) {
      return false;
    }
  }
  close_open_inputs();
  proc::Error e;
  if (!proc::check(out_.program, table_, limits, out_.layout, e)) {
    return fail(e);
  }
  read_values();
  if (!proc::check_values(out_.program, table_, out_.layout, out_.values, e)) {
    return fail(e);
  }
  out_.graph = proc::write_graph(out_.program, table_, out_.layout);
  out_.run = proc::write_values(out_.program, table_, out_.layout, out_.values, out_.graph.hash);
  return true;
}

} // namespace

bool translate_proc_graph(const cd::Library &lib, cd::BlockHandle root, const proc::OpTable &table,
                          const proc::Limits &limits, ProcGraph &out, ProcError &error)
{
  out = ProcGraph();
  error = ProcError();
  return Translator(lib, table, out, error).run(root, limits);
}

} // namespace ubertopo::dcc
