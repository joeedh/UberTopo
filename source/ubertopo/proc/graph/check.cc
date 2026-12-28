/* check(): is a program one that can be written and run? */

#include "ubertopo/proc/graph/row_groups.h"
#include "ubertopo/proc/graph/script.h"

#include <algorithm>

namespace ubertopo::proc {

namespace {

int compare_ids(int64_t a, int64_t b)
{
  return a < b ? -1 : a > b ? 1 : 0;
}

/* Sorting moves whole nodes, and a program read from a text is in order already. */
template <typename V, typename Key> void sort_by(V &items, Key key)
{
  bool sorted = true;
  for (size_t i = 1; i < items.size() && sorted; i++) {
    sorted = key(items[i - 1]) <= key(items[i]);
  }
  if (!sorted) {
    items.sort([&](const auto &a, const auto &b) { return compare_ids(key(a), key(b)); });
  }
}

template <typename V, typename Key> int find_sorted(const V &items, int64_t id, Key key)
{
  int lo = 0, hi = int(items.size());
  while (lo < hi) {
    const int mid = lo + (hi - lo) / 2;
    if (key(items[mid]) < id) {
      lo = mid + 1;
    }
    else {
      hi = mid;
    }
  }
  return lo < int(items.size()) && key(items[lo]) == id ? lo : -1;
}

int64_t id_of(const Node &n)
{
  return n.id;
}
int64_t id_of(const InterfaceSocket &s)
{
  return s.id;
}

int find_socket_index(const Vector<InterfaceSocket, 1> &sockets, int64_t id)
{
  return find_sorted(sockets, id, [](const InterfaceSocket &s) { return id_of(s); });
}
int find_node_index(const Definition &def, int64_t id)
{
  return find_sorted(def.nodes, id, [](const Node &n) { return id_of(n); });
}

/* What check_definition learns about a definition, for those that use it. */
struct DefInfo {
  /* By input: whether everything it feeds accepts `none`. */
  Vector<uint8_t> accepts_none;
  /* By output, `words` words each: the inputs it depends on. */
  Vector<uint64_t> reach;
  int words = 0;
  /* Levels of groups inside it. */
  int height = 0;
  /* A feedback node in it or in a group inside it, for a message: `d2/14`. Empty if there is none. */
  string feedback;

  bool depends(int out, int in) const
  {
    return (reach[out * words + in / 64] >> (in % 64)) & 1;
  }
};

class Checker {
public:
  Checker(Program &program, const OpTable &table, const Limits &limits, Error &error)
      : p_(program), t_(table), limits_(limits), rows_(table), error_(error)
  {
  }

  bool run(Layout &layout);

private:
  bool fail(ErrorCode code, int64_t node, string message)
  {
    error_ = Error();
    error_.code = code;
    error_.def = def_;
    if (def_ >= 0) {
      error_.def_label = p_.defs[def_].label;
    }
    error_.node = node;
    error_.message = std::move(message);
    return false;
  }

  bool order_definitions(Layout &layout);
  bool check_definition();
  bool check_script();
  bool check_ids();
  bool check_row_sockets();
  bool check_params(const Node &node, const OpDef &op);
  bool check_inputs(int n);
  void find_feedback();
  bool check_results();
  bool check_source(int64_t node, string name, TypeId type, bool optional, const Source &source);
  bool check_feedback();
  bool check_cycles();

  /* The current one. A script's nodes are checked in its place. */
  Definition &def()
  {
    return p_.defs[def_].is_script && compiled_ ? script_ : p_.defs[def_];
  }
  const DefInfo &callee(const Node &n) const
  {
    return info_[n.group];
  }

