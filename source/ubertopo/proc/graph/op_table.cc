#include "ubertopo/proc/graph/op_table.h"

#include "ubertopo/proc/value/grid.h"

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

/* Whether each former name leads to one of today, and is none itself. @p known says whether a name is one of today. */
template <typename Known> static bool check_former(const Vector<FormerName> &former, const Known &known, string &why)
{
  for (size_t i = 0; i < former.size(); i++) {
    const std::string_view old = view(former[i].old);
    if (!is_identifier(old) || known(old)) {
      refuse(why, old, "can't be a former name: it isn't a name, or it is one of today");
      return false;
    }
    if (!known(view(former[i].now))) {
      refuse(why, view(former[i].now), "is what a former name leads to, and it isn't a name of today");
      return false;
    }
    for (size_t j = 0; j < i; j++) {
      if (view(former[j].old) == old) {
        refuse(why, old, "is a former name twice");
        return false;
      }
    }
  }
  return true;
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
  if (def.former.size() > 0 && def.kind != TypeKind::Enum) {
    return refuse(why, name, "has former names and isn't an enum");
  }
  const bool object = def.kind == TypeKind::Opaque || def.kind == TypeKind::Ref;
  if (object ? !def.fns.empty() && !def.fns.complete() : !def.fns.empty()) {
    return refuse(why, name, "has functions that its kind doesn't take, or only some of them");
  }
  switch (def.kind) {
  case TypeKind::Opaque:
  case TypeKind::Ref:
  case TypeKind::Grid:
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
    if (!check_former(
            def.former,
            [&](std::string_view name) {
              for (const string &item : def.items) {
                if (view(item) == name) {
                  return true;
                }
              }
              return false;
            },
            why))
    {
      return kNoType;
    }
    break;
  case TypeKind::List:
    return refuse(why, name, "is a list type, which only add_list makes");
  case TypeKind::Snapshot:
    if (name == "value" || name == "input" || name == "graph" || name == "end" || name == "list" ||
        name == "grid" || name == "row") {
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

bool OpTable::valid_list_default(const Value &v, TypeId type) const
{
  Vector<PersistentId> names;
  string why;
  return v.is_none() || (check_value(*this, v, type) == ValueFault::Ok &&
                         (!v.object || name_entries(*as_list(v.object.get()), names, why)));
}

TypeId OpTable::add_list(ListDef def, string &why)
{
  const std::string_view name = view(def.name);
  if (!is_dotted_name(name)) {
    return refuse(why, name, "isn't a type name");
  }
  if (find_type(name) != kNoType) {
    return refuse(why, name, "is a type already");
  }
  const string op_name = def.name + ".add";
  if (find_op(view(op_name)) >= 0) {
    return refuse(why, view(op_name), "is an op already");
  }
  if (def.fields.size() == 0) {
    return refuse(why, name, "is a list type without fields");
  }

  ListType list;
  list.name = def.name;
  OpDef add;
  add.name = op_name;
  add.version = def.version;
  add.fn = add_list_entry;
  add.tier = OpTier::Exact;
  const TypeId id = TypeId(types_.size());
  add.inputs.append(InputDef{"before", id, true, Value()});
  add.outputs.append(OutputDef{"items", id});
  for (const FieldDef &f : def.fields) {
    const std::string_view field = view(f.name);
    if (!is_identifier(field)) {
      return refuse(why, field, "can't be the name of a field");
    }
    if (field == "length" || field == "active" || field == "before") {
      /* the first two are words of coredcc's lists, and NAME.add has an input `before` */
      return refuse(why, field, "is a word with another meaning, so no field can have the name");
    }
    for (const ListType::Field &other : list.fields) {
      if (view(other.name) == field) {
        return refuse(why, field, "is a field of the list twice");
      }
    }
    const TypeDef *t = type(f.type);
    if (t && t->kind == TypeKind::Ref) {
      return refuse(why, field, "is a Ref field: a Ref has to come from a node (DEC-025)");
    }
    if (t && t->kind == TypeKind::List) {
      return refuse(why, field, "is a list inside a list (PD-014)");
    }
    if (!has_literal(f.type) || !valid_default(f.default_value, f.type)) {
      return refuse(why, field, "has a type or a default that a field can't have");
    }
    if (field == view(def.key)) {
      if (t->kind != TypeKind::Int && t->kind != TypeKind::String) {
        return refuse(why, field, "can't be the key: a key is an int or a string");
      }
      list.key = int(list.fields.size());
    }
    list.fields.append(ListType::Field{f.name, f.type, t->kind, t->items, f.default_value, 0});
    if (t->kind == TypeKind::Enum) {
      add.params.append(ParamDef{f.name, f.type, false, f.default_value});
    }
    else {
      add.inputs.append(InputDef{f.name, f.type, false, f.default_value});
    }
  }
  if (def.key.size() > 0 && list.key < 0) {
    return refuse(why, view(def.key), "is the key and isn't a field");
  }
  if (!check_former(
          def.former,
          [&](std::string_view name) {
            for (const ListType::Field &f : list.fields) {
              if (view(f.name) == name) {
                return true;
              }
            }
            return false;
          },
          why))
  {
    return kNoType;
  }
  finish_list_type(list);

  TypeDef made;
  made.name = def.name;
  made.kind = TypeKind::List;
  made.former = def.former;
  made.fns = list_fns();
  made.list = ListTypePtr(litestl::alloc::New<ListType>("proc list type", std::move(list)));
  types_.append(std::move(made));
  if (insert(std::move(add), why) < 0) {
    types_.pop_back();
    return kNoType;
  }
  return id;
}

int OpTable::add_op(OpDef op, string &why)
{
  if (op.role != OpRole::Plain) {
    return refuse(why, view(op.name), "has a role that only the ops of add_feedback and add_switch have");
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
  if (op.copy_rows_input >= int(op.inputs.size())) {
    return refuse(why, name, "makes copies on the rows of an input that it doesn't have");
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
  const bool feedback = op.role == OpRole::FeedbackRead || op.role == OpRole::FeedbackWrite;
  auto socket_ok = [&](TypeId id) {
    const TypeDef *t = type(id);
    return t && t->kind != TypeKind::Snapshot && t->kind != TypeKind::Grid && (t->kind != TypeKind::Pair || feedback);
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
    const bool data = t && (t->kind == TypeKind::Snapshot || t->kind == TypeKind::Grid) && !p.structural;
    const bool list = t && t->kind == TypeKind::List && !p.structural;
    if ((!has_literal(p.type) && !data && !list) ||
        !(list ? valid_list_default(p.default_value, p.type) : valid_default(p.default_value, p.type))) {
      return refuse(why, view(p.name), "has a type or a default that a parameter can't have");
    }
  }
  ops_.append(std::move(op));
  return int(ops_.size()) - 1;
}

int OpTable::add_feedback(TypeId value, string &why)
{
  const TypeDef *t = type(value);
  if (!t || t->kind == TypeKind::Snapshot || t->kind == TypeKind::Pair || t->kind == TypeKind::List ||
      t->kind == TypeKind::Grid) {
    return refuse(why, t ? view(t->name) : std::string_view(), "can't be fed back");
  }
  OpDef read, write;
  read.name = string("feedback.read.") + t->name;
  read.role = OpRole::FeedbackRead;
  read.tier = write.tier = OpTier::Exact;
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

int OpTable::add_switch(TypeId value, string &why)
{
  const TypeDef *t = type(value);
  if (!t || t->kind == TypeKind::Snapshot || t->kind == TypeKind::Pair || t->kind == TypeKind::Grid) {
    return refuse(why, t ? view(t->name) : std::string_view(), "can't be switched");
  }
  OpDef op;
  op.name = string("switch.") + t->name;
  op.role = OpRole::Switch;
  op.tier = OpTier::Exact;
  op.inputs.append(InputDef{"choice", kBool, false, Value()});
  op.inputs.append(InputDef{"no", value, false, Value()});
  op.inputs.append(InputDef{"yes", value, false, Value()});
  op.outputs.append(OutputDef{"value", value});
  return insert(std::move(op), why);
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
  case TypeKind::List: {
    const List *list = as_list(v.object.get());
    if (!list) {
      return ValueFault::Ok; /* the empty one */
    }
    return &list->type() == t->list.get() ? list->fault() : ValueFault::WrongType;
  }
  case TypeKind::Grid: {
    const char *why = nullptr;
    return check_grid(v, why);
  }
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
