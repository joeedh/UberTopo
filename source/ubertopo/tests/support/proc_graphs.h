#pragma once

/* Random graphs of proc_elements.h's ops, and the comparison of an evaluator's run with the
 * reference's. */

#include "proc_reference.h"

namespace ubertopo::test {

/** Which id of the evaluator stands for which of the reference. Kept over the runs of a graph, so it
 * also fails when an id is stable in one of the two and not in the other. */
class IdMatch {
public:
  IdMatch()
  {
    for (int i = 0; i < 8; i++) {
      same(document_id(i), document_id(i));
    }
  }
  bool same(PersistentId a, PersistentId b)
  {
    if (a == PersistentId() || b == PersistentId()) {
      return a == b;
    }
    return to_.emplace(a, b).first->second == b && from_.emplace(b, a).first->second == a;
  }

private:
  std::map<PersistentId, PersistentId> to_, from_;
};

/** Compares @p d, a value in the instance whose group nodes are @p path, with the reference's. */
inline bool same_value(const Datum &d, const NodePath &path, int depth, const Val &want, IdMatch &match)
{
  const Val got = element_table().val(d);
  if (got.kind != want.kind || got.n != want.n || got.items.size() != want.items.size()) {
    return false;
  }
  /* as it would be in the root */
  auto full = [&](PersistentId id) {
    if (!(id == PersistentId())) {
      for (int level = d.book().level(id); level > 0 && level <= depth; level--) {
        id = complete_id(path[level - 1], id);
      }
    }
    return id;
  };
  for (size_t i = 0; i < got.items.size(); i++) {
    const Element &a = got.items[i], &b = want.items[i];
    if (a.geo != b.geo || !match.same(full(a.id), b.id) || !match.same(full(a.other), b.other)) {
      return false;
    }
  }
  return match.same(full(got.ref), want.ref);
}

/** A graph with its values, both states and the cache. */
struct RandomGraph {
  Program program;
  Layout layout;
  RunValues values;
  RunOptions options;
  Cache cache;
  State state;
  std::map<std::string, Val> reference_state;
  IdMatch match;
  Features features;
  RunStats stats;

  /** Runs both, and says where they differ; empty if nowhere. */
  std::string run()
  {
    const ElementTable &t = element_table();
    RunResult r;
    const bool ok = proc::run(program, t.table, layout, values, state, cache, options, r);
    Reference reference(program, layout, values, &features);
    reference.run(reference_state);
    stats.op_runs += r.stats.op_runs;
    stats.cache_hits += r.stats.cache_hits;
    stats.renames.completed += r.stats.renames.completed;
    stats.renames.changed_back += r.stats.renames.changed_back;
    if (r.stats.renames.completed > 0) {
      features.insert("an id completed on leaving a group");
    }
    if (r.stats.renames.changed_back > 0) {
      features.insert("an id changed back on entering its group");
    }
    if (ok != reference.failed.empty()) {
      return ok ? "the reference has an error: " + reference.failed
                : std::string("an error: ") + r.error.describe().c_str();
    }
    if (!ok && reference.failed != r.error.instance.c_str()) {
      return "errors at different nodes: " + reference.failed + " and " + r.error.instance.c_str();
    }
    for (size_t i = 0; ok && i < r.outputs.size(); i++) {
      if (!same_value(r.outputs[i], NodePath(), 0, reference.outputs[i], match)) {
        return "output " + std::to_string(i);
      }
    }
    if (r.state.entries.size() != reference.state.size()) {
      return "the number of states";
    }
    for (const StateEntry &e : r.state.entries) {
      const auto want = reference.state.find(path_text(e.path).c_str());
      if (want == reference.state.end() ||
          !same_value(e.value, e.path, int(e.path.size()) - 1, want->second, match)) {
        return std::string("the state of ") + path_text(e.path).c_str();
      }
    }
    /* the next run gets it as a file would give it */
    Error error;
    const string text = write_state(t.table, r.state);
    if (!read_state(view(text), t.table, Limits(), state, error)) {
      return std::string("the state can't be read: ") + error.describe().c_str();
    }
    if (!(hash_state(state) == hash_state(r.state)) || !(write_state(t.table, state) == text)) {
      return "the state changed in its text";
    }
    reference_state = std::move(reference.state);
    return {};
  }
};

class GraphMaker {
public:
  GraphMaker(RandomGraph &out, Random &rng) : g_(out), p_(out.program), rng_(rng) {}

