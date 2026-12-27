#include "ubertopo/proc/text/line_reader.h"

namespace ubertopo::proc {

namespace {

using detail::LineReader;

/* Builds a Program from the lines. What can be seen without the rest of the text is checked here;
 * check() does the rest, and comparing with the written text finds a wrong order. */
class GraphReader {
public:
  GraphReader(LineReader &r, const OpTable &table, Program &program) : r_(r), t_(table), p_(program) {}

  bool read();

private:
  /* An op that the text names. Reported where a node uses it, so the error can name the node. */
  struct Op {
    std::string_view name;
    int64_t version = 0;
    int index = -1;
  };
  /* A link by the name of an output. The node it comes from may be further down. */
  struct Link {
    int line = 0;
    /* index of the node that has the input, or -1 for a result */
    int node = 0;
    int input = 0;
    std::string_view output;
  };
  struct NodeAt {
    int64_t id;
    int index;
  };

  bool op_line();
  bool def_line();
  bool socket_line();
  bool node_line();
  bool param_line();
  bool input_line();
  bool result_line();
  bool text_line();
  bool read_source(size_t first, int node, int input, Source &out);
  bool read_id(std::string_view token, int64_t &out);
  bool end_definition();

  Definition &def()
  {
    return p_.defs[p_.defs.size() - 1];
  }

