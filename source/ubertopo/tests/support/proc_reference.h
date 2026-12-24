#pragma once

/* The reference for proc's evaluator, as simple as it can be: it recurses, caches nothing between
 * nodes, and an id is a hash of the whole path of the node that made it, from the root. So it has no
 * use for levels, and an id never changes on its way. Results are remembered during one run, by
 * path, since a graph can use one many times. */

#include "proc_elements.h"

namespace ubertopo::test {

class Reference {
public:
  Reference(const Program &program, const Layout &layout, const RunValues &values, Features *features)
      : program_(program), values_(values), features_(features)
  {
    for (int d : layout.order) {
      Vector<ValueSlot> slots;
      value_slots(program, t_.table, d, slots);
      for (size_t i = 0; i < slots.size(); i++) {
        slots_[{d, int(slots[i].kind), slots[i].at, slots[i].key}] = &values.defs[d][i];
      }
    }
  }

  std::vector<Val> outputs;
  /** By path. */
  std::map<std::string, Val> state;
  /** The path of the node that failed, or empty. */
  std::string failed;

  void run(const std::map<std::string, Val> &before)
  {
    before_ = &before;
    Instance root;
    root.def = program_.root;
    const Definition &d = program_.defs[root.def];
    for (size_t i = 0; i < d.results.size(); i++) {
      outputs.push_back(pull(root, d.results[i].source, ValueSlot::Kind::Result, int(i), d.results[i].key));
    }
    for (size_t i = 0; i < reads_.size() && failed.empty(); i++) {
      const Read r = reads_[i]; /* pull() may add more */
      const Definition &at = program_.defs[r.instance.def];
      for (size_t n = 0; n < at.nodes.size(); n++) {
        const Node &w = at.nodes[n];
        if (w.op >= 0 && t_.table.op(w.op)->role == OpRole::FeedbackWrite && w.inputs[0].source.id == r.node) {
          state[r.path] = pull(r.instance, w.inputs[1].source, ValueSlot::Kind::Input, int(n), 1);
        }
      }
    }
    for (const auto &[path, v] : before) {
      if (!state.count(path) && exists(path, v.kind)) {
        state[path] = v;
        saw("state of a read that wasn't evaluated");
      }
    }
    if (!failed.empty()) {
      state = before;
      saw("a run that ends with an error");
    }
    count_uses();
  }

private:
  struct Instance {
    int def = 0;
    int depth = 0;
    std::string path; /* "30/9/" */
    const Instance *up = nullptr;
    const Node *node = nullptr;
    int node_index = 0;
  };
  struct Read {
    Instance instance;
    int64_t node = 0;
    std::string path;
  };

  void saw(const char *feature)
  {
    if (features_) {
      features_->insert(feature);
    }
  }

  Val pull(const Instance &at, const Source &s, ValueSlot::Kind kind, int index, int64_t key)
  {
    const Definition &d = program_.defs[at.def];
    if (!failed.empty() || s.kind == Source::Kind::None) {
      return Val();
    }
    if (s.kind == Source::Kind::Value) {
      return literal(*slots_.at({at.def, int(kind), index, key}));
    }
    if (s.kind == Source::Kind::In) {
      const int i = int(find_socket(d.ins, s.id) - d.ins.data());
      if (!at.up) {
        return literal(values_.inputs[i]);
      }
      const Source &outer = at.node->inputs[i].source;
      if (outer.kind == Source::Kind::Node && outer.id == at.node->id) {
        saw("a group's output feeds its own input");
      }
      return pull(*at.up, outer, ValueSlot::Kind::Input, at.node_index, at.node->inputs[i].key);
    }
    const Node &n = *find_node(d, s.id);
    const int index_of_node = int(&n - d.nodes.data());
    const std::string path = at.path + std::to_string(n.id);
    if (n.group < 0) {
      return op(at, n, index_of_node, path)[size_t(s.output)];
    }
    const std::string memo = path + "." + std::to_string(s.output);
    if (auto known = done_.find(memo); known != done_.end()) {
      return known->second[0];
    }
    auto inner = instances_.emplace(path, Instance()).first;
    inner->second = Instance{n.group, at.depth + 1, path + "/", keep(at), &n, index_of_node};
    const Definition &g = program_.defs[n.group];
    const int o = int(find_socket(g.outs, s.output) - g.outs.data());
    if (g.results[o].source.kind == Source::Kind::In) {
      saw("an input goes straight to an output");
    }
    Val v = pull(inner->second, g.results[o].source, ValueSlot::Kind::Result, o, g.results[o].key);
    done_[memo] = {v};
    return v;
  }

