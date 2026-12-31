#include "ubertopo/dcc/proc/read_definition.h"

#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/proc/value/list.h"

#include "coredcc/graph/socket_type.h"

#include <bit>

namespace ubertopo::dcc::detail {

namespace cd = coredcc;
using Code = ProcError::Code;
using proc::Source;
using proc::string;
using proc::Vector;
using proc::view;

/* ---- values ---- */

namespace {

/* The entries' fields are in the type's order: coerce() sees to that. */
proc::ObjectPtr list_of(const cd::PropValue &v, const proc::OpTable &table, const proc::TypeDef &type)
{
  if (v.listSize() == 0) {
    return proc::ObjectPtr(); /* the empty list */
  }
  proc::ListBuilder builder(type.list);
  const Vector<proc::ListType::Field> &fields = type.list->fields;
  Vector<proc::Value> entry;
  v.listEach([&](size_t, const cd::PropValue &item) {
    entry.clear();
    for (size_t f = 0; f < fields.size(); f++) {
      entry.append(value_of(item.structValue(f), table, fields[f].type));
    }
    builder.append(entry.data());
    return true;
  });
  return proc::ObjectPtr(builder.finish().get());
}

} // namespace

/* The index of an item, or -1. */
static int64_t item_index(const proc::TypeDef &type, const string &name)
{
  for (size_t i = 0; i < type.items.size(); i++) {
    if (type.items[i] == name) {
      return int64_t(i);
    }
  }
  return -1;
}

proc::Value value_of(const cd::PropValue &v, const proc::OpTable &table, proc::TypeId id)
{
  proc::Value out;
  out.type = id;
  switch (table.type(id)->kind) {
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
    /* a socket's value is the item's name; a parameter's its number, which is the index (kind.cc) */
    out.i = v.type() == cd::PropValue::Type::String ? item_index(*table.type(id), v.asString()) : v.asEnum();
    break;
  case proc::TypeKind::List:
    out.object = list_of(v, table, *table.type(id));
    break;
  default:
    for (int i = 0; i < v.componentCount(); i++) {
      out.f[i] = v.component(i);
    }
  }
  return out;
}

bool read_param(const cd::GraphNode &node, const string &name, const proc::OpTable &table, proc::TypeId type,
                proc::Value &out, string &why)
{
  out = proc::Value();
  out.type = type;
  const int index = node.type() ? node.type()->paramIndex(view(name)) : -1;
  if (index < 0) {
    return true; /* the node types aren't those of the table */
  }
  const cd::PropertyDef &def = node.type()->params[index].def;
  const cd::NodeValue *stored = node.param(view(name));
  if (!stored || stored->value.isUndefined()) {
    if (!node.blockTarget(view(name)).isNull()) {
      why = string("parameter ") + name + ": it holds a block, and its definition is a value now";
      return false;
    }
    out = value_of(def.defaultValue(), table, type);
    return true;
  }
  const cd::Result<cd::PropValue> fits = cd::coerce(def, stored->value);
  if (fits.ok()) {
    out = value_of(*fits, table, type);
    return true;
  }
  why = string("parameter ") + name;
  if (table.type(type)->kind == proc::TypeKind::List) {
    why = why + ": the stored list doesn't fit the type " + table.type(type)->name +
          "; only setting the whole list again can change it (";
  }
  else {
    why = why + ": the stored value doesn't fit its definition (";
  }
  why = why + fits.status().message() + ")";
  return false;
}

namespace {

/* By bits: the text tells 0 from -0, and a NaN is equal to itself. Lists by their entries. */
bool same_value(const proc::Value &a, const proc::Value &b)
{
  bool same = a.type == b.type && a.b == b.b && a.i == b.i && a.s == b.s && !a.object == !b.object;
  if (same && a.object && a.object.get() != b.object.get()) {
    same = proc::as_list(a.object.get())->hash() == proc::as_list(b.object.get())->hash();
  }
  for (int i = 0; i < 4; i++) {
    same = same && std::bit_cast<uint64_t>(a.f[i]) == std::bit_cast<uint64_t>(b.f[i]);
  }
  return same;
}

bool is_script(const cd::GraphTopology::Node &n)
{
  return view(n.node->typeName()) == kProcScript;
}

/* Whether the node is the one that gives the interface's outputs their values. */
bool is_output(const cd::GraphTopology &topo, const cd::GraphTopology::Node &n)
{
  return topo.outputNode >= 0 && &topo.nodes[topo.outputNode] == &n;
}

/* The node's op, or -1. */
int op_of(const cd::GraphTopology::Node &n, const proc::OpTable &table)
{
  const std::string_view name = view(n.node->typeName()), prefix = kProcPrefix;
  return n.role == cd::NodeRole::Kernel && name.starts_with(prefix) ? table.find_op(name.substr(prefix.size())) : -1;
}

/* An input without a link whose stored literal isn't an item of its enum. coredcc would give the default, and
 * say that no literal is in use. False if there is nothing wrong. */
bool bad_key(const cd::GraphDef &g, const cd::GraphTopology &topo, const cd::GraphTopology::Node &n,
             const cd::GraphTopology::Input &in, string &why)
{
  const cd::Status fits = in.fromNode < 0 ? g.checkLiteral(*n.node, view(in.key)) : cd::Status();
  if (fits.ok()) {
    return false;
  }
  /* sockets of interfaces by their id, as in proc::check() */
  const string name = in.key[0] == '#' ? string(in.key.c_str() + 1) : in.key;
  why = string(is_output(topo, n) ? "result " : "input ") + name + ": " + fits.message();
  return true;
}

} // namespace

bool same_params(const DefinitionFacts &a, const DefinitionFacts &b)
{
  bool same = a.params.size() == b.params.size();
  for (size_t i = 0; same && i < a.params.size(); i++) {
    same = same_value(a.params[i], b.params[i]);
  }
  same = same && a.misfits.size() == b.misfits.size();
  for (size_t i = 0; same && i < a.misfits.size(); i++) {
    same = a.misfits[i] == b.misfits[i];
  }
  return same;
}

bool same_literals(const DefinitionFacts &a, const DefinitionFacts &b)
{
  bool same = a.literals.size() == b.literals.size();
  for (size_t i = 0; same && i < a.literals.size(); i++) {
    same = a.literals[i] == b.literals[i];
  }
  return same;
}

bool same_bad_keys(const DefinitionFacts &a, const DefinitionFacts &b)
{
  bool same = a.bad_keys.size() == b.bad_keys.size();
  for (size_t i = 0; same && i < a.bad_keys.size(); i++) {
    same = a.bad_keys[i].node == b.bad_keys[i].node && a.bad_keys[i].message == b.bad_keys[i].message;
  }
  return same;
}

DefinitionFacts read_facts(const cd::GraphDef &g, const cd::GraphTopology &topo, const proc::OpTable &table)
{
  DefinitionFacts facts;
  auto read = [&](const cd::GraphTopology::Node &n, const string &name, proc::TypeId type) {
    proc::Value value;
    string why;
    if (!read_param(*n.node, name, table, type, value, why)) {
      facts.misfits.append(std::move(why));
    }
    return value;
  };
  for (const cd::GraphTopology::Node &n : topo.nodes) {
    if (!n.type) {
      continue;
    }
    if (is_script(n)) {
      facts.script = read(n, kProcScriptText, proc::kString).s;
      continue;
    }
    const proc::OpDef *op = table.op(op_of(n, table));
    const bool output = is_output(topo, n);
    if (!op && !output && n.role != cd::NodeRole::Group) {
      continue;
    }
    for (size_t i = 0; op && i < op->params.size(); i++) {
      const proc::ParamDef &p = op->params[i];
      if (p.structural) {
        facts.params.append(read(n, p.name, p.type));
      }
    }
    for (int i = 0; i < n.inCount; i++) {
      const cd::GraphTopology::Input &in = topo.inputs[n.inBegin + i];
      const bool counts = op ? size_t(i) < op->inputs.size() && op->inputs[i].optional : !output;
      if (counts && in.fromNode < 0) {
        facts.literals.append(g.usesLiteral(*n.node, view(in.key)));
      }
      string why;
      if (bad_key(g, topo, n, in, why)) {
        facts.bad_keys.append(Note{n.id.value, std::move(why)});
      }
    }
  }
  return facts;
}

/* ---- socket types ---- */

ProcSockets::ProcSockets(const cd::SocketTypeRegistry &registry, const proc::OpTable &table)
{
  for (proc::TypeId t = 0; t < table.type_count(); t++) {
    const string name = proc_socket_name(*table.type(t));
    if (const cd::SocketType *socket = name.size() ? registry.find(view(name)) : nullptr) {
      pairs_.append(Pair{socket, t});
    }
  }
}

proc::TypeId ProcSockets::type_of(const cd::SocketType *socket) const
{
  for (const Pair &p : pairs_) {
    if (p.socket == socket) {
      return p.type;
    }
  }
  return proc::kNoType;
}

const cd::SocketType *ProcSockets::socket_of(proc::TypeId type) const
{
  for (const Pair &p : pairs_) {
    if (p.type == type) {
      return p.socket;
    }
  }
  return nullptr;
}

/* ---- a definition ---- */

namespace {

class Reader {
public:
  Reader(const cd::GraphDef &graph, const cd::GraphTopology &topology, const proc::OpTable &table,
         const ProcSockets &sockets, ReadDefinition &out)
      : g_(graph), topo_(topology), table_(table), sockets_(sockets), out_(out)
  {
  }