  void make()
  {
    const int groups = 1 + rng_.below(4);
    for (int i = 0; i < groups; i++) {
      add_definition(false);
      if (rng_.below(3) == 0) {
        Definition copy = p_.defs[rng_.below(int(p_.defs.size()))];
        p_.defs.append(std::move(copy));
      }
    }
    add_definition(true);
    p_.root = int(p_.defs.size()) - 1;
    UT_CHECK(check_from(p_.root, g_.layout));
    g_.values.defs.resize(p_.defs.size());
    change_values(1);
  }

  /** Gives every value a new one with a chance of 1 in @p one_in. */
  void change_values(int one_in)
  {
    for (int d : g_.layout.order) {
      Vector<ValueSlot> slots;
      value_slots(p_, t_.table, d, slots);
      Vector<Value, 1> &values = g_.values.defs[d];
      const bool fresh = values.size() != slots.size();
      if (fresh) {
        values.clear();
        values.resize(slots.size());
      }
      for (size_t i = 0; i < slots.size(); i++) {
        if (fresh || rng_.below(one_in) == 0) {
          values[i] = value(slots[i].type);
        }
      }
    }
    const Definition &root = p_.defs[p_.root];
    const bool fresh = g_.values.inputs.size() != root.ins.size();
    if (fresh) {
      g_.values.inputs.resize(root.ins.size());
    }
    for (size_t i = 0; i < root.ins.size(); i++) {
      if (fresh || rng_.below(one_in) == 0) {
        g_.values.inputs[i] = g_.layout.root_accepts_none[i] && rng_.below(3) == 0 ? Value() : value(kFloat);
      }
    }
  }

  /** Lets a group node use a copy of its definition, or changes one link. */
  void change_graph()
  {
    const Program before = p_;
    Definition &d = p_.defs[g_.layout.order[rng_.below(int(g_.layout.order.size()))]];
    if (d.nodes.size() == 0) {
      return;
    }
    Node &n = d.nodes[rng_.below(int(d.nodes.size()))];
    if (n.group >= 0) {
      for (size_t i = 0; i < p_.defs.size(); i++) {
        if (int(i) != n.group && p_.defs[i].label == p_.defs[n.group].label) {
          n.group = int(i);
          g_.features.insert("a group node that gets another definition between runs");
          break;
        }
      }
    }
    else if (!relink(d, n)) {
      return;
    }
    Layout layout;
    if (!check_from(p_.root, layout)) {
      p_ = before;
      return;
    }
    g_.layout = std::move(layout);
    change_values(1000);
  }

private:
  struct Socket {
    Source source;
    char kind;
    bool used = false;
  };

  Value value(TypeId type)
  {
    Value v;
    v.type = type;
    v.b = rng_.below(2) != 0;
    v.i = rng_.below(4);
    v.f[0] = double(rng_.below(4));
    if (type == t_.rows) {
      const int first = rng_.below(3);
      for (int i = 1 + rng_.below(3); i > 0; i--) {
        v.rows.append(SnapshotRow{document_id(first + i), {double(rng_.below(4)) / 8, 0, 0, 0}});
      }
    }
    return v;
  }

  bool check_from(int def, Layout &layout)
  {
    p_.root = def;
    Error error;
    layout = Layout();
    return check(p_, t_.table, Limits(), layout, error);
  }

  void collect(const Definition &d, std::vector<Socket> &out) const
  {
    for (const InterfaceSocket &s : d.ins) {
      out.push_back({Source::in(s.id), t_.kind(s.type)});
    }
    for (const Node &n : d.nodes) {
      if (n.group >= 0) {
        for (const InterfaceSocket &s : p_.defs[n.group].outs) {
          out.push_back({Source::node(n.id, s.id), t_.kind(s.type)});
        }
        continue;
      }
      const OpDef &op = *t_.table.op(n.op);
      for (size_t i = 0; i < op.outputs.size(); i++) {
        if (op.outputs[i].type != kPair) {
          out.push_back({Source::node(n.id, int64_t(i)), t_.kind(op.outputs[i].type)});
        }
      }
    }
  }

