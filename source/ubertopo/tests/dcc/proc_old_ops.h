#pragma once

/* Migrates a node of every op that there ever was (support/op_history.h), and says what is wrong with what comes out.
 * test_dcc_proc_old_ops does it with the product's ops, and with tables that have a mistake in them.
 *
 * A node is made in a graph of its own, which is then copied: a copy is read like a file, so its nodes are migrated. */

#include "proc_migration_rig.h"

#include "ubertopo/dcc/proc/migrate.h"

namespace {

using ubertopo::test::Lived;
using ubertopo::test::OpHistory;
using ubertopo::test::OpLine;
using ubertopo::test::SocketLine;
using ubertopo::test::TypeLine;

class OldOps {
public:
  OldOps(Doc &d, const std::string &all, const std::string &old)
      : d_(d), history_(all, old), wrong(ubertopo::test::check_history(history_, d.table))
  {
  }

private:
  Doc &d_;
  const OpHistory history_;

public:
  std::vector<std::string> wrong;
  int graphs = 0;

  void run()
  {
    for (const auto &[name, lines] : history_.ops) {
      for (size_t i = 0; i < lines.size(); i++) {
        const Lived<OpLine> &old = lines[i];
        if (old.line.role == "feedback" || !matters(old)) {
          continue;
        }
        what_ = "a node of " + name + " " + std::to_string(old.line.version);
        if (i + 1 < lines.size() && !d_.rt.findExt<dcc::detail::Migrations>()->step(name, old.line.version)) {
          compare(old.line, lines[i + 1].line);
        }
        migrate(old, 0, true);
        for (size_t v = 0, count = rounds(old); v < count; v++) {
          migrate(old, v, false);
        }
      }
    }
  }

private:
  std::string what_;

  void say(const std::string &text)
  {
    const std::string line = what_ + ": " + text;
    if (std::find(wrong.begin(), wrong.end(), line) == wrong.end()) {
      wrong.push_back(line);
    }
  }
  proc::TypeKind kind(const std::string &type) const
  {
    const proc::TypeDef *t = d_.table.type(d_.table.find_type(type));
    return t ? t->kind : proc::TypeKind::Opaque;
  }
  /* The lines that a type had while the op's line was the present one. An enum has all items that it ever had, since
   * they are there without a version. */
  std::vector<const TypeLine *> layouts(const Lived<OpLine> &op, const std::string &type) const
  {
    std::vector<const TypeLine *> out;
    const auto found = history_.types.find(type);
    if (found != history_.types.end()) {
      for (const Lived<TypeLine> &l : found->second) {
        if (l.overlaps(op.from, op.to)) {
          out.push_back(&l.line);
        }
      }
    }
    return out;
  }
  std::vector<std::string> items(const std::string &type) const
  {
    std::vector<std::string> out;
    const auto found = history_.types.find(type);
    if (found != history_.types.end()) {
      for (const Lived<TypeLine> &l : found->second) {
        for (const std::string &item : l.line.items) {
          if (std::find(out.begin(), out.end(), item) == out.end()) {
            out.push_back(item);
          }
        }
      }
    }
    return out;
  }
  static std::string kind_in(const std::vector<const TypeLine *> &lines)
  {
    return lines.empty() ? "" : lines.back()->kind;
  }
  /* An op of today can only have changed with the layout of a list, or an enum's items. */
  bool matters(const Lived<OpLine> &op) const
  {
    bool out = op.to != history_.today;
    for (const auto *list : {&op.line.inputs, &op.line.params}) {
      for (const SocketLine &s : *list) {
        const auto found = history_.types.find(s.type);
        out = out || (found != history_.types.end() && found->second.size() > 1);
      }
    }
    return out;
  }
  /* So many that every item and every layout is used. */
  size_t rounds(const Lived<OpLine> &op) const
  {
    size_t out = 1;
    for (const auto *list : {&op.line.inputs, &op.line.params}) {
      for (const SocketLine &s : *list) {
        const auto lines = layouts(op, s.type);
        out = std::max(out, items(s.type).size());
        if (kind_in(lines) != "list") {
          continue;
        }
        for (const TypeLine *l : lines) {
          for (const SocketLine &f : l->fields) {
            out = std::max(out, lines.size() * items(f.type).size());
          }
        }
        out = std::max(out, lines.size());
      }
    }
    return out;
  }

