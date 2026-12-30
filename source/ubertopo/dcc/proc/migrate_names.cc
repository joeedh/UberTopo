/* Former names of enum items and list fields in saved graphs. They have no version, so they are replaced wherever they
 * stand: an item can be the default of a graph's input or a value of a group node, which are no ops. */

#include "ubertopo/dcc/proc/migrate.h"

#include "ubertopo/dcc/proc/kind.h"

#include "coredcc/graph/node_type.h"

namespace ubertopo::dcc::detail {

namespace cd = coredcc;
using proc::string;
using proc::TypeKind;
using proc::Vector;
using proc::view;

/* The name of today for a former one; null for any other. */
static const string *name_now(const proc::TypeDef &type, const string &name)
{
  for (const proc::FormerName &f : type.former) {
    if (f.old == name) {
      return &f.now;
    }
  }
  return nullptr;
}

bool rename_item(const proc::TypeDef &type, cd::PropValue &v)
{
  const string *item = v.tryString();
  const string *now = item ? name_now(type, *item) : nullptr;
  if (now) {
    v = cd::PropValue::ofString(view(*now));
  }
  return now != nullptr;
}

/* The fields and the items in one entry of a list. */
static bool rename_entry(const proc::OpTable &table, const proc::TypeDef &type, cd::PropValue &entry)
{
  if (entry.type() != cd::PropValue::Type::Struct) {
    return false;
  }
  bool changed = false;
  Vector<cd::PropValue::Field> fields;
  for (size_t i = 0; i < entry.structSize(); i++) {
    cd::PropValue::Field f{entry.structName(i), entry.structValue(i)};
    if (const string *now = name_now(type, f.name)) {
      changed = true;
      if (entry.fieldIndex(view(*now)) >= 0) {
        continue; /* it has a value under both names */
      }
      f.name = *now;
    }
    for (const proc::ListType::Field &field : type.list->fields) {
      if (field.name == f.name && field.kind == TypeKind::Enum) {
        changed = rename_item(*table.type(field.type), f.value) || changed;
      }
    }
    fields.append(std::move(f));
  }
  if (changed) {
    entry = cd::PropValue::ofStruct(std::move(fields));
  }
  return changed;
}

static bool rename_in_list(const proc::OpTable &table, const proc::TypeDef &type, cd::PropValue &v)
{
  bool any = type.former.size() > 0;
  for (const proc::ListType::Field &f : type.list->fields) {
    any = any || table.type(f.type)->former.size() > 0;
  }
  if (!any || v.type() != cd::PropValue::Type::List) {
    return false;
  }
  bool changed = false;
  Vector<cd::PropValue> entries;
  v.listEach([&](size_t, const cd::PropValue &entry) {
    entries.append(entry);
    changed = rename_entry(table, type, entries.last()) || changed;
    return true;
  });
  if (changed) {
    v = cd::PropValue::ofList(std::move(entries));
  }
  return changed;
}

/* The inputs and parameters of an op `NAME.add`, which are the fields of the list type NAME. A name that something
 * has already isn't given twice. */
static bool rename_fields(const proc::TypeDef &type, cd::GraphNodeChange &change, cd::NodeState &n)
{
  bool changed = false;
  for (const proc::FormerName &f : type.former) {
    for (cd::NodeValues *values : {&n.literals, &n.params}) {
      bool taken = false;
      for (const cd::NodeValue &v : *values) {
        taken = taken || v.name == f.now;
      }
      for (cd::NodeValue &v : *values) {
        if (!taken && v.name == f.old) {
          v.name = f.now;
          changed = true;
        }
      }
    }
    cd::LinkState *old = nullptr;
    bool linked = false;
    for (cd::LinkState &l : change.links) {
      old = l.to == n.id && l.toKey == f.old ? &l : old;
      linked = linked || (l.to == n.id && l.toKey == f.now);
    }
    if (old && !linked) {
      old->toKey = f.now;
      changed = true;
    }
  }
  return changed;
}

static bool rename_in_op(const Migrations::Op &op, cd::GraphNodeChange &change, cd::NodeState &n)
{
  bool changed = false;
  const proc::OpTable &table = *op.table;
  if (op.def->outputs.size() == 1) {
    const proc::TypeDef &made = *table.type(op.def->outputs[0].type);
    if (made.kind == TypeKind::List && op.def->name == made.name + ".add") {
      changed = rename_fields(made, change, n);
    }
  }
  for (const proc::InputDef &in : op.def->inputs) {
    const proc::TypeDef &type = *table.type(in.type);
    for (cd::NodeValue &v : n.literals) {
      if (type.kind == TypeKind::Enum && v.name == in.name) {
        changed = rename_item(type, v.value) || changed;
      }
    }
  }
  for (const proc::ParamDef &p : op.def->params) {
    const proc::TypeDef &type = *table.type(p.type);
    for (cd::NodeValue &v : n.params) {
      if (v.name == p.name && type.kind == TypeKind::Enum) {
        changed = rename_item(type, v.value) || changed;
      }
      else if (v.name == p.name && type.kind == TypeKind::List) {
        changed = rename_in_list(table, type, v.value) || changed;
      }
    }
  }
  return changed;
}

bool rename_formers(const Migrations &all, const cd::GraphDef &graph, cd::GraphNodeChange &change, size_t node)
{
  cd::NodeState &n = node_at(change, node);
  if (const Migrations::Op op = all.op(op_of_type(view(n.typeName))); op.def) {
    return rename_in_op(op, change, n);
  }
  const bool group = view(n.typeName) == cd::kGraphGroupType, output = view(n.typeName) == cd::kGraphOutputType;
  bool changed = false;
  for (cd::NodeValue &v : n.literals) {
    const proc::TypeDef *type = nullptr;
    /* the graph of a group may not be loaded yet, so its sockets are those that were saved with the node */
    for (size_t i = 0; group && i < n.inputs.size(); i++) {
      type = n.inputs[i].key == v.name ? all.renamed_enum(view(n.inputs[i].typeName)) : type;
    }
    for (const cd::InterfaceSocket &s : graph.interfaceSockets(cd::SocketSide::Output)) {
      type = output && s.key() == v.name ? all.renamed_enum(view(s.typeName)) : type;
    }
    changed = (type && rename_item(*type, v.value)) || changed;
  }
  return changed;
}

} // namespace ubertopo::dcc::detail
