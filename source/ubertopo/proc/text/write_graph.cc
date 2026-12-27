#include "ubertopo/proc/text/format.h"

#include "ubertopo/proc/graph/script.h"

namespace ubertopo::proc {

static void append_number(string &out, double v, bool first)
{
  if (!first) {
    out += ' ';
  }
  append_float(out, v);
}

bool append_literal(string &out, const OpTable &table, const Value &v)
{
  const TypeDef &t = *table.type(v.type);
  switch (t.kind) {
  case TypeKind::Bool:
    append(out, v.b ? "true" : "false");
    return true;
  case TypeKind::Int:
    append_int(out, v.i);
    return true;
  case TypeKind::String:
    append_quoted(out, view(v.s));
    return true;
  case TypeKind::Enum:
    append(out, view(t.items[int(v.i)]));
    return true;
  case TypeKind::Float:
  case TypeKind::Vec2:
  case TypeKind::Vec3:
  case TypeKind::Vec4:
    for (int c = 0; c < components(t.kind); c++) {
      append_number(out, v.f[c], c == 0);
    }
    return true;
  case TypeKind::Opaque:
  case TypeKind::Ref:
  case TypeKind::Snapshot:
  case TypeKind::List:
  case TypeKind::Grid:
  case TypeKind::Pair:
    break;
  }
  return false;
}

static void append_socket(string &out, std::string_view word, const InterfaceSocket &s, const OpTable &table)
{
  append(out, word);
  append_int(out, s.id);
  out += ' ';
  append(out, view(table.type(s.type)->name));
  out += ' ';
  append_quoted(out, view(s.name));
  out += '\n';
}

static void append_source(string &out, const Definition &def, const OpTable &table, const Source &s)
{
  append(out, " = ");
  switch (s.kind) {
  case Source::Kind::None:
    append(out, "none");
    break;
  case Source::Kind::Value:
    append(out, "value");
    break;
  case Source::Kind::In:
    append(out, "in ");
    append_int(out, s.id);
    break;
  case Source::Kind::Node: {
    append_int(out, s.id);
    out += ' ';
    const Node *n = find_node(def, s.id);
    if (n && n->op >= 0) {
      append(out, view(table.op(n->op)->outputs[int(s.output)].name));
    }
    else {
      append_int(out, s.output);
    }
    break;
  }
  }
  out += '\n';
}

DefinitionText write_definition(const Definition &def, const OpTable &table)
{
  DefinitionText out;
  Vector<uint8_t> used;
  used.resize(size_t(table.op_count()));
  string &body = out.body;
  for (const InterfaceSocket &s : def.ins) {
    append_socket(body, "  in ", s, table);
  }
  for (const InterfaceSocket &s : def.outs) {
    append_socket(body, "  out ", s, table);
  }
  if (def.is_script) {
    append(body, "  text ");
    append_quoted(body, view(def.script));
    body += '\n';
    /* its result depends on the versions of the ops it is made of */
    Definition nodes;
    Vector<Value, 1> values;
    Error error;
    compile_script(def, table, nodes, values, error);
    for (const Node &n : nodes.nodes) {
      if (!used[n.op]) {
        used[n.op] = 1;
        out.ops.append(n.op);
      }
    }
  }
  for (const Node &n : def.nodes) {
    append(body, "  node ");
    append_int(body, n.id);
    body += ' ';
    const OpDef *op = table.op(n.op);
    if (op) {
      append(body, view(op->name));
      if (!used[n.op]) {
        used[n.op] = 1;
        out.ops.append(n.op);
      }
    }
    else {
      append(body, "group ");
      out.labels.append(DefinitionText::Label{body.size(), n.group});
    }
    body += '\n';
    for (const Param &p : n.params) {
      append(body, "    param ");
      append(body, view(op->params[p.index].name));
      body += ' ';
      append_literal(body, table, p.value);
      body += '\n';
    }
    for (const Input &in : n.inputs) {
      append(body, "    ");
      if (op) {
        append(body, view(op->inputs[int(in.key)].name));
      }
      else {
        append_int(body, in.key);
      }
      append_source(body, def, table, in.source);
    }
  }
  for (const Input &r : def.results) {
    append(body, "  result ");
    append_int(body, r.key);
    append_source(body, def, table, r.source);
  }
  return out;
}

/* Op indices depend on the order in which a table was filled, so the text orders ops by name. */
static void sort_ops(Vector<int> &ops, const OpTable &table)
{
  ops.sort([&](int a, int b) { return view(table.op(a)->name).compare(view(table.op(b)->name)); });
}

static void append_label(string &out, int number)
{
  out += 'd';
  append_int(out, number);
}

GraphText assemble(const Program &program, const OpTable &table, const Layout &layout,
                   const Vector<DefinitionText> &texts)
{
  GraphText out;
  out.defs.resize(program.defs.size());

  Vector<uint8_t> used;
  Vector<int> ops;
  used.resize(size_t(table.op_count()));
  for (int d : layout.order) {
    for (int op : texts[d].ops) {
      if (!used[op]) {
        used[op] = 1;
        ops.append(op);
      }
    }
  }
  sort_ops(ops, table);
  append(out.text, "ubertopo-proc 1\n");
  for (int i : ops) {
    append(out.text, "op ");
    append(out.text, view(table.op(i)->name));
    out.text += ' ';
    append_int(out.text, table.op(i)->version);
    out.text += '\n';
  }

  for (int d : layout.order) {
    const DefinitionText &t = texts[d];
    append(out.text, "def ");
    append_label(out.text, layout.number[d]);
    append(out.text, d == program.root ? " root\n" : program.defs[d].is_script ? " script\n" : " group\n");

    litestl::hash::Hasher128 h(ident::tag::ProcDefinition);
    Vector<int> own = t.ops;
    sort_ops(own, table);
    h.u64(own.size());
    for (int i : own) {
      h.str(view(table.op(i)->name)).u32(table.op(i)->version);
    }
    const std::string_view body = view(t.body);
    size_t from = 0;
    for (const DefinitionText::Label &l : t.labels) {
      const std::string_view piece = body.substr(from, l.at - from);
      from = l.at;
      append(out.text, piece);
      append_label(out.text, layout.number[l.def]);
      h.str(piece).h128(out.defs[l.def]);
    }
    append(out.text, body.substr(from));
    h.str(body.substr(from));
    out.defs[d] = h.finish();
  }
  append(out.text, "end\n");
  out.hash = hash_graph_text(view(out.text));
  return out;
}

GraphText write_graph(const Program &program, const OpTable &table, const Layout &layout)
{
  Vector<DefinitionText> texts;
  texts.resize(program.defs.size());
  for (int d : layout.order) {
    texts[d] = write_definition(program.defs[d], table);
  }
  return assemble(program, table, layout, texts);
}

Hash128 hash_graph_text(std::string_view text)
{
  return ident::derive(ident::tag::ProcText, text);
}

} // namespace ubertopo::proc
