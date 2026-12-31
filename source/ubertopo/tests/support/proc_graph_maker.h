#pragma once

/* Writes the text of a graph node by node, together with its literals. For tests whose graphs would be long as text. */

#include "proc_bench.h"

#include <map>

namespace ubertopo::test {

/** What an input or a parameter gets: a link as the text names it (`7 items`, `in 801`, `none`), or a literal. A
 * structural parameter gets its text: the string itself without quotes, or the name of the enum's item. */
struct From {
  From(const char *link) : text(link) {}
  From(std::string link) : text(std::move(link)) {}
  From(const string &link) : text(link.c_str()) {}
  From(Value v) : literal(std::move(v)), is_literal(true) {}
  std::string text;
  Value literal;
  bool is_literal = false;
};

/** One definition. The nodes are numbered from 1, the inputs from 801 and the outputs from 901, in the order in which
 * they are added. */
class DefMaker {
public:
  DefMaker(const OpTable &table, const char *label) : table_(&table), label_(label) {}

  const OpTable &table() const
  {
    return *table_;
  }

  /** Without @p name, the socket is called by its number. */
  std::string in(const char *type, const std::string &name = "")
  {
    const std::string id = std::to_string(801 + int(ins_++));
    head_ += "  in " + id + " " + type + " \"" + (name.empty() ? id : name) + "\"\n";
    return "in " + id;
  }
  void out(const char *type, const std::string &from, const std::string &name = "")
  {
    const std::string id = std::to_string(901 + int(outs_++));
    out_lines_ += "  out " + id + " " + type + " \"" + (name.empty() ? id : name) + "\"\n";
    results_ += "  result " + id + " = " + from + "\n";
  }

  /** Adds a node and returns its first output, or `none` if the op has no output. An input that @p given doesn't name
   * is `none` if it is optional, and otherwise has its default. All structural parameters have to be there. */
  std::string add(const char *name, const std::map<std::string, From> &given)
  {
    const OpDef *op = table_->op(table_->find_op(name));
    if (!op) {
      fprintf(stderr, "no op %s\n", name);
      UT_CHECK(false);
      return "none";
    }
    const int id = ++nodes_;
    size_t used = 0;
    std::string params, inputs;
    for (int i = 0; i < int(op->params.size()); i++) {
      const ParamDef &p = op->params[i];
      const auto from = given.find(p.name.c_str());
      used += from != given.end();
      if (!p.structural) {
        if (from != given.end()) {
          literals_.push_back({id, ValueSlot::Kind::Param, i, from->second.literal});
        }
        continue;
      }
      UT_CHECK(from != given.end());
      string text;
      if (from != given.end()) {
        p.type == kString ? append_quoted(text, from->second.text) : append(text, from->second.text);
      }
      params += std::string("    param ") + p.name.c_str() + " " + text.c_str() + "\n";
    }
    for (int i = 0; i < int(op->inputs.size()); i++) {
      const InputDef &p = op->inputs[i];
      const auto from = given.find(p.name.c_str());
      used += from != given.end();
      std::string text = p.optional ? "none" : "value";
      if (from != given.end() && !from->second.is_literal) {
        text = from->second.text;
      }
      else if (from != given.end() || (!p.optional && !p.default_value.is_none())) {
        text = "value";
        literals_.push_back(
            {id, ValueSlot::Kind::Input, i, from != given.end() ? from->second.literal : p.default_value});
      }
      inputs += std::string("    ") + p.name.c_str() + " = " + text + "\n";
    }
    if (used != given.size()) {
      fprintf(stderr, "%s has no input or parameter with one of the names\n", name);
      UT_CHECK(false);
    }
    body_ += "  node " + std::to_string(id) + " " + name + "\n" + params + inputs;
    return op->outputs.size() == 0 ? "none" : std::to_string(id) + " " + op->outputs[0].name.c_str();
  }

  /** Adds a node for the group @p label and returns its outputs. */
  std::vector<std::string> group(const char *label, int outputs, const std::vector<From> &inputs = {})
  {
    const int id = ++nodes_;
    body_ += "  node " + std::to_string(id) + " group " + label + "\n";
    for (size_t i = 0; i < inputs.size(); i++) {
      const int64_t socket = 801 + int64_t(i);
      if (inputs[i].is_literal) {
        literals_.push_back({id, ValueSlot::Kind::Input, socket, inputs[i].literal});
      }
      body_ += "    " + std::to_string(socket) + " = " + (inputs[i].is_literal ? "value" : inputs[i].text) + "\n";
    }
    std::vector<std::string> out;
    for (int i = 0; i < outputs; i++) {
      out.push_back(std::to_string(id) + " " + std::to_string(901 + i));
    }
    return out;
  }

  std::string text(bool root) const
  {
    return "def " + label_ + (root ? " root\n" : " group\n") + head_ + out_lines_ + body_ + results_;
  }
  void set_literals(Bench &b) const
  {
    for (const Literal &v : literals_) {
      b.set(label_.c_str(), v.node, v.value, v.kind, v.key);
    }
  }

private:
  struct Literal {
    int64_t node;
    ValueSlot::Kind kind;
    int64_t key;
    Value value;
  };
  const OpTable *table_;
  std::string label_, head_, out_lines_, body_, results_;
  int ins_ = 0, outs_ = 0, nodes_ = 0;
  std::vector<Literal> literals_;
};

/** The other output @p name of the node that has the output @p first. */
inline std::string other_output(const std::string &first, const char *name)
{
  return first.substr(0, first.find(' ') + 1) + name;
}

/** Gives @p b the graph of @p defs, whose last one is the root, with its literals. The cache and the state stay. */
inline void use_defs(Bench &b, const std::vector<const DefMaker *> &defs)
{
  std::string text;
  for (const DefMaker *def : defs) {
    text += def->text(def == defs.back());
  }
  b.use(graph_text(text));
  for (const DefMaker *def : defs) {
    def->set_literals(b);
  }
}

} // namespace ubertopo::test
