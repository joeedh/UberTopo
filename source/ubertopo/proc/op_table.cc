#include "ubertopo/proc/op_table.h"

#include <cmath>

namespace ubertopo::proc {

OpTable::OpTable()
{
  /* In the order of the kBool... constants. */
  const struct {
    const char *name;
    TypeKind kind;
  } builtin[] = {
      {"bool", TypeKind::Bool},
      {"int", TypeKind::Int},
      {"float", TypeKind::Float},
      {"string", TypeKind::String},
      {"vec2", TypeKind::Vec2},
      {"vec3", TypeKind::Vec3},
      {"vec4", TypeKind::Vec4},
      {"pair", TypeKind::Pair},
  };
  for (const auto &b : builtin) {
    TypeDef def;
    def.name = b.name;
    def.kind = b.kind;
    types_.append(std::move(def));
  }
}

static int refuse(string &why, std::string_view name, std::string_view text)
{
  why = string();
  append_excerpt(why, name);
  append(why, " ");
  append(why, text);
  return -1;
}

TypeId OpTable::find_type(std::string_view name) const
{
  for (size_t i = 0; i < types_.size(); i++) {
    if (view(types_[i].name) == name) {
      return TypeId(i);
    }
  }
  return kNoType;
}

int OpTable::find_op(std::string_view name) const
{
  for (size_t i = 0; i < ops_.size(); i++) {
    if (view(ops_[i].name) == name) {
      return int(i);
    }
  }
  return -1;
}

bool OpTable::has_literal(TypeId id) const
{
  const TypeDef *t = type(id);
  return t && t->kind <= TypeKind::Enum;
}

TypeId OpTable::add_type(TypeDef def, string &why)
{
  const std::string_view name = view(def.name);
  if (!is_dotted_name(name)) {
    return refuse(why, name, "isn't a type name");
  }
  if (find_type(name) != kNoType) {
    return refuse(why, name, "is a type already");
  }
  const bool object = def.kind == TypeKind::Opaque || def.kind == TypeKind::Ref;
  if (object ? !def.fns.empty() && !def.fns.complete() : !def.fns.empty()) {
    return refuse(why, name, "has functions that its kind doesn't take, or only some of them");
  }
  switch (def.kind) {
  case TypeKind::Opaque:
  case TypeKind::Ref:
    break;
  case TypeKind::Enum:
    if (def.items.size() == 0) {
      return refuse(why, name, "is an enum without names");
    }
    for (size_t i = 0; i < def.items.size(); i++) {
      const std::string_view item = view(def.items[i]);
      if (!is_identifier(item) || item == "none") {
        return refuse(why, item, "can't be the name of an enum's item");
      }
      for (size_t j = 0; j < i; j++) {
        if (view(def.items[j]) == item) {
          return refuse(why, item, "is in the enum twice");
        }
      }
    }
    break;
  case TypeKind::Snapshot:
    if (name == "value" || name == "input" || name == "graph" || name == "end") {
      return refuse(why, name, "is a word of the values text, so no snapshot can have the name");
    }
    if (!is_identifier(view(def.row)) || def.columns < 1 || def.columns > 4) {
      return refuse(why, name, "needs a row name and 1 to 4 columns");
    }
    break;
  default:
    return refuse(why, name, "has a kind that only the built-in types have");
  }
  types_.append(std::move(def));
  return TypeId(types_.size()) - 1;
}

bool OpTable::valid_default(const Value &v, TypeId type) const
{
  return v.is_none() || (has_literal(type) && check_value(*this, v, type) == ValueFault::Ok);
}

int OpTable::add_op(OpDef op, string &why)
{
  if (op.role != OpRole::Plain) {
    return refuse(why, view(op.name), "has a feedback role: add_feedback makes those ops");
  }
  return insert(std::move(op), why);
}

int OpTable::insert(OpDef op, string &why)
{
  const std::string_view name = view(op.name);
  if (!is_dotted_name(name) || name == "group") {
    return refuse(why, name, "isn't an op name");
  }
  if (find_op(name) >= 0) {
    return refuse(why, name, "is an op already");
  }
  if (op.version == 0) {
    return refuse(why, name, "needs a version from 1");
  }
  /* A parameter and an input are both addressed as node.name, so they share their names. */
  auto taken = [&](std::string_view n, size_t inputs, size_t params) {
    for (size_t i = 0; i < inputs; i++) {
      if (view(op.inputs[i].name) == n) {
        return true;
      }
    }
    for (size_t i = 0; i < params; i++) {
      if (view(op.params[i].name) == n) {
        return true;
      }
    }
    return false;
  };
  const bool plain = op.role == OpRole::Plain;
  auto socket_ok = [&](TypeId id) {
    const TypeDef *t = type(id);
    return t && t->kind != TypeKind::Snapshot && (t->kind != TypeKind::Pair || !plain);
  };
  for (size_t i = 0; i < op.inputs.size(); i++) {
    const InputDef &in = op.inputs[i];
    if (!is_identifier(view(in.name)) || taken(view(in.name), i, 0)) {
      return refuse(why, view(in.name), "can't be the name of an input, or is there twice");
    }
    if (!socket_ok(in.type) || !valid_default(in.default_value, in.type)) {
      return refuse(why, view(in.name), "has a type or a default that an input can't have");
    }
  }
  for (size_t i = 0; i < op.outputs.size(); i++) {
    const OutputDef &out = op.outputs[i];
    bool ok = is_identifier(view(out.name)) && socket_ok(out.type);
    for (size_t j = 0; j < i; j++) {
      ok = ok && view(op.outputs[j].name) != view(out.name);
    }
    if (!ok) {
      return refuse(why, view(out.name), "can't be an output: its name, its type, or there twice");
    }
  }
  for (size_t i = 0; i < op.params.size(); i++) {
    const ParamDef &p = op.params[i];
    if (!is_identifier(view(p.name)) || taken(view(p.name), op.inputs.size(), i)) {
      return refuse(why, view(p.name), "can't be the name of a parameter, or is there twice");
    }
    const TypeDef *t = type(p.type);
    if (t && t->kind == TypeKind::Ref) {
      return refuse(why, view(p.name), "is a Ref parameter: a Ref has to come from a node (DEC-025)");
    }
    const bool snapshot = t && t->kind == TypeKind::Snapshot && !p.structural;
    if ((!has_literal(p.type) && !snapshot) || !valid_default(p.default_value, p.type)) {
      return refuse(why, view(p.name), "has a type or a default that a parameter can't have");
    }
  }
  ops_.append(std::move(op));
  return int(ops_.size()) - 1;
}

int OpTable::add_feedback(TypeId value, string &why)
{
  const TypeDef *t = type(value);
  if (!t || t->kind == TypeKind::Snapshot || t->kind == TypeKind::Pair) {
    return refuse(why, t ? view(t->name) : std::string_view(), "can't be fed back");
  }
  OpDef read, write;
  read.name = string("feedback.read.") + t->name;
  read.role = OpRole::FeedbackRead;
  read.inputs.append(InputDef{"initial", value, false, Value()});
  read.outputs.append(OutputDef{"value", value});
  read.outputs.append(OutputDef{"pair", kPair});
  write.name = string("feedback.write.") + t->name;
  write.role = OpRole::FeedbackWrite;
  write.inputs.append(InputDef{"pair", kPair, false, Value()});
  write.inputs.append(InputDef{"value", value, false, Value()});
  if (find_op(view(write.name)) >= 0) {
    return refuse(why, view(write.name), "is an op already");
  }
  const int index = insert(std::move(read), why);
  if (index >= 0) {
    insert(std::move(write), why);
  }
  return index;
}

ValueFault check_value(const OpTable &table, const Value &v, TypeId type)
{
  const TypeDef *t = table.type(type);
  if (!t || v.type != type) {
    return ValueFault::WrongType;
  }
  int numbers = 0;
  switch (t->kind) {
  case TypeKind::Bool:
  case TypeKind::Int:
  case TypeKind::String:
    return ValueFault::Ok;
  case TypeKind::Enum:
    return v.i >= 0 && size_t(v.i) < t->items.size() ? ValueFault::Ok : ValueFault::WrongType;
  case TypeKind::Float:
    numbers = 1;
    break;
  case TypeKind::Vec2:
    numbers = 2;
    break;
  case TypeKind::Vec3:
    numbers = 3;
    break;
  case TypeKind::Vec4:
    numbers = 4;
    break;
  case TypeKind::Snapshot:
    for (const SnapshotRow &row : v.rows) {
      for (int c = 0; c < t->columns; c++) {
        if (!std::isfinite(row.v[c])) {
          return ValueFault::NotFinite;
        }
      }
    }
    return ValueFault::Ok;
  default:
    return ValueFault::WrongType;
  }
  for (int c = 0; c < numbers; c++) {
    if (!std::isfinite(v.f[c])) {
      return ValueFault::NotFinite;
    }
  }
  return ValueFault::Ok;
}

} // namespace ubertopo::proc