  /* Links a random input of the node to any output of the definition, its own included. */
  bool relink(Definition &d, Node &n)
  {
    if (n.inputs.size() == 0) {
      return false;
    }
    const int i = rng_.below(int(n.inputs.size()));
    const TypeId type = n.group >= 0 ? p_.defs[n.group].ins[i].type : t_.table.op(n.op)->inputs[i].type;
    if (type == kPair) {
      return false;
    }
    std::vector<Socket> all, fitting;
    collect(d, all);
    for (const Socket &s : all) {
      if (s.kind == t_.kind(type)) {
        fitting.push_back(s);
      }
    }
    /* In half of the cases, pick one of the node's own, if the node has any. */
    std::vector<Socket> own;
    for (const Socket &s : fitting) {
      if (s.source.kind == Source::Kind::Node && s.source.id == n.id) {
        own.push_back(s);
      }
    }
    if (fitting.empty() || rng_.below(6) == 0) {
      n.inputs[i].source = Source::none();
      return true;
    }
    const std::vector<Socket> &from = !own.empty() && rng_.below(2) ? own : fitting;
    n.inputs[i].source = from[size_t(rng_.below(int(from.size())))].source;
    return true;
  }

  /* Small, so that nodes of different definitions often have the same. */
  int64_t new_id()
  {
    while (true) {
      const int64_t id = 1 + rng_.below(int(def_.nodes.size()) + 2);
      if (!find_id(id)) {
        return id;
      }
    }
  }
  bool find_id(int64_t id) const
  {
    for (const Node &n : def_.nodes) {
      if (n.id == id) {
        return true;
      }
    }
    return false;
  }

  /* An output of the kind, most often one that nothing uses yet; makes a node if there is none. */
  Source want(char kind)
  {
    std::vector<Socket *> fitting, unused;
    for (Socket &s : sources_) {
      if (s.kind == kind) {
        fitting.push_back(&s);
        if (!s.used) {
          unused.push_back(&s);
        }
      }
    }
    if (kind == 'n' && rng_.below(int(fitting.size()) + 1) == 0) {
      return Source::value();
    }
    if (kind == 'c' && fitting.empty() && rng_.below(2)) {
      return Source::value();
    }
    if (fitting.empty()) {
      add_op(kind == 'c' ? "t.odd" : kind == 'b' ? "t.box" : kind == 'p' ? "t.points" : "t.pick");
      return want(kind);
    }
    const std::vector<Socket *> &from = !unused.empty() && rng_.below(4) ? unused : fitting;
    Socket &s = *from[size_t(rng_.below(int(from.size())))];
    s.used = true;
    return s.source;
  }

  void append(Node node)
  {
    add_sources(node);
    def_.nodes.append(std::move(node));
  }

  void add_sources(const Node &node)
  {
    if (node.op >= 0) {
      const OpDef &op = *t_.table.op(node.op);
      for (size_t i = 0; i < op.outputs.size(); i++) {
        if (op.outputs[i].type != kPair) {
          sources_.push_back({Source::node(node.id, int64_t(i)), t_.kind(op.outputs[i].type)});
        }
      }
    }
    else {
      for (const InterfaceSocket &s : p_.defs[node.group].outs) {
        sources_.push_back({Source::node(node.id, s.id), t_.kind(s.type)});
      }
    }
  }

  void add_op(const char *name)
  {
    Node node;
    node.op = t_.table.find_op(name);
    const OpDef &op = *t_.table.op(node.op);
    for (size_t i = 0; i < op.inputs.size(); i++) {
      const bool none = op.inputs[i].optional && rng_.below(3) == 0;
      node.inputs.append(Input{int64_t(i), none ? Source::none() : want(t_.kind(op.inputs[i].type))});
    }
    node.id = new_id();
    append(std::move(node));
  }

  void add_group()
  {
    Node node;
    node.group = rng_.below(int(p_.defs.size()));
    for (const InterfaceSocket &s : p_.defs[node.group].ins) {
      node.inputs.append(Input{s.id, want(t_.kind(s.type))});
    }
    node.id = new_id();
    const Definition &group = p_.defs[node.group];
    /* a loop through a feedback pair beside the group */
    for (size_t i = 0; i < group.ins.size() && rng_.below(3) == 0; i++) {
      for (const InterfaceSocket &out : group.outs) {
        if (out.type == group.ins[i].type && t_.kind(out.type) != 'n') {
          const int at = int(def_.nodes.size());
          def_.nodes.append(node); /* keeps its id free */
          const Source back = Source::node(node.id, out.id);
          node.inputs[i].source = add_feedback(t_.kind(out.type), &back);
          def_.nodes[at] = def_.nodes[int(def_.nodes.size()) - 1];
          def_.nodes.resize(def_.nodes.size() - 1);
          i = group.ins.size();
          break;
        }
      }
    }
    append(std::move(node));
  }