  LineReader &r_;
  const OpTable &t_;
  Program &p_;
  Vector<Op> ops_;
  Vector<Link> links_;
  /* whether the lines before this one are a node's */
  bool in_node_ = false;
};

bool GraphReader::read()
{
  if (!r_.next()) {
    return false;
  }
  if (!r_.is(0, "ubertopo-proc", 2) || r_.tokens[1] != "1") {
    return r_.malformed("`ubertopo-proc 1`");
  }
  while (r_.next()) {
    const std::string_view word = r_.tokens[0];
    const bool in_def = p_.defs.size() > 0;
    bool ok = false;
    if (r_.indent == 0 && word == "op" && !in_def) {
      ok = op_line();
    }
    else if (r_.indent == 0 && word == "def") {
      ok = end_definition() && def_line();
    }
    else if (r_.indent == 0 && word == "end") {
      return end_definition() && r_.finish() &&
             (p_.root >= 0 || r_.fail(ErrorCode::MissingDefinition, "the text has no root definition"));
    }
    else if (r_.indent == 2 && in_def && (word == "in" || word == "out")) {
      ok = socket_line();
    }
    else if (r_.indent == 2 && in_def && def().is_script && word == "text") {
      ok = text_line();
    }
    else if (r_.indent == 2 && in_def && word == "node") {
      ok = node_line();
    }
    else if (r_.indent == 2 && in_def && word == "result") {
      ok = result_line();
    }
    else if (r_.indent == 4 && in_node_) {
      ok = r_.tokens.size() > 1 && r_.tokens[1] == "=" ? input_line() : param_line();
    }
    else {
      return r_.malformed("a line that can stand here");
    }
    if (!ok) {
      return false;
    }
  }
  return false;
}

bool GraphReader::read_id(std::string_view token, int64_t &out)
{
  if (!parse_int(token, out) || out < 1 || out > kMaxId) {
    out = 0;
    return r_.malformed("an id from 1 to 2^52 - 1");
  }
  return true;
}

bool GraphReader::op_line()
{
  Op op;
  if (r_.tokens.size() != 3 || !is_dotted_name(r_.tokens[1]) || !parse_int(r_.tokens[2], op.version)) {
    return r_.malformed("`op`, a name and a version");
  }
  op.name = r_.tokens[1];
  if (ops_.size() > 0 && ops_[ops_.size() - 1].name >= op.name) {
    return r_.malformed("the ops in the order of their names, each once");
  }
  op.index = t_.find_op(op.name);
  ops_.append(op);
  return true;
}

bool GraphReader::def_line()
{
  string label = "d";
  append_int(label, int64_t(p_.defs.size()) + 1);
  r_.leave_definition();
  in_node_ = false;
  if (r_.tokens.size() != 3 ||
      (r_.tokens[2] != "group" && r_.tokens[2] != "root" && r_.tokens[2] != "script")) {
    return r_.malformed("`def`, a label, and `group`, `script` or `root`");
  }
  if (r_.tokens[1] != view(label)) {
    return r_.malformed(view(string("the label ") + label));
  }
  if (p_.root >= 0) {
    return r_.malformed("nothing after the root definition but `end`");
  }
  r_.def = int(p_.defs.size());
  r_.def_label = label;
  p_.defs.append(Definition());
  def().label = std::move(label);
  def().is_script = r_.tokens[2] == "script";
  if (r_.tokens[2] == "root") {
    p_.root = r_.def;
  }
  return true;
}

bool GraphReader::socket_line()
{
  r_.node = 0;
  in_node_ = false;
  InterfaceSocket s;
  if (r_.tokens.size() != 4) {
    return r_.malformed("an id, a type and a name in quotes");
  }
  if (!read_id(r_.tokens[1], s.id)) {
    return false;
  }
  s.type = t_.find_type(r_.tokens[2]);
  if (s.type == kNoType) {
    string message = "there is no type ";
    append_excerpt(message, r_.tokens[2]);
    return r_.fail(ErrorCode::UnknownType, std::move(message));
  }
  if (!parse_quoted(r_.tokens[3], s.name)) {
    return r_.malformed("a name in quotes");
  }
  (r_.tokens[0] == "in" ? def().ins : def().outs).append(std::move(s));
  return true;
}

bool GraphReader::node_line()
{
  Node n;
  r_.node = 0;
  if (r_.tokens.size() < 3) {
    return r_.malformed("an id, and an op or a group");
  }
  if (!read_id(r_.tokens[1], n.id)) {
    return false;
  }
  r_.node = n.id;
  const std::string_view name = r_.tokens[2];
  if (name == "group") {
    int64_t number = 0;
    if (r_.tokens.size() != 4 || r_.tokens[3][0] != 'd' || !parse_int(r_.tokens[3].substr(1), number) ||
        number < 1 || number > INT32_MAX) {
      return r_.malformed("the label of a definition");
    }
    n.group = int(number - 1); /* check() finds out whether it exists */
  }
  else {
    if (r_.tokens.size() != 3) {
      return r_.malformed("nothing after the op's name");
    }
    int lo = 0, hi = int(ops_.size());
    while (lo < hi) {
      const int mid = lo + (hi - lo) / 2;
      if (ops_[mid].name < name) {
        lo = mid + 1;
      }
      else {
        hi = mid;
      }
    }
    if (lo == int(ops_.size()) || ops_[lo].name != name) {
      return r_.malformed("an op that has an `op` line");
    }
    const Op &op = ops_[lo];
    string message = "op ";
    append_excerpt(message, name);
    if (op.index < 0) {
      append(message, " isn't in the op table");
      return r_.fail(ErrorCode::UnknownOp, std::move(message));
    }
    if (op.version != int64_t(t_.op(op.index)->version)) {
      append(message, " has version ");
      append_int(message, op.version);
      append(message, " in the text and ");
      append_int(message, t_.op(op.index)->version);
      append(message, " in the op table");
      return r_.fail(ErrorCode::OpVersion, std::move(message));
    }
    n.op = op.index;
  }
  def().nodes.append(std::move(n));
  in_node_ = true;
  return true;
}

bool GraphReader::param_line()
{
  Node &n = def().nodes[def().nodes.size() - 1];
  if (r_.tokens.size() < 3 || r_.tokens[0] != "param") {
    return r_.malformed("a parameter or an input");
  }
  const OpDef *op = t_.op(n.op);
  for (size_t i = 0; op && i < op->params.size(); i++) {
    if (op->params[i].structural && view(op->params[i].name) == r_.tokens[1]) {
      Param p;
      p.index = int(i);
      if (!read_literal(r_, t_, op->params[i].type, 2, p.value)) {
        return false;
      }
      n.params.append(std::move(p));
      return true;
    }
  }
  string message = "the node has no structural parameter ";
  append_excerpt(message, r_.tokens[1]);
  return r_.fail(ErrorCode::MissingSocket, std::move(message));
}

bool GraphReader::input_line()
{
  const int index = int(def().nodes.size()) - 1;
  Node &n = def().nodes[index];
  Input in;
  if (n.group >= 0) {
    if (!read_id(r_.tokens[0], in.key)) {
      return false;
    }
  }
  else {
    const OpDef &op = *t_.op(n.op);
    in.key = -1;
    for (size_t i = 0; i < op.inputs.size(); i++) {
      if (view(op.inputs[i].name) == r_.tokens[0]) {
        in.key = int64_t(i);
      }
    }
    if (in.key < 0) {
      string message = "the node has no input ";
      append_excerpt(message, r_.tokens[0]);
      return r_.fail(ErrorCode::MissingSocket, std::move(message));
    }
  }
  if (!read_source(2, index, int(n.inputs.size()), in.source)) {
    return false;
  }
  n.inputs.append(in);
  return true;
}

bool GraphReader::result_line()
{
  Input in;
  r_.node = 0;
  in_node_ = false;
  if (r_.tokens.size() < 4 || r_.tokens[2] != "=") {
    return r_.malformed("an id, `=` and a source");
  }
  if (!read_id(r_.tokens[1], in.key)) {
    return false;
  }
  r_.node = in.key;
  if (!read_source(3, -1, int(def().results.size()), in.source)) {
    return false;
  }
  def().results.append(in);
  return true;
}

bool GraphReader::text_line()
{
  r_.node = 0;
  in_node_ = false;
  if (r_.tokens.size() != 2 || !parse_quoted(r_.tokens[1], def().script)) {
    return r_.malformed("the script in quotes");
  }
  return true;
}

bool GraphReader::read_source(size_t first, int node, int input, Source &out)
{
  const size_t count = r_.tokens.size() - first;
  const std::string_view word = count > 0 ? r_.tokens[first] : std::string_view();
  if (count == 1 && word == "value") {
    out = Source::value();
    return true;
  }
  if (count == 1 && word == "none") {
    out = Source::none();
    return true;
  }
  if (count != 2) {
    return r_.malformed("`in` and an id, a node and an output, `value` or `none`");
  }
  if (word == "in") {
    out.kind = Source::Kind::In;
    return read_id(r_.tokens[first + 1], out.id);
  }
  out.kind = Source::Kind::Node;
  links_.append(Link{r_.line, node, input, r_.tokens[first + 1]});
  return read_id(word, out.id);
}

/* Turns the names of outputs into indices, now that all nodes are known. */
bool GraphReader::end_definition()
{
  if (links_.size() == 0) {
    return true;
  }
  Definition &d = def();
  Vector<NodeAt> nodes;
  bool sorted = true;
  for (size_t i = 0; i < d.nodes.size(); i++) {
    nodes.append(NodeAt{d.nodes[i].id, int(i)});
    sorted = sorted && (i == 0 || nodes[i - 1].id <= nodes[i].id);
  }
  if (!sorted) {
    nodes.sort([](const NodeAt &a, const NodeAt &b) { return a.id < b.id ? -1 : a.id > b.id ? 1 : 0; });
  }
  const int line = r_.line;
  for (const Link &l : links_) {
    Input &in = l.node < 0 ? d.results[l.input] : d.nodes[l.node].inputs[l.input];
    r_.line = l.line;
    r_.node = l.node < 0 ? in.key : d.nodes[l.node].id;
    int lo = 0, hi = int(nodes.size());
    while (lo < hi) {
      const int mid = lo + (hi - lo) / 2;
      if (nodes[mid].id < in.source.id) {
        lo = mid + 1;
      }
      else {
        hi = mid;
      }
    }
    if (lo == int(nodes.size()) || nodes[lo].id != in.source.id) {
      string message = "there is no node ";
      append_int(message, in.source.id);
      return r_.fail(ErrorCode::MissingNode, std::move(message));
    }
    const OpDef *op = t_.op(d.nodes[nodes[lo].index].op);
    in.source.output = -1;
    if (!op) {
      if (!read_id(l.output, in.source.output)) {
        return false;
      }
      continue;
    }
    for (size_t i = 0; i < op->outputs.size(); i++) {
      if (view(op->outputs[i].name) == l.output) {
        in.source.output = int64_t(i);
      }
    }
    if (in.source.output < 0) {
      string message = "node ";
      append_int(message, in.source.id);
      append(message, " has no output ");
      append_excerpt(message, l.output);
      return r_.fail(ErrorCode::MissingSocket, std::move(message));
    }
  }
  r_.line = line;
  links_.clear();
  return true;
}

} // namespace

bool read_graph(std::string_view text, const OpTable &table, const Limits &limits, Program &program,
                Layout &layout, Error &error)
{
  program = Program();
  layout = Layout();
  error = Error();
  LineReader r(text, error);
  if (!r.check_size(limits) || !GraphReader(r, table, program).read() ||
      !check(program, table, limits, layout, error)) {
    return false;
  }
  for (size_t d = 0; d < program.defs.size(); d++) {
    if (layout.number[d] == 0) {
      r.def = int(d);
      r.def_label = program.defs[d].label;
      r.node = 0;
      r.line = 0;
      return r.fail(ErrorCode::NotCanonical, "nothing uses this definition");
    }
  }
  return detail::check_canonical(r, text, view(write_graph(program, table, layout).text));
}

} // namespace ubertopo::proc