  Program &p_;
  const OpTable &t_;
  const Limits &limits_;
  const RowTypes rows_;
  Error &error_;
  Vector<DefInfo> info_;
  int def_ = -1;
  Definition script_;
  bool compiled_ = false;
  /* The current definition's dependencies: for each input of each node, then each result, a
   * vertex (0 and up), kNothing, or -2 - i for input i of the interface. */
  static constexpr int kNothing = -1;
  Vector<int> dep_;
  /* By node: its first vertex, and its first entry in dep_. An op is one vertex, a group node one
   * for each output: that is what lets an output feed an input it doesn't depend on. */
  Vector<int> first_vertex_;
  Vector<int> first_dep_;
  int vertices_ = 0;
  /* By node: the input that gets a table, for a group that runs once for each row; or -1. */
  Vector<int> table_input_;
};

string quoted(std::string_view s)
{
  string out;
  append_excerpt(out, s);
  return out;
}

string number(int64_t v)
{
  string out;
  append_int(out, v);
  return out;
}

bool Checker::run(Layout &layout)
{
  if (p_.root < 0 || size_t(p_.root) >= p_.defs.size()) {
    return fail(ErrorCode::MissingDefinition, 0, "the program has no root definition");
  }
  if (p_.defs[p_.root].is_script) {
    def_ = p_.root;
    return fail(ErrorCode::Script, 0, "the root can't be a script");
  }
  info_.resize(p_.defs.size());
  if (!order_definitions(layout)) {
    return false;
  }
  for (int d : layout.order) {
    def_ = d;
    compiled_ = false;
    if ((p_.defs[d].is_script && !check_script()) || !check_definition()) {
      return false;
    }
  }
  layout.root_accepts_none = info_[p_.root].accepts_none;
  return true;
}

/* Depth first with a stack of its own, so that nesting can't overflow the program's. */
bool Checker::order_definitions(Layout &layout)
{
  struct Frame {
    int def;
    size_t node;
  };
  enum : uint8_t { New, Open, Done };
  Vector<uint8_t> state;
  state.resize(p_.defs.size());
  layout.number.resize(p_.defs.size());
  for (size_t i = 0; i < p_.defs.size(); i++) {
    layout.number[i] = 0; /* the caller's may have been used before */
  }
  layout.order.clear();

  Vector<Frame> stack;
  stack.append(Frame{p_.root, 0});
  state[p_.root] = Open;
  sort_definition(p_.defs[p_.root]);
  while (stack.size() > 0) {
    Frame &top = stack[stack.size() - 1];
    def_ = top.def;
    Definition &d = def();
    while (top.node < d.nodes.size() && d.nodes[top.node].group < 0) {
      top.node++;
    }
    if (top.node == d.nodes.size()) {
      state[def_] = Done;
      layout.order.append(def_);
      layout.number[def_] = int(layout.order.size());
      stack.resize(stack.size() - 1);
      continue;
    }
    const Node &n = d.nodes[top.node];
    if (n.op >= 0 || size_t(n.group) >= p_.defs.size()) {
      return fail(ErrorCode::MissingDefinition, n.id, "the group's definition doesn't exist");
    }
    const int inner = n.group;
    if (state[inner] == Open) {
      return fail(ErrorCode::Recursion, n.id, "the group contains the definition it is in");
    }
    if (state[inner] == New) {
      state[inner] = Open;
      sort_definition(p_.defs[inner]);
      stack.append(Frame{inner, 0}); /* top is no longer valid */
      continue;
    }
    info_[def_].height = std::max(info_[def_].height, info_[inner].height + 1);
    if (info_[def_].height > limits_.max_depth) {
      return fail(ErrorCode::TooLarge, n.id, "groups are nested too deeply");
    }
    top.node++;
  }
  return true;
}

/* Reads the script, so that check_definition() can check its nodes. */
bool Checker::check_script()
{
  const Definition &d = def();
  if (d.nodes.size() > 0 || d.results.size() > 0) {
    return fail(ErrorCode::Script, 0, "a script has no nodes and no results of its own");
  }
  if (!check_ids()) {
    return false;
  }
  Vector<std::string_view> names;
  for (const auto *side : {&d.ins, &d.outs}) {
    for (const InterfaceSocket &s : *side) {
      if (!is_identifier(view(s.name))) {
        return fail(ErrorCode::Script, 0, string("a script can't use the name ") + quoted(view(s.name)));
      }
      if (s.type != kInt && s.type != kFloat) {
        return fail(ErrorCode::Script, 0, string("a script only has numbers, and ") + s.name + " isn't one");
      }
      names.append(view(s.name));
    }
  }
  names.sort([](std::string_view a, std::string_view b) { return a.compare(b); });
  for (size_t i = 1; i < names.size(); i++) {
    if (names[i] == names[i - 1]) {
      return fail(ErrorCode::Script, 0, string("two of the script's sockets have the name ") + quoted(names[i]));
    }
  }
  Error error;
  Vector<Value, 1> values;
  if (!compile_script(d, t_, script_, values, error)) {
    return fail(error.code, 0, std::move(error.message));
  }
  compiled_ = true;
  return true;
}

bool Checker::check_ids()
{
  const Definition &d = def();
  const size_t most = size_t(limits_.max_interface);
  if (d.ins.size() > most || d.outs.size() > most) {
    return fail(ErrorCode::TooLarge, 0, "the interface has too many sockets");
  }
  Vector<int64_t> ids;
  for (const auto *side : {&d.ins, &d.outs}) {
    for (const InterfaceSocket &s : *side) {
      ids.append(s.id);
      const TypeDef *t = t_.type(s.type);
      if (!t) {
        return fail(ErrorCode::UnknownType, 0, string("interface socket ") + number(s.id) + " has no type");
      }
      if (t->kind == TypeKind::Pair) {
        return fail(ErrorCode::FeedbackPair, 0,
                    string("interface socket ") + number(s.id) + " is a pair: both feedback nodes "
                    "have to be in one definition");
      }
      if (t->kind == TypeKind::Snapshot) {
        return fail(ErrorCode::WrongType, 0,
                    string("interface socket ") + number(s.id) + " is a snapshot, which only a parameter can be");
      }
      if (t->kind == TypeKind::Grid) {
        return fail(ErrorCode::WrongType, 0,
                    string("interface socket ") + number(s.id) + " is a grid, which only a parameter can be");
      }
    }
  }
  for (const Node &n : d.nodes) {
    ids.append(n.id);
  }
  ids.sort([](int64_t a, int64_t b) { return compare_ids(a, b); });
  for (size_t i = 0; i < ids.size(); i++) {
    if (ids[i] < 1 || ids[i] > kMaxId) {
      return fail(ErrorCode::Malformed, ids[i], "the id is out of range");
    }
    if (i > 0 && ids[i] == ids[i - 1]) {
      return fail(ErrorCode::DuplicateId, ids[i], "the id is used twice in the definition");
    }
  }
  return true;
}

/* Only a group's input can be a row, and only one of them, as the group runs for the rows of one table. */
bool Checker::check_row_sockets()
{
  const Definition &d = def();
  const auto refuse = [&](const InterfaceSocket &s, const char *why) {
    return fail(ErrorCode::WrongType, 0, string("interface socket ") + number(s.id) + why);
  };
  int rows = 0;
  for (const InterfaceSocket &s : d.ins) {
    if (rows_.row == kNoType || s.type != rows_.row) {
      continue;
    }
    if (def_ == p_.root) {
      return refuse(s, " is a row, which only a group can have as an input");
    }
    if (++rows > 1) {
      return refuse(s, " is a second row: a definition can have one");
    }
  }
  for (const InterfaceSocket &s : d.outs) {
    if (rows_.row != kNoType && s.type == rows_.row) {
      return refuse(s, " is a row, which can't be an output");
    }
  }
  return true;
}

bool Checker::check_params(const Node &node, const OpDef &op)
{
  size_t at = 0;
  for (size_t i = 0; i < op.params.size(); i++) {
    const ParamDef &def = op.params[i];
    const bool given = at < node.params.size() && node.params[at].index == int(i);
    if (!def.structural) {
      if (given) {
        return fail(ErrorCode::MissingSocket, node.id,
                    string("parameter ") + def.name + " is a value, so it isn't part of the graph");
      }
      continue;
    }
    if (!given) {
      return fail(ErrorCode::MissingInput, node.id, string("parameter ") + def.name + " isn't given");
    }
    const ValueFault fault = check_value(t_, node.params[at].value, def.type);
    if (fault == ValueFault::NotFinite) {
      return fail(ErrorCode::NotFinite, node.id, string("parameter ") + def.name + " isn't a finite number");
    }
    if (fault != ValueFault::Ok) {
      return fail(ErrorCode::WrongType, node.id, string("parameter ") + def.name + " has a value of another type");
    }
    at++;
  }
  if (at != node.params.size()) {
    return fail(ErrorCode::DuplicateId, node.id, "a parameter is given twice, or the op doesn't have it");
  }
  return true;
}

/* Checks what feeds an input or a result of the current definition, and appends to dep_. */
bool Checker::check_source(int64_t node, string name, TypeId type, bool optional, const Source &source)
{
  Definition &d = def();
  TypeId from = kNoType;
  int dep = kNothing;
  if (type == kPair && (source.kind == Source::Kind::None || source.kind == Source::Kind::Value)) {
    return fail(ErrorCode::FeedbackPair, node, name + " isn't linked to a feedback read");
  }
  switch (source.kind) {
  case Source::Kind::None:
    if (!optional) {
      return fail(ErrorCode::NoneNotAllowed, node, name + " needs a value");
    }
    dep_.append(kNothing);
    return true;
  case Source::Kind::Value: {
    if (t_.has_literal(type)) {
      dep_.append(kNothing);
      return true;
    }
    const TypeDef *t = t_.type(type);
    if (t && t->kind == TypeKind::Ref) {
      return fail(ErrorCode::RefLiteral, node, name + " takes a Ref, which has to come from a node");
    }
    return fail(ErrorCode::NoLiteral, node, name + " has a type without literals");
  }
  case Source::Kind::In: {
    const int i = find_socket_index(d.ins, source.id);
    if (i < 0) {
      return fail(ErrorCode::MissingSocket, node,
                  name + " is linked to interface input " + number(source.id) + ", which doesn't exist");
    }
    from = d.ins[i].type;
    dep = -2 - i;
    if (!optional) {
      info_[def_].accepts_none[i] = 0;
    }
    break;
  }
  case Source::Kind::Node: {
    const int n = find_node_index(d, source.id);
    if (n < 0) {
      return fail(ErrorCode::MissingNode, node,
                  name + " is linked to node " + number(source.id) + ", which doesn't exist");
    }
    const Node &other = d.nodes[n];
    int output = -1;
    if (other.group >= 0) {
      const Definition &inner = p_.defs[other.group];
      output = find_socket_index(inner.outs, source.output);
      from = output >= 0 ? inner.outs[output].type : kNoType;
      dep = first_vertex_[n] + output;
      if (output >= 0 && table_input_[n] >= 0) {
        if (!rows_.can_be_cell(from)) {
          return fail(ErrorCode::NoConversion, node,
                      name + " is linked to output " + number(source.output) + " of node " + number(source.id) +
                          ", a group that runs once for each row of a table: its outputs are columns, and a column "
                          "can't hold values of the type " + t_.type(from)->name);
        }
        from = rows_.column;
      }
    }
    else {
      const OpDef &op = *t_.op(other.op);
      output = source.output >= 0 && uint64_t(source.output) < op.outputs.size() ? int(source.output) : -1;
      from = output >= 0 ? op.outputs[output].type : kNoType;
      dep = first_vertex_[n];
    }
    if (output < 0) {
      return fail(ErrorCode::MissingSocket, node,
                  name + " is linked to an output that node " + number(source.id) + " doesn't have");
    }
    break;
  }
  }
  if (!OpTable::converts(from, type)) {
    return fail(ErrorCode::NoConversion, node,
                name + " is a " + t_.type(type)->name + " and is linked to a " + t_.type(from)->name);
  }
  dep_.append(dep);
  return true;
}

bool Checker::check_inputs(int n)
{
  const Node &node = def().nodes[n];
  const bool group = node.group >= 0;
  const OpDef *op = group ? nullptr : t_.op(node.op);
  const Definition *inner = group ? &p_.defs[node.group] : nullptr;
  const size_t count = group ? inner->ins.size() : op->inputs.size();
  for (size_t i = 0; i < count; i++) {
    const int64_t key = group ? inner->ins[i].id : int64_t(i);
    const string name = string("input ") + (group ? number(key) : op->inputs[i].name);
    if (i >= node.inputs.size() || node.inputs[i].key > key) {
      return fail(ErrorCode::MissingInput, node.id, name + " isn't given");
    }
    if (node.inputs[i].key < key) {
      const bool twice = i > 0 && node.inputs[i].key == node.inputs[i - 1].key;
      return fail(twice ? ErrorCode::DuplicateId : ErrorCode::MissingSocket, node.id,
                  twice ? "an input is given twice" : "an input is given that doesn't exist");
    }
    const bool table = int(i) == table_input_[n];
    const TypeId type = table ? rows_.coll : group ? inner->ins[i].type : op->inputs[i].type;
    const bool optional = table ? false : group ? callee(node).accepts_none[i] != 0 : op->inputs[i].optional;
    if (!check_source(node.id, name, type, optional, node.inputs[i].source)) {
      return false;
    }
  }
  if (node.inputs.size() > count) {
    return fail(ErrorCode::MissingSocket, node.id, "an input is given that doesn't exist, or is given twice");
  }
  if (table_input_[n] >= 0 && callee(node).feedback.size() > 0) {
    /* the path of a value that is fed back has only the ids of nodes, so all rows would share it */
    return fail(ErrorCode::FeedbackPair, node.id,
                string("the group runs once for each row of a table, so nothing in it can have feedback, as ") +
                    callee(node).feedback + " has");
  }
  return true;
}

void Checker::find_feedback()
{
  const Definition &d = def();
  string &found = info_[def_].feedback;
  for (size_t i = 0; i < d.nodes.size() && found.size() == 0; i++) {
    const Node &n = d.nodes[i];
    if (n.group >= 0) {
      found = callee(n).feedback;
    }
    else if (t_.op(n.op)->role == OpRole::FeedbackRead) {
      found = d.label.size() > 0 ? d.label : string("definition ") + number(def_);
      append(found, "/");
      append_int(found, n.id);
    }
  }
}

bool Checker::check_results()
{
  const Definition &d = def();
  for (size_t i = 0; i < d.outs.size(); i++) {
    const int64_t id = d.outs[i].id;
    if (i >= d.results.size() || d.results[i].key > id) {
      return fail(ErrorCode::MissingInput, id, "the interface output has no result");
    }
    if (d.results[i].key < id) {
      const bool twice = i > 0 && d.results[i].key == d.results[i - 1].key;
      return fail(twice ? ErrorCode::DuplicateId : ErrorCode::MissingSocket, d.results[i].key,
                  twice ? "the result is given twice" : "the result is for an output that doesn't exist");
    }
    if (!check_source(id, "the result", d.outs[i].type, false, d.results[i].source)) {
      return false;
    }
  }
  if (d.results.size() > d.outs.size()) {
    return fail(ErrorCode::MissingSocket, d.results[d.outs.size()].key,
                "the result is for an output that doesn't exist, or is given twice");
  }
  return true;
}

/* Only a write takes a pair and only a read gives one, so a write's pair comes from a read. */
bool Checker::check_feedback()
{
  const Definition &d = def();
  Vector<int> writes;
  writes.resize(d.nodes.size());
  for (const Node &n : d.nodes) {
    if (n.group >= 0 || t_.op(n.op)->role != OpRole::FeedbackWrite) {
      continue;
    }
    const int read = find_node_index(d, n.inputs[0].source.id);
    if (t_.op(d.nodes[read].op)->inputs[0].type != t_.op(n.op)->inputs[1].type) {
      return fail(ErrorCode::FeedbackPair, n.id, "the feedback read it is paired with has another type");
    }
    if (++writes[read] > 1) {
      return fail(ErrorCode::FeedbackPair, n.id,
                  string("feedback read ") + number(d.nodes[read].id) + " has a second write");
    }
  }
  for (size_t i = 0; i < d.nodes.size(); i++) {
    const Node &n = d.nodes[i];
    if (n.group < 0 && t_.op(n.op)->role == OpRole::FeedbackRead && writes[i] == 0) {
      return fail(ErrorCode::FeedbackPair, n.id, "the feedback read has no write");
    }
  }
  return true;
}

bool Checker::check_definition()
{
  Definition &d = def();
  DefInfo &info = info_[def_];
  if (!check_ids() || !check_row_sockets()) {
    return false;
  }
  info.accepts_none.resize(d.ins.size());
  for (size_t i = 0; i < d.ins.size(); i++) {
    info.accepts_none[i] = 1;
  }

  first_vertex_.clear();
  first_dep_.clear();
  dep_.clear();
  table_input_.clear();
  vertices_ = 0;
  for (const Node &n : d.nodes) {
    if (n.group < 0 && !t_.op(n.op)) {
      return fail(ErrorCode::UnknownOp, n.id, "the node's op isn't in the op table");
    }
    first_vertex_.append(vertices_);
    table_input_.append(table_input(p_, t_, rows_, d, n));
    vertices_ += n.group >= 0 ? int(p_.defs[n.group].outs.size()) : 1;
    if (vertices_ > limits_.max_sockets) {
      return fail(ErrorCode::TooLarge, n.id, "the definition has too many nodes and group outputs");
    }
  }
  find_feedback();
  for (const Node &n : d.nodes) {
    first_dep_.append(int(dep_.size()));
    if (n.group < 0 ? !check_params(n, *t_.op(n.op)) : n.params.size() > 0) {
      return n.group < 0 ? false : fail(ErrorCode::MissingSocket, n.id, "a group node has no parameters");
    }
    if (!check_inputs(int(&n - d.nodes.data()))) {
      return false;
    }
  }
  return check_results() && check_feedback() && check_cycles();
}

/* Finds a cycle of links, or else fills DefInfo::reach. A cycle is one of vertices, that is of
 * outputs, so what a group's output doesn't depend on may depend on it. A feedback write has no
 * outputs, so a loop that is closed through a pair isn't a cycle here. */
bool Checker::check_cycles()
{
  const Definition &d = def();
  DefInfo &info = info_[def_];
  const size_t results = dep_.size() - d.outs.size();

  /* the node of each vertex */
  Vector<int> owner;
  owner.resize(size_t(vertices_));
  for (size_t n = 0; n < d.nodes.size(); n++) {
    const int end = n + 1 < d.nodes.size() ? first_vertex_[n + 1] : vertices_;
    for (int v = first_vertex_[n]; v < end; v++) {
      owner[v] = int(n);
    }
  }
  /* The dependency of vertex v through input k of its node, kNothing where there is none. How many values a column of
   * a group that runs for each row has depends on the table, whether they do or not. */
  auto dependency = [&](int v, int k) {
    const int n = owner[v];
    const Node &node = d.nodes[n];
    if (node.group >= 0 && k != table_input_[n] && !callee(node).depends(v - first_vertex_[n], k)) {
      return kNothing;
    }
    return dep_[first_dep_[n] + k];
  };

  struct Frame {
    int vertex;
    int input;
  };
  enum : uint8_t { New, Open, Done };
  Vector<uint8_t> state;
  Vector<int> post; /* each vertex after those it depends on */
  Vector<Frame> stack;
  state.resize(size_t(vertices_)); /* all New */
  for (int start = 0; start < vertices_; start++) {
    if (state[start] != New) {
      continue;
    }
    state[start] = Open;
    stack.append(Frame{start, 0});
    while (stack.size() > 0) {
      Frame &top = stack[stack.size() - 1];
      const int v = top.vertex;
      if (top.input == int(d.nodes[owner[v]].inputs.size())) {
        state[v] = Done;
        post.append(v);
        stack.resize(stack.size() - 1);
        continue;
      }
      const int next = dependency(v, top.input++);
      if (next < 0 || state[next] == Done) {
        continue;
      }
      if (state[next] == New) {
        state[next] = Open;
        stack.append(Frame{next, 0}); /* top is no longer valid */
        continue;
      }
      size_t from = stack.size();
      while (stack[from - 1].vertex != next) {
        from--;
      }
      string text = "a cycle without feedback: ";
      constexpr size_t kShown = 8;
      for (size_t i = from - 1; i < stack.size() && i < from - 1 + kShown; i++) {
        append_int(text, d.nodes[owner[stack[i].vertex]].id);
        append(text, " needs ");
      }
      if (stack.size() > from - 1 + kShown) {
        append(text, "... needs ");
      }
      append_int(text, d.nodes[owner[next]].id);
      return fail(ErrorCode::Cycle, d.nodes[owner[next]].id, text);
    }
  }

  /* 64 interface inputs at a time, so the memory doesn't grow with their number. */
  info.words = int((d.ins.size() + 63) / 64);
  info.reach.resize(d.outs.size() * size_t(info.words));
  Vector<uint64_t> bits;
  bits.resize(size_t(vertices_));
  for (int w = 0; w < info.words; w++) {
    auto bits_of = [&](int dep) -> uint64_t {
      if (dep >= 0) {
        return bits[dep];
      }
      const int in = -2 - dep;
      return dep != kNothing && in / 64 == w ? uint64_t(1) << (in % 64) : 0;
    };
    for (int v : post) {
      uint64_t sum = 0;
      const int count = int(d.nodes[owner[v]].inputs.size());
      for (int k = 0; k < count; k++) {
        sum |= bits_of(dependency(v, k));
      }
      bits[v] = sum;
    }
    for (size_t o = 0; o < d.outs.size(); o++) {
      info.reach[o * size_t(info.words) + size_t(w)] = bits_of(dep_[results + o]);
    }
  }
  return true;
}

} // namespace

string Error::describe() const
{
  string out;
  if (line > 0) {
    append(out, "line ");
    append_int(out, line);
    append(out, ", ");
  }
  if (def >= 0) {
    append(out, def_label.size() ? view(def_label) : std::string_view("definition "));
    if (!def_label.size()) {
      append_int(out, def);
    }
    if (node != 0) {
      out += '/';
      append_int(out, node);
    }
    if (instance.size()) {
      append(out, " (instance ");
      append(out, view(instance));
      append(out, row.size() ? ", " : "");
      append(out, view(row));
      out += ')';
    }
    append(out, ": ");
  }
  append(out, view(message));
  return out;
}

void sort_definition(Definition &def)
{
  sort_by(def.ins, [](const InterfaceSocket &s) { return s.id; });
  sort_by(def.outs, [](const InterfaceSocket &s) { return s.id; });
  sort_by(def.results, [](const Input &i) { return i.key; });
  sort_by(def.nodes, [](const Node &n) { return n.id; });
  for (Node &n : def.nodes) {
    sort_by(n.params, [](const Param &p) { return int64_t(p.index); });
    sort_by(n.inputs, [](const Input &i) { return i.key; });
  }
}

const Node *find_node(const Definition &def, int64_t id)
{
  const int i = find_node_index(def, id);
  return i < 0 ? nullptr : &def.nodes[i];
}

const InterfaceSocket *find_socket(const Vector<InterfaceSocket, 1> &sockets, int64_t id)
{
  const int i = find_socket_index(sockets, id);
  return i < 0 ? nullptr : &sockets[i];
}

bool check(Program &program, const OpTable &table, const Limits &limits, Layout &layout, Error &error)
{
  return Checker(program, table, limits, error).run(layout);
}

} // namespace ubertopo::proc
