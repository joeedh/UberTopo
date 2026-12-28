#pragma once

/* A line of text for each type and op of a table, as data/proc/all_ops.txt has them. */

#include "ubertopo/proc/graph/op_table.h"
#include "ubertopo/proc/text/text.h"

#include <string>

namespace ubertopo::test {

using namespace ubertopo::proc;

inline const char *kind_name(TypeKind kind)
{
  constexpr const char *kNames[] = {"bool", "int",    "float", "string",   "vec2", "vec3", "vec4",
                                    "enum", "opaque", "ref",   "snapshot", "list", "grid", "pair"};
  return kNames[int(kind)];
}

/** A default. @p items are an enum's. */
inline void add_value(string &out, TypeKind kind, const Vector<string> &items, const Value &v)
{
  if (v.is_none()) {
    return;
  }
  append(out, "=");
  switch (kind) {
  case TypeKind::Bool:
    append(out, v.b ? "true" : "false");
    break;
  case TypeKind::Int:
    append_int(out, v.i);
    break;
  case TypeKind::Enum:
    append(out, view(items[size_t(v.i)]));
    break;
  case TypeKind::String:
    append_quoted(out, view(v.s));
    break;
  case TypeKind::List:
    append_int(out, as_list(v.object.get()) ? as_list(v.object.get())->size() : 0);
    append(out, " entries");
    break;
  default:
    for (int c = 0; c < components(kind); c++) {
      append(out, c ? "," : "");
      append_float(out, v.f[c]);
    }
  }
}
inline void add_socket(string &out, const OpTable &table, const string &name, TypeId type,
                       const Value &value = Value())
{
  const TypeDef &def = *table.type(type);
  append(out, " ");
  append(out, view(name));
  append(out, ":");
  append(out, view(def.name));
  add_value(out, def.kind, def.items, value);
}

/** Without the end of the line. */
inline std::string type_line(const OpTable &table, TypeId type)
{
  const TypeDef &def = *table.type(type);
  string out("type ");
  append(out, view(def.name));
  append(out, " ");
  append(out, kind_name(def.kind));
  for (const string &item : def.items) {
    append(out, " ");
    append(out, view(item));
  }
  if (def.list) {
    for (size_t i = 0; i < def.list->fields.size(); i++) {
      const ListType::Field &f = def.list->fields[i];
      add_socket(out, table, f.name, f.type, f.default_value);
      append(out, int(i) == def.list->key ? " (key)" : "");
    }
  }
  return out.c_str();
}

/** Without the end of the line. The op doesn't have to be in the table, which gives the names of the types. */
inline std::string op_line(const OpTable &table, const OpDef &op)
{
  string out("op ");
  append(out, view(op.name));
  append(out, " ");
  append_int(out, op.version);
  append(out, op.tier == OpTier::Exact ? " exact" : " fast");
  append(out, op.role == OpRole::Switch ? " switch" : op.role == OpRole::Plain ? "" : " feedback");
  for (const InputDef &in : op.inputs) {
    append(out, in.optional ? " optional" : " in");
    add_socket(out, table, in.name, in.type, in.default_value);
  }
  for (const ParamDef &param : op.params) {
    append(out, param.structural ? " structural" : " param");
    add_socket(out, table, param.name, param.type, param.default_value);
  }
  for (const OutputDef &o : op.outputs) {
    append(out, " out");
    add_socket(out, table, o.name, o.type);
  }
  return out.c_str();
}

/** All types and then all ops, in the table's order. */
inline std::string describe(const OpTable &table)
{
  std::string out;
  for (TypeId t = 0; t < table.type_count(); t++) {
    out += type_line(table, t) + "\n";
  }
  for (int i = 0; i < table.op_count(); i++) {
    out += op_line(table, *table.op(i)) + "\n";
  }
  return out;
}

} // namespace ubertopo::test
