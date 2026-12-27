#include "ubertopo/proc/graph/script.h"

#include "ubertopo/proc/run/run.h"

namespace ubertopo::proc {

namespace {

constexpr int kMaxNesting = 64;
/* Names are looked for one by one. */
constexpr size_t kMaxText = 16384;

/* What an expression gives: a link, or a number. */
struct Operand {
  Source source;
  double number = 0;
};

class Compiler {
public:
  Compiler(const Definition &def, const OpTable &table, Definition &out, Error &error)
      : def_(def), table_(table), out_(out), error_(error), text_(view(def.script))
  {
  }

  bool run(Vector<Value, 1> &values);

private:
  struct Name {
    std::string_view name;
    Operand value;
    bool input = false;
  };

  bool fail(size_t at, ErrorCode code, string message);
  bool fail(string message)
  {
    return fail(token_at_, ErrorCode::Script, std::move(message));
  }
  bool unexpected(const char *wanted);
  /* Reads the next token. An empty one is the end. */
  bool next();
  bool is(char c) const
  {
    return token_.size() == 1 && token_[0] == c;
  }
  Name *find(std::string_view name);

  bool statement();
  bool sum(Operand &out, int nesting);
  bool product(Operand &out, int nesting);
  bool factor(Operand &out, int nesting);
  bool add_node(const char *op, const Operand &a, const Operand &b, Operand &out);