  std::vector<Val> op(const Instance &at, const Node &n, int index, const std::string &path)
  {
    if (auto known = done_.find(path); known != done_.end()) {
      return known->second;
    }
    const OpDef &op = *t_.table.op(n.op);
    depth_used_[at.def].insert(at.depth);
    paths_used_[at.def].insert(at.path);
    if (at.depth >= 2) {
      saw("a group in a group");
    }
    std::vector<Val> out;
    if (op.role == OpRole::FeedbackRead) {
      saw(at.depth ? "feedback in a group" : "feedback in the root");
      const auto kept = before_->find(path);
      if (kept != before_->end() && kept->second.kind == t_.kind(op.outputs[0].type)) {
        saw("state of the run before");
        out.push_back(kept->second);
      }
      else {
        out.push_back(pull(at, n.inputs[0].source, ValueSlot::Kind::Input, index, 0));
      }
      reads_.push_back(Read{at, n.id, path});
    }
    else if (op.role == OpRole::Switch) {
      const Val choice = pull(at, n.inputs[0].source, ValueSlot::Kind::Input, index, 0);
      const int side = choice.n != 0 ? 2 : 1;
      saw(side == 2 ? "a switch that takes yes" : "a switch that takes no");
      if (at.depth && n.inputs[0].source.kind != Source::Kind::Value) {
        saw("a switch in a group with a computed choice");
      }
      out.push_back(pull(at, n.inputs[side].source, ValueSlot::Kind::Input, index, side));
    }
    else {
      out = run_op(at, n, op, index, path);
    }
    done_[path] = out;
    return out;
  }

  std::vector<Val> run_op(const Instance &at, const Node &n, const OpDef &op, int index, const std::string &path)
  {
    const KernelDef *def = nullptr;
    for (const KernelDef &k : kKernels) {
      if (view(op.name) == k.name) {
        def = &k;
      }
    }
    Kernel k;
    k.features = features_;
    for (size_t i = 0; i < n.inputs.size(); i++) {
      k.in.push_back(pull(at, n.inputs[i].source, ValueSlot::Kind::Input, index, int64_t(i)));
      if (n.inputs[i].source.kind == Source::Kind::None) {
        saw("none");
      }
    }
    if (!failed.empty()) {
      return {Val(), Val()};
    }
    k.snapshot = slots_.at({at.def, int(ValueSlot::Kind::Param), index, 0});
    k.v = k.snapshot->i;
    k.make = [&](const char *what, uint64_t i, PersistentId a, PersistentId b) {
      return ident::derive(ident::tag::TestOnly, std::string_view(path), what, i, a, b);
    };
    def->run(k);
    if (!k.error.empty()) {
      failed = path;
    }
    std::vector<Val> out;
    for (int i = 0; def->out[i]; i++) {
      k.out[i].kind = def->out[i];
      out.push_back(k.out[i]);
    }
    return out;
  }

  Val literal(const Value &v) const
  {
    Val out;
    if (!v.is_none()) {
      out.kind = v.type == kBool ? 'c' : 'n';
      out.n = v.type == kBool ? double(v.b) : v.f[0];
    }
    return out;
  }

  /* A copy that stays where it is: map nodes don't move. */
  const Instance *keep(const Instance &at)
  {
    return &kept_.emplace(at.path, at).first->second;
  }

  bool exists(const std::string &path, char kind) const
  {
    int def = program_.root;
    for (size_t at = 0;;) {
      const size_t slash = path.find('/', at);
      const Node *n = find_node(program_.defs[def], std::stoll(path.substr(at, slash - at)));
      if (!n) {
        return false;
      }
      if (slash == std::string::npos) {
        const OpDef *op = t_.table.op(n->op);
        return op && op->role == OpRole::FeedbackRead && t_.kind(op->outputs[0].type) == kind;
      }
      if (n->group < 0) {
        return false;
      }
      def = n->group;
      at = slash + 1;
    }
  }

  void count_uses()
  {
    for (const auto &[def, paths] : paths_used_) {
      if (paths.size() > 1) {
        saw("one definition used several times");
      }
      if (depth_used_[def].size() > 1) {
        saw("one definition used at two depths");
      }
      for (const auto &[other, others] : paths_used_) {
        if (other < def && view(program_.defs[def].label) == view(program_.defs[other].label)) {
          saw("a duplicated definition beside its original"); /* a duplicate has the original's label */
        }
      }
    }
  }

  const ElementTable &t_ = element_table();
  const Program &program_;
  const RunValues &values_;
  Features *features_;
  std::map<std::tuple<int, int, int, int64_t>, const Value *> slots_;
  const std::map<std::string, Val> *before_ = nullptr;
  std::map<std::string, std::vector<Val>> done_;
  std::map<std::string, Instance> instances_, kept_;
  std::vector<Read> reads_;
  std::map<int, std::set<int>> depth_used_;
  std::map<int, std::set<std::string>> paths_used_;
};

} // namespace ubertopo::test
