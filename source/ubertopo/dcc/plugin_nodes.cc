/* plugin_nodes.h: the builder, and the part of a plugin that has its nodes. */

#include "ubertopo/dcc/plugin_nodes.h"

#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/dcc/proc/kit.h"
#include "ubertopo/dcc/proc/node_types.h"
#include "ubertopo/dcc/proc/plugin_ops.h"

#include "coredcc/base/text.h"

#include <cmath>
#include <initializer_list>

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::TypeDef;
using proc::TypeKind;
using proc::view;
using Socket = PluginNode::Socket;
using Role = Socket::Role;

/* ---- the builder ---- */

PluginNode::PluginNode(std::string_view name, proc::OpFn function)
{
  description_.name = name;
  description_.function = function;
}

PluginNode &PluginNode::add(Role role, std::string_view name, std::string_view type, const PluginValue *default_value)
{
  Socket s{role, std::string(name), std::string(type), {}};
  if (default_value) {
    s.default_value.push_back(*default_value);
  }
  description_.sockets.push_back(std::move(s));
  return *this;
}

PluginNode &PluginNode::input(std::string_view name, std::string_view type)
{
  return add(Role::Input, name, type, nullptr);
}
PluginNode &PluginNode::input(std::string_view name, std::string_view type, PluginValue default_value)
{
  return add(Role::Input, name, type, &default_value);
}
PluginNode &PluginNode::optional_input(std::string_view name, std::string_view type)
{
  return add(Role::OptionalInput, name, type, nullptr);
}
PluginNode &PluginNode::output(std::string_view name, std::string_view type)
{
  return add(Role::Output, name, type, nullptr);
}
PluginNode &PluginNode::param(std::string_view name, std::string_view type)
{
  return add(Role::Param, name, type, nullptr);
}
PluginNode &PluginNode::param(std::string_view name, std::string_view type, PluginValue default_value)
{
  return add(Role::Param, name, type, &default_value);
}
PluginNode &PluginNode::structural_param(std::string_view name, std::string_view type)
{
  return add(Role::StructuralParam, name, type, nullptr);
}
PluginNode &PluginNode::structural_param(std::string_view name, std::string_view type, PluginValue default_value)
{
  return add(Role::StructuralParam, name, type, &default_value);
}
PluginNode &PluginNode::exact()
{
  description_.exact = true;
  return *this;
}
PluginNode &PluginNode::copies_rows_of(std::string_view input)
{
  description_.copy_rows_input = input;
  return *this;
}

/* ---- messages ---- */