  /* Some value of a type, or none if it has no literals. No number is whole, so that one can't pass as an int. */
  cd::PropValue value(const Lived<OpLine> &op, const std::string &type, size_t round) const
  {
    using P = cd::PropValue;
    const auto lines = layouts(op, type);
    const std::string kind = kind_in(lines);
    if (kind == "enum") {
      const std::vector<std::string> all = items(type);
      return P::ofString(all[round % all.size()]);
    }
    if (kind == "list") {
      proc::Vector<P::Field> fields;
      for (const SocketLine &f : lines[round % lines.size()]->fields) {
        fields.append(P::Field{f.name.c_str(), value(op, f.type, round / lines.size())});
      }
      proc::Vector<P> entries;
      entries.append(P::ofStruct(std::move(fields)));
      return P::ofList(std::move(entries));
    }
    return type == "bool"   ? P::ofBool(round % 2 == 0) :
           type == "int"    ? P::ofInt(3) :
           type == "float"  ? P::ofFloat(2.5) :
           type == "string" ? P::ofString("text") :
           type == "vec2"   ? P::ofVec2(1.5, 2.5) :
           type == "vec3"   ? P::ofVec3(1.5, 2.5, 3.5) :
           type == "vec4"   ? P::ofVec4(1.5, 2.5, 3.5, 4.5) :
                              P();
  }

  /* Without a step, everything in the old line is still there, with the same type. What was added has a default or is
   * optional. */
  void compare(const OpLine &old, const OpLine &now)
  {
    const auto kept = [&](const std::vector<SocketLine> &a, const std::vector<SocketLine> &b, const char *what) {
      for (const SocketLine &s : a) {
        const SocketLine *same = find(b, today(old, s.name));
        if (!same || same->type != s.type) {
          say(std::string("the ") + what + " " + s.name + (same ? " has another type" : " is gone") +
              " in the next version, and there is no step");
        }
        else if (s.optional && !same->optional && !same->has_value) {
          say(std::string("the ") + what + " " + s.name + " was optional and has no default now, and there is no step");
        }
      }
    };
    const auto added = [&](const std::vector<SocketLine> &a, const std::vector<SocketLine> &b, const char *what) {
      for (const SocketLine &s : b) {
        bool is_new = true;
        for (const SocketLine &o : a) {
          is_new = is_new && today(old, o.name) != s.name;
        }
        if (is_new && !s.optional && !s.has_value && kind(s.type) != proc::TypeKind::List) {
          say(std::string("the new ") + what + " " + s.name + " is neither optional nor has a default, and there is no " +
              "step");
        }
      }
    };
    kept(old.inputs, now.inputs, "input");
    kept(old.params, now.params, "parameter");
    kept(old.outputs, now.outputs, "output");
    added(old.inputs, now.inputs, "input");
    added(old.params, now.params, "parameter");
  }
  static const SocketLine *find(const std::vector<SocketLine> &list, const std::string &name)
  {
    for (const SocketLine &s : list) {
      if (s.name == name) {
        return &s;
      }
    }
    return nullptr;
  }
  /* The name of an input now. Those of `NAME.add` are the fields of a list, which can have former names. */
  std::string today(const OpLine &op, const std::string &name) const
  {
    const size_t dot = op.name.rfind(".add");
    const proc::TypeDef *list =
        dot == std::string::npos ? nullptr : d_.table.type(d_.table.find_type(op.name.substr(0, dot)));
    const std::string now = list && list->kind == proc::TypeKind::List ? ubertopo::test::name_today(*list, name) : "";
    return now.empty() ? name : now;
  }