  const Definition &def_;
  const OpTable &table_;
  Definition &out_;
  Error &error_;
  std::string_view text_;
  size_t pos_ = 0;
  std::string_view token_;
  size_t token_at_ = 0;
  Vector<Name> names_;
  /* By node: its inputs' numbers. */
  struct Numbers {
    double v[2];
  };
  Vector<Numbers> numbers_;
  int64_t next_id_ = 1;
};

bool Compiler::fail(size_t at, ErrorCode code, string message)
{
  int line = 1, column = 1;
  for (size_t i = 0; i < at; i++) {
    column = text_[i] == '\n' ? 1 : column + 1;
    line += text_[i] == '\n';
  }
  error_ = Error();
  error_.code = code;
  string out = "script line ";
  append_int(out, line);
  append(out, ", column ");
  append_int(out, column);
  append(out, ": ");
  append(out, view(message));
  error_.message = std::move(out);
  return false;
}

bool Compiler::unexpected(const char *wanted)
{
  string message = "expected ";
  append(message, wanted);
  append(message, ", found ");
  if (token_.empty()) {
    append(message, "the end");
  }
  else {
    append_excerpt(message, token_);
  }
  return fail(std::move(message));
}

bool Compiler::next()
{
  while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\n' || text_[pos_] == '\t')) {
    pos_++;
  }
  token_at_ = pos_;
  if (pos_ == text_.size()) {
    token_ = {};
    return true;
  }
  auto digit = [&](size_t i) { return i < text_.size() && text_[i] >= '0' && text_[i] <= '9'; };
  auto letter = [&](size_t i) { return i < text_.size() && is_identifier(text_.substr(i, 1)); };
  if (letter(pos_)) {
    while (letter(pos_) || digit(pos_)) {
      pos_++;
    }
  }
  else if (digit(pos_)) {
    while (digit(pos_) || (pos_ < text_.size() && text_[pos_] == '.') || letter(pos_) ||
           (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-') && (text_[pos_ - 1] | 0x20) == 'e')) {
      pos_++;
    }
  }
  else if (std::string_view("=+-*/();").find(text_[pos_]) != std::string_view::npos) {
    pos_++;
  }
  else {
    return fail("a character that scripts don't have");
  }
  token_ = text_.substr(token_at_, pos_ - token_at_);
  return true;
}

Compiler::Name *Compiler::find(std::string_view name)
{
  for (size_t i = 0; i < names_.size(); i++) {
    if (names_[i].name == name) {
      return &names_[i];
    }
  }
  return nullptr;
}

bool Compiler::add_node(const char *name, const Operand &a, const Operand &b, Operand &out)
{
  Node n;
  n.op = table_.find_op(name);
  const OpDef *op = table_.op(n.op);
  if (!op || op->inputs.size() != 2 || op->outputs.size() != 1 || op->params.size() > 0 ||
      op->inputs[0].type != kFloat || op->inputs[1].type != kFloat || op->outputs[0].type != kFloat) {
    return fail(token_at_, ErrorCode::UnknownOp,
                string("scripts need the op ") + name + " (proc/nodes/columns/number_ops.h)");
  }
  while (find_socket(def_.ins, next_id_) || find_socket(def_.outs, next_id_)) {
    next_id_++;
  }
  n.id = next_id_++;
  n.inputs.append(Input{0, a.source});
  n.inputs.append(Input{1, b.source});
  out = Operand{Source::node(n.id, 0), 0};
  out_.nodes.append(std::move(n));
  numbers_.append(Numbers{{a.number, b.number}});
  return true;
}

bool Compiler::factor(Operand &out, int nesting)
{
  if (nesting > kMaxNesting) {
    return fail("the expression is nested too deeply");
  }
  if (is('(')) {
    if (!next() || !sum(out, nesting + 1)) {
      return false;
    }
    return is(')') ? next() : unexpected("`)`");
  }
  if (is('-')) {
    Operand inner;
    if (!next() || !factor(inner, nesting + 1)) {
      return false;
    }
    if (inner.source.kind == Source::Kind::Value) {
      out = Operand{Source::value(), -inner.number};
      return true;
    }
    return add_node("math.mul", Operand{Source::value(), -1}, inner, out);
  }
  if (is_identifier(token_)) {
    const Name *name = find(token_);
    if (!name) {
      string message = "there is no input or earlier variable ";
      append_excerpt(message, token_);
      return fail(std::move(message));
    }
    out = name->value;
    return next();
  }
  if (token_.empty() || token_[0] < '0' || token_[0] > '9') {
    return unexpected("a number, a name, `-` or `(`");
  }
  out.source = Source::value();
  switch (parse_float(token_, out.number)) {
  case NumberResult::Ok:
    return next();
  case NumberResult::NotFinite:
    return fail("a number that is out of a double's range");
  case NumberResult::Malformed:
    break;
  }
  return unexpected("a number");
}

bool Compiler::product(Operand &out, int nesting)
{
  if (!factor(out, nesting)) {
    return false;
  }
  while (is('*') || is('/')) {
    const char *op = is('*') ? "math.mul" : "math.div";
    const Operand a = out;
    Operand b;
    if (!next() || !factor(b, nesting) || !add_node(op, a, b, out)) {
      return false;
    }
  }
  return true;
}

bool Compiler::sum(Operand &out, int nesting)
{
  if (!product(out, nesting)) {
    return false;
  }
  while (is('+') || is('-')) {
    const char *op = is('+') ? "math.add" : "math.sub";
    const Operand a = out;
    Operand b;
    if (!next() || !product(b, nesting) || !add_node(op, a, b, out)) {
      return false;
    }
  }
  return true;
}

bool Compiler::statement()
{
  Name name;
  name.name = token_;
  if (!is_identifier(token_)) {
    return unexpected("a name to assign to");
  }
  if (const Name *known = find(token_)) {
    return fail(known->input ? "an input can't be assigned" : "the name is assigned a second time");
  }
  if (!next()) {
    return false;
  }
  if (!is('=')) {
    return unexpected("`=`");
  }
  if (!next() || !sum(name.value, 0)) {
    return false;
  }
  if (!is(';')) {
    return unexpected("an operator or `;`");
  }
  names_.append(name);
  return next();
}

bool Compiler::run(Vector<Value, 1> &values)
{
  out_ = Definition();
  out_.label = def_.label;
  out_.ins = def_.ins;
  out_.outs = def_.outs;
  for (const InterfaceSocket &s : def_.ins) {
    names_.append(Name{view(s.name), Operand{Source::in(s.id), 0}, true});
  }
  if (text_.size() > kMaxText) {
    return fail(kMaxText, ErrorCode::TooLarge, "the script is too long");
  }
  if (!next()) {
    return false;
  }
  while (!token_.empty()) {
    if (!statement()) {
      return false;
    }
  }

  auto literal = [&](double number, TypeId type) {
    Value v;
    v.type = kFloat;
    v.f[0] = number;
    values.append(convert(v, type));
  };
  values.clear();
  for (size_t n = 0; n < out_.nodes.size(); n++) {
    for (int i = 0; i < 2; i++) {
      if (out_.nodes[n].inputs[i].source.kind == Source::Kind::Value) {
        literal(numbers_[n].v[i], kFloat);
      }
    }
  }
  for (const InterfaceSocket &s : def_.outs) {
    const Name *name = find(view(s.name));
    if (!name) {
      string message = "the output ";
      append_excerpt(message, view(s.name));
      append(message, " isn't assigned");
      return fail(std::move(message));
    }
    out_.results.append(Input{s.id, name->value.source});
    if (name->value.source.kind == Source::Kind::Value) {
      literal(name->value.number, s.type);
    }
  }
  return true;
}

} // namespace

bool compile_script(const Definition &def, const OpTable &table, Definition &out, Vector<Value, 1> &values,
                    Error &error)
{
  return Compiler(def, table, out, error).run(values);
}

} // namespace ubertopo::proc