namespace {

cd::Status error(cd::StatusCode code, const std::string &message)
{
  return cd::Status::error(code, message.c_str());
}
cd::Status invalid(const std::string &message)
{
  return error(cd::StatusCode::InvalidArgument, message);
}

std::string node_text(const std::string &name)
{
  return "node '" + name + "'";
}

bool is_input(Role role)
{
  return role == Role::Input || role == Role::OptionalInput;
}
bool is_param(Role role)
{
  return role == Role::Param || role == Role::StructuralParam;
}

const char *role_name(Role role)
{
  switch (role) {
  case Role::Input:
  case Role::OptionalInput:
    return "input";
  case Role::Output:
    return "output";
  case Role::Param:
    return "param";
  case Role::StructuralParam:
    return "structural_param";
  }
  return "";
}

/* `node 'mytools.fin', input 'width': ` */
std::string place(const std::string &node, const Socket &s)
{
  return node_text(node) + ", " + role_name(s.role) + " '" + s.name + "': ";
}

std::string joined(const std::vector<std::string> &names)
{
  std::string out;
  for (const std::string &name : names) {
    out += (out.empty() ? "" : ", ") + name;
  }
  return out;
}

/* An error about a name that isn't one of @p names: with the nearest ones, or with all if none is near. They are a part
 * of the message, as coredcc's registry of plugins hands on only that. */
cd::Status unknown(const std::string &message, std::string_view name, const std::vector<std::string> &names,
                   const char *all)
{
  cd::Suggester nearest(name);
  for (const std::string &n : names) {
    nearest.consider(n);
  }
  cd::Status found = error(cd::StatusCode::NotFound, message);
  nearest.addTo(found);
  std::vector<std::string> similar;
  for (const proc::string &n : found.suggestions()) {
    similar.emplace_back(view(n));
  }
  return error(cd::StatusCode::NotFound,
               similar.empty() ? message + all + joined(names) : message + "; did you mean: " + joined(similar) + "?");
}

/* ---- types ---- */

bool can_have(const proc::OpTable &table, proc::TypeId id, Role role)
{
  const TypeKind kind = table.type(id)->kind;
  switch (role) {
  case Role::Input:
  case Role::OptionalInput:
  case Role::Output:
    return kind != TypeKind::Snapshot && kind != TypeKind::Grid && kind != TypeKind::Pair;
  case Role::Param:
    return table.has_literal(id) || kind == TypeKind::List || kind == TypeKind::Snapshot || kind == TypeKind::Grid;
  case Role::StructuralParam:
    return table.has_literal(id);
  }
  return false;
}

cd::Status find_type(const proc::OpTable &table, const std::string &node, const Socket &s, proc::TypeId &out)
{
  out = table.find_type(s.type);
  if (out != proc::kNoType && can_have(table, out, s.role)) {
    return cd::Status();
  }
  if (out == proc::kNoType) {
    std::vector<std::string> names;
    for (proc::TypeId t = 0; t < table.type_count(); t++) {
      if (can_have(table, t, s.role)) {
        names.emplace_back(view(table.type(t)->name));
      }
    }
    return unknown(place(node, s) + "there is no type '" + s.type + "'", s.type, names, "; these can be used here: ");
  }
  const std::string type = "the type '" + s.type + "'";
  if (table.type(out)->kind == TypeKind::Pair) {
    return invalid(place(node, s) + type + " is only for the nodes of a feedback");
  }
  if (!is_param(s.role)) {
    return invalid(place(node, s) + "links can't carry " + type + ": only a param can have it");
  }
  if (can_have(table, out, Role::Param)) {
    return invalid(place(node, s) + "a structural param can't have " + type + ": use param");
  }
  return invalid(place(node, s) + "a param can't have " + type + ", whose values come from links: use input");
}

/* ---- defaults ---- */

/* As it was written. */
std::string value_text(const PluginValue &v)
{
  switch (v.kind) {
  case PluginValue::Kind::Bool:
    return v.whole ? "true" : "false";
  case PluginValue::Kind::Int:
    return std::to_string(v.whole);
  case PluginValue::Kind::Text: {
    proc::string out;
    proc::append_excerpt(out, v.text);
    return std::string(view(out));
  }
  case PluginValue::Kind::Numbers:
    break;
  }
  std::string out;
  for (int i = 0; i < v.count; i++) {
    proc::string number;
    if (std::isfinite(v.numbers[i])) {
      proc::append_float(number, v.numbers[i]);
    }
    else {
      number = std::isnan(v.numbers[i]) ? "NaN" : "infinity";
    }
    out += (i > 0 ? ", " : "") + std::string(view(number));
  }
  return v.count > 1 ? "{" + out + "}" : out;
}

/* What a default of the type looks like. */
const char *wanted(TypeKind kind)
{
  switch (kind) {
  case TypeKind::Bool:
    return "true or false";
  case TypeKind::Int:
    return "a whole number";
  case TypeKind::Float:
    return "a number";
  case TypeKind::String:
    return "a text";
  case TypeKind::Vec2:
    return "two numbers, such as {1, 0}";
  case TypeKind::Vec3:
    return "three numbers, such as {1, 0, 0}";
  case TypeKind::Vec4:
    return "four numbers, such as {1, 0, 0, 1}";
  default:
    return "the name of one of its items";
  }
}

/* How many numbers the type has; 0 if it isn't one of floats. */
int number_count(TypeKind kind)
{
  switch (kind) {
  case TypeKind::Float:
    return 1;
  case TypeKind::Vec2:
    return 2;
  case TypeKind::Vec3:
    return 3;
  case TypeKind::Vec4:
    return 4;
  default:
    return 0;
  }
}

/* A socket that has a default. */
cd::Status read_default(const proc::OpTable &table, const std::string &node, const Socket &s, proc::TypeId id,
                        proc::Value &out)
{
  const PluginValue &v = s.default_value.front();
  const TypeDef &type = *table.type(id);
  if (!table.has_literal(id)) {
    const char *why = type.kind == TypeKind::List ? "' can't have one: it is empty until entries are added"
                      : is_param(s.role)          ? "' can't have one: it names a block"
                                                  : "' can't have one: its values come from links. An input that the "
                                                    "node can do without is an optional_input";
    return invalid(place(node, s) + "it has a default, and the type '" + s.type + why);
  }
  out.type = id;
  bool fits = false;
  if (type.kind == TypeKind::Bool) {
    fits = v.kind == PluginValue::Kind::Bool;
    out.b = v.whole != 0;
  }
  else if (type.kind == TypeKind::Int) {
    fits = v.kind == PluginValue::Kind::Int;
    out.i = v.whole;
  }
  else if (const int count = number_count(type.kind); count > 0) {
    fits = v.count == count && (v.kind == PluginValue::Kind::Numbers || v.kind == PluginValue::Kind::Int);
    for (int i = 0; i < count; i++) {
      fits = fits && std::isfinite(v.numbers[i]);
      out.f[i] = v.numbers[i];
    }
  }
  else if (type.kind == TypeKind::String) {
    fits = v.kind == PluginValue::Kind::Text;
    out.s = proc::make_string(v.text);
  }
  else if (v.kind == PluginValue::Kind::Text) {
    std::vector<std::string> items;
    for (size_t i = 0; i < type.items.size(); i++) {
      items.emplace_back(view(type.items[i]));
      if (items.back() == v.text) {
        out.i = int64_t(i);
        fits = true;
      }
    }
    if (!fits) {
      return unknown(place(node, s) + "the default " + value_text(v) + " isn't an item of the enum '" + s.type + "'",
                     v.text, items, "; it has: ");
    }
  }
  if (!fits) {
    return invalid(place(node, s) + "the default " + value_text(v) + " doesn't fit the type '" + s.type +
                   "', which takes " + wanted(type.kind));
  }
  return cd::Status();
}

/* ---- a node ---- */

/* What can be said without the types. */
cd::Status check_names(const std::string &plugin, const PluginNode::Description &node)
{
  const std::string where = node_text(node.name) + ": ";
  if (!node.name.starts_with(plugin + ".")) {
    return invalid(where + "its name has to start with '" + plugin + ".', as everything in the plugin '" + plugin +
                   "'");
  }
  if (!proc::is_dotted_name(node.name)) {
    return invalid(where + "its name can only have letters, digits, _ and dots, and no part starts with a digit");
  }
  if (!node.function) {
    return invalid(where + "it has no function");
  }
  bool has_output = false, has_rows = node.copy_rows_input.empty();
  for (size_t i = 0; i < node.sockets.size(); i++) {
    const Socket &s = node.sockets[i];
    has_output = has_output || s.role == Role::Output;
    has_rows = has_rows || (is_input(s.role) && s.name == node.copy_rows_input);
    if (!proc::is_identifier(s.name)) {
      return invalid(place(node.name, s) + "a name can only have letters, digits and _, and starts with no digit");
    }
    if (s.name == "length" || s.name == "active") {
      return invalid(place(node.name, s) + "coredcc uses this name itself; take another one, such as '" + s.name +
                     "_'");
    }
    for (size_t j = 0; j < i; j++) {
      const Socket &other = node.sockets[j];
      if (other.name != s.name || (other.role == Role::Output) != (s.role == Role::Output)) {
        continue;
      }
      const std::string what = is_param(other.role) ? "param" : role_name(other.role);
      const bool mixed = is_param(other.role) != is_param(s.role);
      return invalid(place(node.name, s) + "the node has " + (what == "param" ? "a " : "an ") + what +
                     " of that name already" + (mixed ? ", and inputs and params share their names" : ""));
    }
  }
  if (!has_output) {
    return invalid(where + "it has no output");
  }
  if (!has_rows) {
    return invalid(where + "copies_rows_of names '" + node.copy_rows_input + "', which isn't an input of it");
  }
  return cd::Status();
}

std::string op_name(const std::string &node)
{
  return kPluginOpPrefix + node;
}

/* The op, with the types of the kit's table. */
cd::Status make_op(const proc::OpTable &table, const PluginNode::Description &node, proc::OpDef &op)
{
  op.name = proc::make_string(op_name(node.name));
  op.fn = node.function;
  op.tier = node.exact ? proc::OpTier::Exact : proc::OpTier::FastOnly;
  for (const Socket &s : node.sockets) {
    const proc::string name = proc::make_string(s.name);
    proc::TypeId type = proc::kNoType;
    CDCC_TRY(find_type(table, node.name, s, type));
    proc::Value value;
    if (!s.default_value.empty()) {
      CDCC_TRY(read_default(table, node.name, s, type, value));
    }
    if (is_input(s.role)) {
      if (s.name == node.copy_rows_input) {
        if (s.type != "coll") {
          return invalid(place(node.name, s) + "copies_rows_of needs an input with a table, of the type 'coll'");
        }
        op.copy_rows_input = int(op.inputs.size());
      }
      op.inputs.append(proc::InputDef{name, type, s.role == Role::OptionalInput, std::move(value)});
    }
    else if (s.role == Role::Output) {
      op.outputs.append(proc::OutputDef{name, type});
    }
    else {
      op.params.append(proc::ParamDef{name, type, s.role == Role::StructuralParam, std::move(value)});
    }
  }
  return cd::Status();
}

} // namespace