  /* One node, whose inputs are all linked, or have a value where a value is possible. */
  void migrate(const Lived<OpLine> &old, size_t round, bool linked)
  {
    constexpr int64_t kNode = 2, kSource = 1, kSink = 3;
    const Graph g = d_.make(("old " + std::to_string(graphs++)).c_str());
    NodeText n{kNode, old.line.name.c_str(), old.line.version};
    std::vector<LinkText> links;
    for (const SocketLine &s : old.line.inputs) {
      const cd::PropValue v = value(old, s.type, round);
      if (linked || v.isUndefined() || v.type() == cd::PropValue::Type::List) {
        links.push_back({kSource, s.name, kNode, s.name});
      }
      else {
        n.values.push_back({s.name, v});
      }
    }
    for (const SocketLine &s : old.line.params) {
      const cd::PropValue v = value(old, s.type, round);
      if (!v.isUndefined()) {
        n.params.push_back({s.name, v});
      }
    }
    for (const SocketLine &s : old.line.outputs) {
      links.push_back({kNode, s.name, kSink, s.name});
    }
    put(g, {{kSource, "test source"}, n, {kSink, "test sink"}}, links);
    const cd::Result<cd::PropertyBag> out = d_.run(cd::kDuplicateBlockCommand, {{"block", Doc::pointer(g)}});
    const cd::PropValue *copy = out.ok() ? out->get("block") : nullptr;
    const cd::StableRef *ref = copy ? copy->tryPointer() : nullptr;
    if (!ref) {
      say("the graph can't be read");
      return;
    }
    check(old, d_.graph(d_.lib.find(ref->owner.block)), kSource, kSink);
  }
  void check(const Lived<OpLine> &old, const Graph &g, int64_t source, int64_t sink)
  {
    for (const cd::GraphUpgradeNote &n : g.def->upgradeReport().notes) {
      const std::string text = str(n.text);
      if (n.kind == cd::GraphUpgradeNote::Kind::Failed && !text.starts_with(dcc::detail::kBroken)) {
        return; /* a step says that it can't be done */
      }
      say(text);
    }
    g.def->forEachNode([&](const cd::GraphNode &n) {
      if (n.id().value != source && n.id().value != sink) {
        check_node(n);
      }
    });
    g.def->forEachLink([&](const cd::GraphLink &l) {
      const proc::OpDef *a = op_of(*l.from), *b = op_of(*l.to);
      const SocketLine *out = l.from->id().value == source ? find(old.line.inputs, str(l.fromKey)) : nullptr;
      const SocketLine *in = l.to->id().value == sink ? find(old.line.outputs, str(l.toKey)) : nullptr;
      const std::string given = a ? type_of(a->outputs, l.fromKey) : out ? out->type : "";
      const std::string taken = b ? type_of(b->inputs, l.toKey) : in ? in->type : "";
      if (given.empty() || taken.empty()) {
        return; /* check_node() has said it, or a warning */
      }
      if (!proc::OpTable::converts(d_.table.find_type(given), d_.table.find_type(taken)) ||
          d_.table.find_type(given) < 0) {
        say("a link gives " + given + " to " + str(l.toKey) + ", which takes " + taken);
      }
    });
  }
  template <typename Defs> std::string type_of(const Defs &defs, const proc::string &name) const
  {
    for (const auto &s : defs) {
      if (s.name == name) {
        return str(d_.table.type(s.type)->name);
      }
    }
    return "";
  }
  const proc::OpDef *op_of(const cd::GraphNode &n) const
  {
    const std::string_view op = dcc::detail::op_of_type(std::string_view(n.typeName().c_str()));
    return op.empty() ? nullptr : d_.table.op(d_.table.find_op(op));
  }
  static bool has(const cd::NodeValues &values, const proc::string &name)
  {
    for (const cd::NodeValue &v : values) {
      if (v.name == name) {
        return true;
      }
    }
    return false;
  }
  void check_node(const cd::GraphNode &n)
  {
    const proc::OpDef *op = op_of(n);
    const std::string name = str(n.typeName());
    if (!op || op->version != n.typeVersion()) {
      say("it ends as version " + std::to_string(n.typeVersion()) + " of " + name + ", which isn't there");
      return;
    }
    for (const proc::InputDef &in : op->inputs) {
      const bool given = n.linkInto(std::string_view(in.name.c_str())) || has(n.literals(), in.name);
      if (!given && !in.optional && in.default_value.is_none()) {
        say("the input " + str(in.name) + " of " + name + " gets nothing and has no default");
      }
    }
    for (const cd::NodeValue &v : n.params()) {
      /* a list's fields can be other ones now, though the line of the op is the same */
      const int i = n.type() ? n.type()->paramIndex(std::string_view(v.name.c_str())) : -1;
      const cd::Status fits = i < 0 ? cd::Status() : cd::coerce(n.type()->params[i].def, v.value).status();
      if (!fits.ok()) {
        say("the parameter " + str(v.name) + " doesn't fit: " + str(fits.message()));
      }
    }
    for (const proc::ParamDef &p : op->params) {
      /* a list is empty, and which block it was isn't known here */
      const proc::TypeKind k = d_.table.type(p.type)->kind;
      if (k <= proc::TypeKind::Enum && !has(n.params(), p.name) && p.default_value.is_none()) {
        say("the parameter " + str(p.name) + " of " + name + " gets nothing and has no default");
      }
    }
  }
};

/* What is wrong with the lines of all_ops.txt and old_ops.txt, for a program with these ops and steps. */
inline std::vector<std::string> check_old_ops(Doc &d, const std::string &all, const std::string &old,
                                              int *graphs = nullptr)
{
  OldOps check(d, all, old);
  check.run();
  if (graphs) {
    *graphs = check.graphs;
  }
  return check.wrong;
}

} // namespace
