#include "ubertopo/dcc/proc/bridge.h"

#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/proc/graph/script.h"
#include "ubertopo/proc/value/list.h"

#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"

namespace ubertopo::dcc {

namespace cd = coredcc;
using Code = ProcError::Code;
using proc::Source;
using proc::string;
using proc::Vector;
using proc::view;

string ProcPlace::describe() const
{
  string out = graph;
  if (node != 0) {
    out += '/';
    proc::append_int(out, node);
  }
  if (row.size() > 0) {
    out = out + " (" + row + ")";
  }
  return out + ": " + message;
}

namespace {

/* The index of an interface input, or -1. */
int input_index(const cd::GraphDef &graph, int64_t id)
{
  const auto &sockets = graph.interfaceSockets(cd::SocketSide::Input);
  for (int i = 0; i < int(sockets.size()); i++) {
    if (sockets[i].id == id) {
      return i;
    }
  }
  return -1;
}

proc::Value zero(proc::TypeId type)
{
  proc::Value v;
  v.type = type;
  return v;
}

/* Which entries of a list have no key, for a warning; empty if all have one or the type has none. */
string keyless_entries(const proc::List *list)
{
  constexpr int kNamed = 5;
  int found = 0;
  string entries;
  for (int e = 0; list && list->type().key >= 0 && e < list->size(); e++) {
    if (!list->has_key(e) && found++ < kNamed) {
      entries += found > 1 ? ", " : "";
      proc::append_int(entries, e);
    }
  }
  if (found > kNamed) {
    entries += " and ";
    proc::append_int(entries, found - kNamed);
    entries += " more";
  }
  if (found == 0) {
    return entries;
  }
  return found == 1 ? string("entry ") + entries + " has no key, so its ids and random picks depend on its place in the list" :
                      string("entries ") + entries +
                          " have no key, so their ids and random picks depend on their place in the list";
}

} // namespace

ProcBridge::ProcBridge(const cd::Library &lib, const proc::OpTable &table, const ProcSnapshots &snapshots,
                       const proc::Limits &limits)
    : lib_(lib), table_(table), snapshots_(snapshots), limits_(limits)
{
}

bool ProcBridge::fail(Code code, int def, int64_t node, string message)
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

bool ProcBridge::fail(const proc::Error &e)
{
  int64_t node = e.node;
  if (node == 0 && e.def >= 0 && out_.program.defs[e.def].is_script && kept_[e.def].graph->nodeCount() > 0) {
    node = kept_[e.def].graph->nodeAt(0)->id().value; /* the IR has no node there */
  }
  fail(Code::Ir, e.def, node, e.message);
  error_.ir = e.code;
  return false;
}

/* ---- which definitions there are ---- */

/* A definition's index in Program::defs, which it keeps until it is forgotten. */
int ProcBridge::index_of(const cd::GraphDef &graph)
{
  if (const int *known = index_.lookup_ptr(graph.self())) {
    return *known;
  }
  int index = int(kept_.size());
  if (free_.size() > 0) {
    index = free_.pop_back();
  }
  else {
    kept_.append(Kept());
    out_.program.defs.append(proc::Definition());
    out_.values.defs.append(Vector<proc::Value, 1>());
    out_.blocks.append(cd::BlockId());
    texts_.append(proc::DefinitionText());
  }
  index_.add(graph.self(), index);
  kept_[index].block = graph.self();
  out_.blocks[index] = graph.self();
  out_.program.defs[index].label = name_of(index);
  return index;
}

string ProcBridge::name_of(int d) const
{
  const cd::Datablock *block = lib_.get(lib_.find(kept_[d].block));
  return block ? block->name() : string();
}

/* Reads a definition's graph if something it was made from has changed. */
void ProcBridge::refresh(int d, const cd::GraphDef &graph, const detail::ProcSockets &sockets)
{
  const std::shared_ptr<const cd::GraphTopology> topology = graph.topology();
  bool stale = kept_[d].topology == 0 ||
               (kept_[d].topology != topology->serial && counts_as(ProcReason::Topology));
  if (!stale && kept_[d].content != graph.contentVersion()) {
    const detail::DefinitionFacts &old = kept_[d].facts;
    const detail::DefinitionFacts now = detail::read_facts(graph, *topology, table_);
    stale = (counts_as(ProcReason::StructuralParam) && !same_params(old, now)) ||
            (counts_as(ProcReason::ScriptText) && !(old.script == now.script)) ||
            (counts_as(ProcReason::LiteralInUse) && !same_literals(old, now)) ||
            (counts_as(ProcReason::BadKey) && !same_bad_keys(old, now));
  }
  if (stale || kept_[d].content != graph.contentVersion()) {
    kept_[d].unused = detail::unused_values(*topology, table_);
  }
  kept_[d].content = graph.contentVersion();
  if (!stale) {
    return;
  }
  detail::ReadDefinition read = detail::read_definition(
      graph, *topology, table_, sockets, [this](const cd::GraphDef &inner) { return index_of(inner); });
  counts_.definitions_read++;
  Kept &k = kept_[d]; /* index_of() may have moved them */
  k.topology = topology->serial;
  k.facts = detail::read_facts(graph, *topology, table_);
  k.code = read.code;
  k.why = std::move(read.why);
  k.warnings = std::move(read.warnings);
  k.opens.clear();
  for (const detail::ReadDefinition::Open &o : read.opens) {
    k.opens.append(Open{{o.node, o.input}, false});
  }
  k.text_stale = true;
  read.def.label = name_of(d);
  out_.program.defs[d] = std::move(read.def);
  accepts_stale_ = true;
}

/* Finds the definitions the root reaches, and brings each up to date. */
bool ProcBridge::walk(cd::BlockHandle root)
{
  reached_.clear();
  const cd::GraphDef *root_graph = cd::graphDefOf(lib_, root);
  if (!root_graph) {
    return fail(Code::NotAGraph, -1, 0, "the block isn't a graph");
  }
  const detail::ProcSockets sockets(root_graph->runtime().ext<cd::SocketTypeRegistry>(), table_);
  const int first = index_of(*root_graph);
  accepts_stale_ = accepts_stale_ || out_.program.root != first;
  out_.program.root = first;
  kept_[first].round = counts_.translations;
  reached_.append(first);
  for (size_t at = 0; at < reached_.size(); at++) {
    const int d = reached_[at];
    const cd::GraphDef *graph = cd::graphDefOf(lib_, lib_.find(kept_[d].block));
    if (!graph) {
      return fail(Code::NotAGraph, d, 0, "the graph is gone"); /* without ProcReason::Topology */
    }
    kept_[d].graph = graph;
    if (counts_as(ProcReason::BlockName)) {
      out_.program.defs[d].label = name_of(d);
    }
    if (d == first && view(graph->kind()) != kProcKind) {
      return fail(Code::WrongKind, d, 0, "the graph isn't a procedural one");
    }
    refresh(d, *graph, sockets);
    for (const Vector<detail::Note> *notes : {&kept_[d].warnings, &kept_[d].unused}) {
      for (const detail::Note &w : *notes) {
        warnings_.append(ProcPlace{kept_[d].block, out_.program.defs[d].label, w.node, w.message});
      }
    }
    if (kept_[d].code != Code::None) {
      return fail(kept_[d].code, d, kept_[d].why.node, kept_[d].why.message);
    }
    for (const proc::Node &n : out_.program.defs[d].nodes) {
      if (n.group >= 0 && kept_[n.group].round != counts_.translations) {
        kept_[n.group].round = counts_.translations;
        reached_.append(n.group);
      }
    }
  }
  if (accepts_stale_) {
    find_accepts_none();
  }
  return close_open_inputs(sockets);
}

/* ---- inputs of group nodes that nothing gives a value ---- */

/* An interface's default that isn't used may be a key that its enum doesn't have. One that is used may not.
 * coredcc has no default there then. */
bool ProcBridge::check_default(int d, int64_t input)
{
  const cd::GraphDef &graph = *kept_[d].graph;
  const cd::Status fits = graph.checkInterfaceDefault(input);
  if (fits.ok()) {
    return true;
  }
  const string &name = graph.interfaceSocket(input)->name;
  return fail(Code::Key, d, input, string("the default of input ") + name + ": " + fits.message());
}

/* An interface input accepts `none` until something it feeds doesn't, so this repeats until nothing
 * changes, which also ends for a graph that check() will refuse as recursive. */
void ProcBridge::find_accepts_none()
{
  Vector<proc::Definition> &defs = out_.program.defs;
  /* a script's inputs feed the nodes that it stands for; one that can't be read is check()'s */
  Vector<proc::Definition> scripts;
  scripts.resize(defs.size());
  for (int d : reached_) {
    Vector<proc::Value, 1> values;
    proc::Error error;
    if (defs[d].is_script && !proc::compile_script(defs[d], table_, scripts[d], values, error)) {
      scripts[d] = proc::Definition();
    }
    kept_[d].accepts_none.clear();
    for (size_t i = 0; i < defs[d].ins.size(); i++) {
      kept_[d].accepts_none.append(1);
    }
  }
  auto accepts = [&](int d, int64_t input) {
    for (size_t i = 0; i < defs[d].ins.size(); i++) {
      if (defs[d].ins[i].id == input) {
        return kept_[d].accepts_none[i] != 0;
      }
    }
    return true;
  };
  bool changed = true;
  auto refuse = [&](int d, const Source &s) {
    for (size_t i = 0; s.kind == Source::Kind::In && i < defs[d].ins.size(); i++) {
      if (defs[d].ins[i].id == s.id && kept_[d].accepts_none[i]) {
        kept_[d].accepts_none[i] = 0;
        changed = true;
      }
    }
  };
  while (changed) {
    changed = false;
    for (int at = int(reached_.size()) - 1; at >= 0; at--) {
      const int d = reached_[at];
      const proc::Definition &def = defs[d].is_script ? scripts[d] : defs[d];
      for (const proc::Node &n : def.nodes) {
        for (const proc::Input &in : n.inputs) {
          if (!(n.group >= 0 ? accepts(n.group, in.key) : table_.op(n.op)->inputs[int(in.key)].optional)) {
            refuse(d, in.source);
          }
        }
      }
      for (const proc::Input &r : def.results) {
        refuse(d, r.source);
      }
    }
  }
  accepts_stale_ = false;
}

bool ProcBridge::close_open_inputs(const detail::ProcSockets &sockets)
{
  for (int d : reached_) {
    for (Open &o : kept_[d].opens) {
      Vector<proc::Node, 1> &nodes = out_.program.defs[d].nodes;
      proc::Node &node = nodes[proc::find_node(out_.program.defs[d], o.node) - nodes.data()];
      const cd::GraphDef &inner = *kept_[node.group].graph;
      const auto &ins = out_.program.defs[node.group].ins;
      size_t i = 0;
      while (i < ins.size() && ins[i].id != o.input) {
        i++;
      }
      const int index = input_index(inner, o.input);
      if (i == ins.size() || index < 0) {
        continue; /* without ProcReason::Topology */
      }
      cd::GraphValue unused;
      const bool literal = table_.has_literal(ins[i].type);
      const bool has_default =
          literal && cd::usableInterfaceDefault(inner, index, *sockets.socket_of(ins[i].type), unused);
      if (!has_default && !check_default(node.group, o.input)) {
        return false;
      }
      const bool value = has_default || (literal && !kept_[node.group].accepts_none[i]);
      for (proc::Input &in : node.inputs) {
        if (in.key == o.input && (in.source.kind == Source::Kind::Value) != value) {
          const ProcReason reason =
              o.had_default != has_default ? ProcReason::InnerDefault : ProcReason::InnerNone;
          if (kept_[d].text_stale || counts_as(reason)) {
            in.source = value ? Source::value() : Source::none();
            kept_[d].text_stale = true;
          }
        }
      }
      o.had_default = has_default;
    }
  }
  return true;
}

/* ---- the program ---- */

bool ProcBridge::check()
{
  bool changed = false, same_definitions = reached_.size() == checked_reached_.size();
  for (size_t i = 0; i < reached_.size(); i++) {
    changed = changed || kept_[reached_[i]].text_stale;
    same_definitions = same_definitions && reached_[i] == checked_reached_[i];
  }
  const bool root_changed = !same_definitions || kept_[reached_[0]].text_stale;
  if (changed || root_changed || !checked_) {
    const bool inner_only = checked_ && !root_changed;
    if (!inner_only || counts_as(ProcReason::InnerCheck)) {
      checked_ = false;
      proc::Error e;
      counts_.programs_checked++;
      if (!proc::check(out_.program, table_, limits_, out_.layout, e)) {
        return fail(e);
      }
      checked_ = true;
      checked_reached_ = reached_;
    }
    graph_stale_ = true;
  }
  return true;
}

/* ---- values ---- */

/* The values of one definition, by its slots. Snapshots and grids stay empty here. Fails at the first stored
 * value that doesn't fit its parameter. */
bool ProcBridge::collect(int d, const detail::ProcSockets &sockets)
{
  const proc::Definition &def = out_.program.defs[d];
  const cd::GraphDef &graph = *kept_[d].graph;
  const std::shared_ptr<const cd::GraphTopology> topology = graph.topology();
  Vector<proc::ValueSlot> slots;
  proc::value_slots(out_.program, table_, d, slots);
  Vector<proc::Value, 1> &values = out_.values.defs[d];
  values.clear();
  kept_[d].pointers.clear();
  kept_[d].keyless.clear();
  for (const proc::ValueSlot &s : slots) {
    const cd::GraphNode *node = nullptr;
    const proc::OpDef *op = nullptr;
    if (s.kind != proc::ValueSlot::Kind::Result) {
      node = graph.node(cd::NodeId{def.nodes[s.at].id});
      op = table_.op(def.nodes[s.at].op);
    }
    else if (topology->outputNode >= 0) {
      node = topology->nodes[topology->outputNode].node;
    }
    if (s.kind == proc::ValueSlot::Kind::Param) {
      const proc::ParamDef &param = op->params[int(s.key)];
      const proc::TypeDef &type = *table_.type(param.type);
      if (detail::is_block(type)) {
        /* No block is a value of a grid, so a number that stands there must not pass for that. */
        const cd::NodeValue *stored = node ? node->param(view(param.name)) : nullptr;
        if (type.kind == proc::TypeKind::Grid && stored && !stored->value.isUndefined() &&
            node->blockTarget(view(param.name)).isNull())
        {
          return fail(Code::Param, d, def.nodes[s.at].id,
                      string("parameter ") + param.name + ": it holds a value, and its definition is a block now");
        }
        kept_[d].pointers.append(
            Pointer{int(values.size()), def.nodes[s.at].id, int(s.key), cd::BlockId(), proc::Hash128()});
        values.append(zero(s.type));
      }
      else {
        proc::Value value = zero(s.type);
        string why;
        if (node && !detail::read_param(*node, param.name, table_, s.type, value, why)) {
          return fail(Code::Param, d, def.nodes[s.at].id, std::move(why));
        }
        why = keyless_entries(proc::as_list(value.object.get()));
        if (why.size() > 0) {
          kept_[d].keyless.append(detail::Note{def.nodes[s.at].id, string("parameter ") + param.name + ": " + why});
        }
        values.append(std::move(value));
      }
      continue;
    }
    const string key = op ? op->inputs[int(s.key)].name : cd::interfaceKey(s.key);
    const cd::SocketType &socket = *sockets.socket_of(s.type);
    const cd::GraphValue v = node ? graph.literalValue(*node, view(key), socket) : socket.defaultValue;
    values.append(detail::value_of(v.toProp(), table_, s.type));
    if (op && op->fn == proc::add_list_entry) {
      const proc::ListType &list = *table_.type(op->outputs[0].type)->list;
      const proc::Value &value = values.last();
      if (list.key >= 0 && list.fields[list.key].name == key && value.i == 0 && value.s.size() == 0) {
        kept_[d].keyless.append(
            detail::Note{def.nodes[s.at].id, string("input ") + key +
                                                 ": the entry has no key, so its ids and random picks depend on its "
                                                 "place in the list"});
      }
    }
  }
  return true;
}

/* What the root's inputs are when nobody says a value: the interface's defaults. */
bool ProcBridge::collect_inputs(const detail::ProcSockets &sockets)
{
  const cd::GraphDef &root = *kept_[out_.program.root].graph;
  const proc::Definition &def = out_.program.defs[out_.program.root];
  out_.values.inputs.clear();
  for (size_t i = 0; i < def.ins.size(); i++) {
    const proc::InterfaceSocket &in = def.ins[i];
    if (!table_.has_literal(in.type)) {
      out_.values.inputs.append(proc::Value());
      continue;
    }
    const cd::SocketType &socket = *sockets.socket_of(in.type);
    cd::GraphValue v = socket.defaultValue;
    const int index = input_index(root, in.id);
    const bool given = index >= 0 && cd::usableInterfaceDefault(root, index, socket, v) != nullptr;
    if (!given && !check_default(out_.program.root, in.id)) {
      return false;
    }
    out_.values.inputs.append(!given && out_.layout.root_accepts_none[i] ? proc::Value() :
                                                                           detail::value_of(v.toProp(), table_, in.type));
  }
  return true;
}

bool ProcBridge::collect_values(const detail::ProcSockets &sockets)
{
  for (int d : out_.layout.order) {
    Kept &k = kept_[d];
    Vector<uint64_t> inner;
    for (const proc::Node &n : out_.program.defs[d].nodes) {
      if (n.group >= 0) {
        inner.append(kept_[n.group].graph->contentVersion());
      }
    }
    bool inner_moved = inner.size() != k.values_inner.size();
    for (size_t i = 0; i < inner.size() && !inner_moved; i++) {
      inner_moved = inner[i] != k.values_inner[i];
    }
    const uint64_t content = k.graph->contentVersion();
    if (!k.collected || (k.values_content != content && counts_as(ProcReason::OwnContent)) ||
        (inner_moved && counts_as(ProcReason::InnerContent)) ||
        (k.values_stale && counts_as(ProcReason::NewText)))
    {
      run_stale_ = true;
      k.collected = collect(d, sockets);
      if (!k.collected) {
        return false; /* and the next translation tries again */
      }
      counts_.values_collected++;
    }
    else if (k.values_stale) {
      /* without ProcReason::NewText: the old values, made to fit */
      Vector<proc::ValueSlot> slots;
      proc::value_slots(out_.program, table_, d, slots);
      Vector<proc::Value, 1> &values = out_.values.defs[d];
      values.resize(slots.size());
      for (size_t i = 0; i < slots.size(); i++) {
        values[i] = values[i].type == slots[i].type ? values[i] : zero(slots[i].type);
      }
    }
    k.values_content = content;
    k.values_inner = std::move(inner);
    k.values_stale = false;
  }
  for (int d : reached_) {
    for (const detail::Note &n : kept_[d].keyless) {
      warnings_.append(ProcPlace{kept_[d].block, out_.program.defs[d].label, n.node, n.message});
    }
  }
  return true;
}

/* ---- snapshots ---- */

/* Makes the rows or the grid again if the block's content differs. */
void ProcBridge::read_block(KeptSnapshot &s, const ProcSnapshotKind &kind, const void *data)
{
  const proc::Hash128 none, stamp = kind.stamp ? kind.stamp(data) : none;
  const bool known = s.content != none;
  const bool same_stamp = known && stamp != none && stamp == s.stamp && data == s.data;
  s.stamp_wrong = false;
  if (same_stamp || (known && stamp != none && !counts_as(ProcReason::SnapshotStamp))) {
    s.stamp_wrong = check_stamps_ && kind.content(data) != s.content;
    return;
  }
  const proc::Hash128 content = kind.content(data);
  counts_.blocks_hashed++;
  s.data = data;
  s.stamp = stamp;
  if (known && (content == s.content || !counts_as(ProcReason::SnapshotContent))) {
    return;
  }
  s.content = content;
  s.rows.clear();
  s.grid = proc::GridPtr();
  s.why = string();
  if (table_.type(s.type)->kind == proc::TypeKind::Grid) {
    s.grid = kind.read_grid(data, s.why);
    s.ok = bool(s.grid);
  }
  else {
    s.ok = kind.read(data, s.rows, s.why);
  }
  counts_.snapshots_made++;
}

/* The snapshot or the grid of a block. */
ProcBridge::KeptSnapshot &ProcBridge::snapshot(proc::TypeId type, cd::BlockId block)
{
  int at = -1;
  for (int i = 0; i < int(kept_snapshots_.size()); i++) {
    if (kept_snapshots_[i].type == type && kept_snapshots_[i].block == block) {
      at = i;
    }
  }
  if (at < 0) {
    at = int(kept_snapshots_.size());
    kept_snapshots_.append(KeptSnapshot{type, block});
  }
  KeptSnapshot &s = kept_snapshots_[at];
  if (s.round == counts_.translations) {
    return s;
  }
  s.round = counts_.translations;
  const proc::TypeDef &def = *table_.type(type);
  const bool grid = def.kind == proc::TypeKind::Grid;
  const ProcSnapshotKind *kind = snapshots_.find(def.name);
  const cd::BlockHandle h = block.isNull() ? cd::BlockHandle() : lib_.find(block);
  const cd::Datablock *record = lib_.get(h);
  const void *data = record ? lib_.data(h) : nullptr;
  if (!kind || !data || record->type() != cd::TypeId::of(view(kind->block))) {
    s = KeptSnapshot{type, block, counts_.translations};
    if (kind && grid && block.isNull()) {
      s.ok = true; /* the grid without samples */
      s.content = proc::empty_grid_hash();
      return s;
    }
    s.why = !kind             ? string("nothing says how a value of type ") + def.name + " is made" :
            block.isNull()    ? string("no block is set") :
            !data             ? string("the block is gone") :
                                string("the block isn't a ") + kind->block;
    return s;
  }
  read_block(s, *kind, data);
  return s;
}

bool ProcBridge::take_snapshots()
{
  for (int d : out_.layout.order) {
    for (Pointer &p : kept_[d].pointers) {
      proc::Value &value = out_.values.defs[d][p.slot];
      const proc::Node &n = *proc::find_node(out_.program.defs[d], p.node);
      const string &name = table_.op(n.op)->params[p.param].name;
      const cd::GraphNode *node = kept_[d].graph->node(cd::NodeId{p.node});
      const cd::BlockId block = node ? node->blockTarget(view(name)) : cd::BlockId();
      const KeptSnapshot &s = snapshot(value.type, block);
      if (s.stamp_wrong) {
        return fail(Code::Stamp, d, p.node,
                    string("parameter ") + name + ": the block's content is another one, and its stamp is the same");
      }
      if (!s.ok) {
        return fail(Code::Snapshot, d, p.node, string("parameter ") + name + ": " + s.why);
      }
      if (!p.read || !(p.block == block) || !(p.content == s.content)) {
        if (table_.type(value.type)->kind == proc::TypeKind::Grid) {
          value = proc::grid_value(value.type, s.grid);
        }
        else {
          value.rows = s.rows;
        }
        p.block = block;
        p.content = s.content;
        p.read = true;
        run_stale_ = true;
      }
    }
  }
  return true;
}

/* ---- all of it ---- */

/* The definitions that the checked program doesn't use. */
void ProcBridge::forget_unreached()
{
  for (int d = 0; d < int(kept_.size()); d++) {
    if (kept_[d].round == counts_.translations || kept_[d].block.isNull()) {
      continue;
    }
    index_.remove(kept_[d].block);
    kept_[d] = Kept();
    out_.program.defs[d] = proc::Definition();
    out_.values.defs[d].clear();
    out_.blocks[d] = cd::BlockId();
    texts_[d] = proc::DefinitionText();
    free_.append(d);
  }
}

bool ProcBridge::translate(cd::BlockHandle root)
{
  counts_.translations++;
  error_ = ProcError();
  warnings_.clear();
  if (!walk(root) || !check()) {
    return false;
  }
  forget_unreached();
  for (int d : out_.layout.order) {
    Kept &k = kept_[d];
    if (k.text_stale) {
      texts_[d] = proc::write_definition(out_.program.defs[d], table_);
      k.text_stale = false;
      k.values_stale = true;
      counts_.texts_made++;
    }
  }
  const detail::ProcSockets sockets(kept_[out_.program.root].graph->runtime().ext<cd::SocketTypeRegistry>(), table_);
  if (!collect_values(sockets)) {
    return false;
  }
  if (!collect_inputs(sockets) || !take_snapshots()) {
    return false;
  }
  for (int i = int(kept_snapshots_.size()) - 1; i >= 0; i--) {
    if (kept_snapshots_[i].round != counts_.translations) {
      kept_snapshots_.remove_at(i);
    }
  }
  proc::Error e;
  if (!proc::check_values(out_.program, table_, out_.layout, out_.values, e)) {
    return fail(e);
  }
  if (graph_stale_) {
    out_.graph = proc::assemble(out_.program, table_, out_.layout, texts_);
  }
  if (graph_stale_ || run_stale_) {
    out_.run = proc::write_values(out_.program, table_, out_.layout, out_.values, out_.graph.hash);
  }
  graph_stale_ = run_stale_ = false;
  return true;
}

ProcError run_error(const cd::Library &lib, const ProcGraph &graph, const proc::Error &error)
{
  const int def = error.def >= 0 ? error.def : graph.program.root;
  ProcError out;
  out.code = Code::Run;
  out.ir = error.code;
  out.block = graph.blocks[def];
  out.graph = graph.program.defs[def].label;
  out.node = error.node;
  out.message = error.message;
  out.row = error.row;
  const cd::GraphDef *block = cd::graphDefOf(lib, lib.find(out.block));
  if (error.node == 0 && error.def >= 0 && graph.program.defs[def].is_script && block && block->nodeCount() > 0) {
    out.node = block->nodeAt(0)->id().value; /* the IR has no node there */
  }
  return out;
}

bool same_error(const ProcError &a, const ProcError &b)
{
  return a.code == b.code && a.ir == b.ir && a.block == b.block && a.node == b.node && a.message == b.message &&
         a.row == b.row;
}

bool translate_proc_graph(const cd::Library &lib, cd::BlockHandle root, const proc::OpTable &table,
                          const proc::Limits &limits, ProcGraph &out, ProcError &error, const ProcSnapshots &snapshots,
                          Vector<ProcPlace> *warnings)
{
  ProcBridge bridge(lib, table, snapshots, limits);
  const bool ok = bridge.translate(root);
  error = bridge.error();
  if (warnings) {
    *warnings = bridge.warnings();
  }
  out = bridge.take();
  return ok;
}

} // namespace ubertopo::dcc