  /* Gives the read's value. Without @p back the write gets its source at the end. */
  Source add_feedback(char kind, const Source *back = nullptr)
  {
    const string type = t_.table.type(t_.type(kind))->name;
    Node read, write;
    read.op = t_.table.find_op((std::string("feedback.read.") + type.c_str()).c_str());
    write.op = t_.table.find_op((std::string("feedback.write.") + type.c_str()).c_str());
    read.inputs.append(Input{0, want(kind)});
    read.id = new_id();
    write.inputs.append(Input{0, Source::node(read.id, 1)});
    const Source value = Source::node(read.id, 0);
    write.inputs.append(Input{1, back ? *back : value});
    append(std::move(read));
    write.id = new_id();
    append(std::move(write));
    return value;
  }

  void add_definition(bool root)
  {
    def_ = Definition();
    sources_.clear();
    const char kinds[] = {'b', 'b', 'p', 'p', 'r', 'n'};
    const int index = int(p_.defs.size());
    int ins = rng_.below(root ? 2 : 4);
    if (!root && index > 0 && rng_.below(3) == 0) {
      /* another one with more in it, such as a use of the first: equal NodeIds at two depths */
      def_ = p_.defs[rng_.below(index)];
      def_.outs = {};
      def_.results = {};
      for (const InterfaceSocket &s : def_.ins) {
        sources_.push_back({Source::in(s.id), t_.kind(s.type)});
      }
      for (const Node &n : def_.nodes) {
        add_sources(n);
      }
      ins = 0;
    }
    def_.label = ("g" + std::to_string(index)).c_str();
    for (int i = ins; i > 0; i--) {
      const char kind = root ? 'n' : kinds[rng_.below(6)];
      const int64_t id = 100 + int64_t(def_.ins.size());
      def_.ins.append(InterfaceSocket{id, t_.type(kind), "in"});
      sources_.push_back({Source::in(id), kind});
    }
    const char *const ops[] = {"t.box",     "t.points",    "t.document",    "t.extrude",  "t.extrude",   "t.extrude",
                               "t.cut",     "t.move",      "t.offset",      "t.pick",     "t.look",      "t.link",
                               "t.place",   "t.place",     "t.merge",       "t.join",     "t.join_points", "t.follow",
                               "t.follow",  "t.blend",     "t.add",         "t.count",    "t.num",
                               "switch.body", "switch.points", "switch.ref", "switch.float"};
    for (int i = (root ? 6 : 3) + rng_.below(root ? 9 : 5); i > 0; i--) {
      const int what = rng_.below(8);
      if (what < (root ? 4 : 3) && p_.defs.size() > 0) {
        add_group();
      }
      else if (what == 4 && rng_.below(2)) {
        const char some[] = {'b', 'b', 'p', 'p', 'r', 'n'};
        add_feedback(some[rng_.below(6)]);
      }
      else {
        add_op(ops[rng_.below(int(std::size(ops)))]);
      }
    }
    const char out_kinds[] = {'b', 'b', 'b', 'p', 'p', 'r', 'n'};
    std::vector<char> outs;
    for (int i = (root ? 3 : 1) + rng_.below(3); i > 0; i--) {
      outs.push_back(out_kinds[rng_.below(7)]);
    }
    for (const InterfaceSocket &s : def_.ins) {
      if (!root && t_.kind(s.type) != 'n' && rng_.below(2)) {
        outs.push_back(t_.kind(s.type)); /* so that it can come back */
      }
    }
    for (const char kind : outs) {
      const Source source = want(kind);
      const int64_t id = 200 + int64_t(def_.outs.size());
      def_.outs.append(InterfaceSocket{id, t_.type(kind), "out"});
      def_.results.append(Input{id, source});
    }
    p_.defs.append(def_);

    /* links back, into group nodes for the most part, where the result is still without a cycle */
    Layout layout;
    UT_CHECK(check_from(index, layout));
    for (int i = 0; i < int(def_.nodes.size()); i++) {
      const Node &made = p_.defs[index].nodes[i];
      const OpDef *op = made.op >= 0 ? t_.table.op(made.op) : nullptr;
      const bool write = op && op->role == OpRole::FeedbackWrite;
      for (int tries = write ? 3 : !op ? 3 : rng_.below(5) == 0; tries > 0; tries--) {
        const Definition before = p_.defs[index];
        if (!relink(p_.defs[index], p_.defs[index].nodes[i]) || !check_from(index, layout)) {
          p_.defs[index] = before;
        }
      }
    }
    UT_CHECK(check_from(index, layout));
  }

  const ElementTable &t_ = element_table();
  RandomGraph &g_;
  Program &p_;
  Random &rng_;
  Definition def_;
  std::vector<Socket> sources_;
};

} // namespace ubertopo::test