/* ---- the part ---- */

namespace detail {

/* The nodes of one version of a plugin. set_plugin_ops() compares them with what the kit has, so the part of the
 * version before isn't needed. */
class PluginNodesPart : public cd::PluginPart {
public:
  static constexpr const char *kPartName = "ubertopo.nodes";

  cd::Status add(const std::string &plugin, const PluginNode::Description &node)
  {
    CDCC_TRY(check_names(plugin, node));
    for (const PluginNode::Description &other : nodes_) {
      if (other.name == node.name) {
        return error(cd::StatusCode::AlreadyExists, node_text(node.name) + ": the plugin has it twice");
      }
    }
    nodes_.push_back(node);
    return cd::Status();
  }

  std::vector<std::string> items() const override
  {
    std::vector<std::string> out;
    for (const PluginNode::Description &node : nodes_) {
      out.emplace_back(view(node_type_name(proc::make_string(op_name(node.name)))));
    }
    return out;
  }
  cd::Status checkApply(const cd::PluginPartContext &cx, const cd::PluginPart *) override
  {
    ops_.clear();
    const ProcOps *kit = kit_ops(cx.rt);
    for (const PluginNode::Description &node : nodes_) {
      proc::OpDef op;
      if (kit) { /* without it, check_plugin_ops() says so */
        CDCC_TRY(make_op(kit->table, node, op));
      }
      ops_.push_back(std::move(op));
    }
    return check_plugin_ops(cx.rt, cx.plugin, ops_);
  }
  cd::Status apply(const cd::PluginPartContext &cx, const cd::PluginPart *) override
  {
    return set_plugin_ops(cx.rt, cx.plugin, ops_);
  }
  bool isThere(const cd::PluginPartContext &cx) const override
  {
    return has_plugin_ops(cx.rt, cx.plugin, ops_);
  }
  cd::Status checkRemove(const cd::PluginPartContext &cx) const override
  {
    return check_plugin_ops(cx.rt, cx.plugin, {});
  }
  void remove(const cd::PluginPartContext &cx) override
  {
    set_plugin_ops(cx.rt, cx.plugin, {}).ignore();
  }

private:
  std::vector<PluginNode::Description> nodes_;
  /* The same, with the types found. Made by checkApply(). */
  std::vector<proc::OpDef> ops_;
};

} // namespace detail

cd::Status plugin_node(cd::PluginSetup &p, PluginNode node)
{
  const cd::Result<detail::PluginNodesPart *> part = p.part<detail::PluginNodesPart>();
  return part.ok() ? p.keepError((*part)->add(p.id(), node.description())) : part.status();
}

} // namespace ubertopo::dcc