  bool run(const litestl::util::function<int(const cd::GraphDef &)> &index_of);

private:
  bool fail(Code code, int64_t node, string message)
  {
    /* of several, the one with the lowest id */
    if (out_.code == Code::None || node < out_.why.node) {
      out_.code = code;
      out_.why = Note{node, std::move(message)};
    }
    return false;
  }

  void check_node(const cd::GraphTopology::Node &n);
  const string *failed_migration(int64_t node) const;
  proc::Value param(const cd::GraphTopology::Node &n, const string &name, proc::TypeId type);
  bool check_script(int64_t &script);
  bool check_links();
  bool read_interface(cd::SocketSide side, Vector<proc::InterfaceSocket, 1> &out);
  Source source_of(const cd::GraphTopology::Input &in) const;
  void check_key(const cd::GraphTopology::Node &n, const cd::GraphTopology::Input &in);
  void read_group(const cd::GraphTopology::Node &n, proc::Node &out);
  void read_op(const cd::GraphTopology::Node &n, proc::Node &out);

  const cd::GraphDef &g_;
  const cd::GraphTopology &topo_;
  const proc::OpTable &table_;
  const ProcSockets &sockets_;
  ReadDefinition &out_;
};

/* Why the node couldn't be brought up to date when the graph was read, or null. */
const string *Reader::failed_migration(int64_t node) const
{
  for (const cd::GraphUpgradeNote &note : g_.upgradeReport().notes) {
    if (note.kind == cd::GraphUpgradeNote::Kind::Failed && note.node.value == node) {
      return &note.text;
    }
  }
  return nullptr;
}

void Reader::check_node(const cd::GraphTopology::Node &n)
{
  const string &name = n.node->typeName();
  const int64_t id = n.id.value;
  if (!n.type) {
    if (const string *why = failed_migration(id)) {
      fail(Code::OpVersion, id, *why);
      return;
    }
    string message = string("the node type ") + name + " isn't registered";
    if (view(name).starts_with(kProcPrefix) &&
        view(name).substr(std::string_view(kProcPrefix).size()).starts_with(kPluginOpPrefix))
    {
      message = message + ". It comes from a C++ plugin: load the plugin that has this node";
    }
    fail(Code::UnknownType, id, std::move(message));
    return;
  }
  if (!n.type->belongsTo(kProcKind)) {
    fail(Code::WrongKind, id, string("a node of type ") + name + " can't be in a procedural graph");
    return;
  }
  if (n.role == cd::NodeRole::Group) {
    const cd::GraphDef *target = g_.groupTarget(*n.node);
    if (!target) {
      fail(Code::MissingGroup, id, "the group has no graph, or its graph is gone");
    }
    else if (view(target->kind()) != kProcKind) {
      fail(Code::WrongKind, id, "the group's graph isn't a procedural one");
    }
    return;
  }
  if (n.role != cd::NodeRole::Kernel) {
    return;
  }
  uint32_t version = kProcScriptVersion;
  if (!is_script(n)) {
    const int op = op_of(n, table_);
    if (op < 0) {
      fail(Code::UnknownType, id, string("the node type ") + name + " isn't in the op table");
      return;
    }
    version = table_.op(op)->version;
  }
  for (uint32_t other : {n.node->typeVersion(), n.type->version}) {
    if (other != version) {
      if (const string *why = failed_migration(id)) {
        fail(Code::OpVersion, id, *why);
        return;
      }
      string message = string("the node is from version ");
      proc::append_int(message, other);
      message = message + " of " + name +
                (other > version ? ", and this program only knows version " : ", and this is version ");
      proc::append_int(message, version);
      fail(Code::OpVersion, id, std::move(message));
      return;
    }
  }
}

/* A parameter that is in the text. */
proc::Value Reader::param(const cd::GraphTopology::Node &n, const string &name, proc::TypeId type)
{
  proc::Value value;
  string why;
  if (!read_param(*n.node, name, table_, type, value, why)) {
    fail(Code::Param, n.id.value, std::move(why));
  }
  return value;
}

/* Gives the script's node id, or 0 if the graph isn't one. */
bool Reader::check_script(int64_t &script)
{
  for (const cd::GraphTopology::Node &n : topo_.nodes) {
    if (is_script(n) && (script == 0 || n.id.value < script)) {
      script = n.id.value;
    }
  }
  if (script != 0 && topo_.nodes.size() > 1) {
    return fail(Code::Script, script, "a script has to be the only node of its graph");
  }
  return true;
}

/* Of links into a group, the error is about the one with the lowest id. */
bool Reader::check_links()
{
  const cd::GraphLink *interior = nullptr;
  g_.forEachLink([&](const cd::GraphLink &l) {
    if ((cd::isInteriorKey(view(l.fromKey)) || cd::isInteriorKey(view(l.toKey))) &&
        (!interior || l.id.value < interior->id.value))
    {
      interior = &l;
    }
  });
  if (interior) {
    return fail(Code::InteriorLink, interior->to->id().value,
                string("the link from ") + interior->fromKey + " to " + interior->toKey +
                    " goes to a socket inside a group");
  }
  for (const cd::GraphUpgradeNote &note : g_.upgradeReport().notes) {
    if (note.kind == cd::GraphUpgradeNote::Kind::Warning && g_.node(note.node)) {
      out_.warnings.append(Note{note.node.value, note.text});
    }
  }
  for (const cd::LinkDiagnostic &d : g_.diagnostics()) {
    /* coredcc doesn't ignore a link between types that don't convert, and check() refuses it */
    if (d.status.code() != cd::StatusCode::TypeMismatch) {
      const cd::GraphLink &l = *g_.link(d.link);
      out_.warnings.append(Note{l.to->id().value, string("the link to input ") + l.toKey +
                                                      " is ignored: " + d.status.message()});
    }
  }
  return true;
}

bool Reader::read_interface(cd::SocketSide side, Vector<proc::InterfaceSocket, 1> &out)
{
  const cd::SocketTypeRegistry &registry = g_.runtime().ext<cd::SocketTypeRegistry>();
  for (const cd::InterfaceSocket &s : g_.interfaceSockets(side)) {
    const cd::SocketType *socket = registry.find(view(s.typeName));
    const proc::TypeId type = socket ? sockets_.type_of(socket) : proc::kNoType;
    if (type == proc::kNoType) {
      fail(Code::UnknownType, s.id, string("the interface socket's type ") + s.typeName + " isn't in the op table");
      continue;
    }
    out.append(proc::InterfaceSocket{s.id, type, s.name});
  }
  return out_.code == Code::None;
}

/* What an input with a link that works reads. */
Source Reader::source_of(const cd::GraphTopology::Input &in) const
{
  const cd::GraphTopology::Node &from = topo_.nodes[in.fromNode];
  switch (from.role) {
  case cd::NodeRole::Input:
    return Source::in(g_.interfaceSockets(cd::SocketSide::Input)[in.fromOutput].id);
  case cd::NodeRole::Group: {
    const cd::GraphDef &inner = *g_.groupTarget(*from.node);
    return Source::node(from.id.value, inner.interfaceSockets(cd::SocketSide::Output)[in.fromOutput].id);
  }
  default:
    return Source::node(from.id.value, in.fromOutput);
  }
}

void Reader::check_key(const cd::GraphTopology::Node &n, const cd::GraphTopology::Input &in)
{
  string why;
  if (bad_key(g_, topo_, n, in, why)) {
    fail(Code::Key, n.id.value, std::move(why));
  }
}

void Reader::read_group(const cd::GraphTopology::Node &n, proc::Node &out)
{
  const cd::GraphDef &inner = *g_.groupTarget(*n.node);
  for (int i = 0; i < n.interfaceIns; i++) {
    const cd::GraphTopology::Input &in = topo_.inputs[n.inBegin + i];
    const int64_t key = inner.interfaceSockets(cd::SocketSide::Input)[i].id;
    if (in.fromNode >= 0) {
      out.inputs.append(proc::Input{key, source_of(in)});
      continue;
    }
    check_key(n, in);
    const bool literal = g_.usesLiteral(*n.node, view(in.key));
    out.inputs.append(proc::Input{key, literal ? Source::value() : Source::none()});
    if (!literal) {
      out_.opens.append(ReadDefinition::Open{out.id, key});
    }
  }
}

void Reader::read_op(const cd::GraphTopology::Node &n, proc::Node &out)
{
  const proc::OpDef &op = *table_.op(out.op);
  for (size_t i = 0; i < op.params.size(); i++) {
    const proc::ParamDef &p = op.params[i];
    if (p.structural) {
      out.params.append(proc::Param{int(i), param(n, p.name, p.type)});
    }
  }
  for (int i = 0; i < n.inCount; i++) {
    const cd::GraphTopology::Input &in = topo_.inputs[n.inBegin + i];
    if (in.fromNode >= 0) {
      out.inputs.append(proc::Input{i, source_of(in)});
      continue;
    }
    check_key(n, in);
    const bool given =
        op.inputs[i].optional ? g_.usesLiteral(*n.node, view(in.key)) : table_.has_literal(op.inputs[i].type);
    out.inputs.append(proc::Input{i, given ? Source::value() : Source::none()});
  }
}

bool Reader::run(const litestl::util::function<int(const cd::GraphDef &)> &index_of)
{
  proc::Definition &def = out_.def;
  for (const cd::GraphTopology::Node &n : topo_.nodes) {
    check_node(n);
  }
  int64_t script = 0;
  if (out_.code != Code::None || !check_script(script) || !check_links() ||
      !read_interface(cd::SocketSide::Input, def.ins) || !read_interface(cd::SocketSide::Output, def.outs))
  {
    return false;
  }
  if (script != 0) {
    def.is_script = true;
    def.script = param(topo_.nodes[0], kProcScriptText, proc::kString).s;
    proc::sort_definition(def);
    return out_.code == Code::None;
  }

  for (const cd::GraphTopology::Node &n : topo_.nodes) {
    if (n.role == cd::NodeRole::Input || n.role == cd::NodeRole::Output) {
      continue;
    }
    proc::Node node;
    node.id = n.id.value;
    if (n.role == cd::NodeRole::Group) {
      node.group = index_of(*g_.groupTarget(*n.node));
      read_group(n, node);
    }
    else {
      node.op = op_of(n, table_);
      read_op(n, node);
    }
    def.nodes.append(std::move(node));
  }
  for (size_t i = 0; i < def.outs.size(); i++) {
    Source source = table_.has_literal(def.outs[i].type) ? Source::value() : Source::none();
    if (topo_.outputNode >= 0) {
      const cd::GraphTopology::Node &n = topo_.nodes[topo_.outputNode];
      const cd::GraphTopology::Input &in = topo_.inputs[n.inBegin + int(i)];
      check_key(n, in);
      if (in.fromNode >= 0) {
        source = source_of(in);
      }
    }
    def.results.append(proc::Input{def.outs[i].id, source});
  }
  proc::sort_definition(def);
  return out_.code == Code::None;
}

} // namespace

ReadDefinition read_definition(const cd::GraphDef &graph, const cd::GraphTopology &topology,
                               const proc::OpTable &table, const ProcSockets &sockets,
                               litestl::util::function<int(const cd::GraphDef &)> index_of)
{
  ReadDefinition out;
  Reader(graph, topology, table, sockets, out).run(index_of);
  return out;
}

} // namespace ubertopo::dcc::detail
