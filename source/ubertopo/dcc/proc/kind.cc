#include "ubertopo/dcc/proc/kind.h"

#include "ubertopo/dcc/proc/migrate.h"
#include "ubertopo/dcc/proc/read_definition.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/proc/graph/row_groups.h"
#include "ubertopo/proc/value/list.h"

#include "coredcc/graph/kind.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/graph/value.h"
#include "coredcc/props/def.h"

#include <atomic>

namespace ubertopo::dcc {

namespace cd = coredcc;
using proc::string;
using proc::TypeKind;
using proc::view;

string proc_socket_name(const proc::TypeDef &type)
{
  switch (type.kind) {
  case TypeKind::Bool:
  case TypeKind::Int:
  case TypeKind::Float:
  case TypeKind::String:
  case TypeKind::Vec2:
  case TypeKind::Vec3:
  case TypeKind::Vec4:
    return type.name; /* coredcc has the same names */
  case TypeKind::Snapshot:
  case TypeKind::Grid:
    return string();
  case TypeKind::Enum:
  case TypeKind::Opaque:
  case TypeKind::Ref:
  case TypeKind::Pair:
  case TypeKind::List:
    return string(kProcPrefix) + type.name;
  }
  return string();
}

proc::Hash128 next_stamp()
{
  static std::atomic<uint64_t> last{0};
  return ident::derive(ident::tag::ProcStamp, last.fetch_add(1, std::memory_order_relaxed));
}

void ProcSnapshots::add(ProcSnapshotKind kind)
{
  for (ProcSnapshotKind &known : kinds_) {
    if (known.type == kind.type) {
      known = std::move(kind);
      return;
    }
  }
  kinds_.append(std::move(kind));
}

const ProcSnapshotKind *ProcSnapshots::find(const string &type) const
{
  for (const ProcSnapshotKind &kind : kinds_) {
    if (kind.type == type) {
      return &kind;
    }
  }
  return nullptr;
}

namespace {

cd::Status refuse(cd::StatusCode code, const string &op, const string &what, const char *why)
{
  return cd::Status::error(code, string("op ") + op + ", " + what + ": " + why);
}

/* A literal of one kind, or none for the kind's zero. */
cd::PropValue prop_value(TypeKind kind, const proc::Value &v)
{
  switch (kind) {
  case TypeKind::Bool:
    return cd::PropValue::ofBool(v.b);
  case TypeKind::Int:
    return cd::PropValue::ofInt(v.i);
  case TypeKind::Float:
    return cd::PropValue::ofFloat(v.f[0]);
  case TypeKind::Vec2:
    return cd::PropValue::ofVec2(v.f[0], v.f[1]);
  case TypeKind::Vec3:
    return cd::PropValue::ofVec3(v.f[0], v.f[1], v.f[2]);
  case TypeKind::Vec4:
    return cd::PropValue::ofVec4(v.f[0], v.f[1], v.f[2], v.f[3]);
  case TypeKind::Enum:
    return cd::PropValue::ofEnum(v.i);
  default:
    return cd::PropValue::ofString(view(v.s));
  }
}

/* A literal's property. @p items are an enum's, and @p v is the default, or none for the kind's zero. */
cd::PropertyDef literal_property(TypeKind kind, const proc::Vector<string> &items, const string &name,
                                 const proc::Value &v)
{
  const std::string_view n = view(name);
  auto prop = [&] {
    switch (kind) {
    case TypeKind::Bool:
      return cd::PropertyDef::boolProp(n);
    case TypeKind::Int:
      return cd::PropertyDef::intProp(n);
    case TypeKind::Float:
      return cd::PropertyDef::floatProp(n);
    case TypeKind::Vec2:
      return cd::PropertyDef::vecProp(n, 2);
    case TypeKind::Vec3:
      return cd::PropertyDef::vecProp(n, 3);
    case TypeKind::Vec4:
      return cd::PropertyDef::vecProp(n, 4);
    case TypeKind::Enum:
      return cd::PropertyDef::enumProp(n);
    default:
      return cd::PropertyDef::stringProp(n);
    }
  }();
  for (size_t i = 0; kind == TypeKind::Enum && i < items.size(); i++) {
    prop.item(view(items[i]), int64_t(i));
  }
  prop.defaultValue(prop_value(kind, v));
  return prop;
}

/* A list of structs. */
cd::PropertyDef list_property(const proc::ListType &type, const string &name, const proc::List *entries)
{
  proc::Vector<cd::PropertyDef> fields;
  for (const proc::ListType::Field &f : type.fields) {
    fields.append(literal_property(f.kind, f.items, f.name, f.default_value));
  }
  proc::Vector<cd::PropValue> items;
  for (int e = 0; entries && e < entries->size(); e++) {
    proc::Vector<cd::PropValue::Field> values;
    for (size_t f = 0; f < type.fields.size(); f++) {
      values.append(cd::PropValue::Field{type.fields[f].name, prop_value(type.fields[f].kind, entries->value(e, int(f)))});
    }
    items.append(cd::PropValue::ofStruct(std::move(values)));
  }
  cd::PropertyDef prop = cd::PropertyDef::listProp(view(name), cd::PropertyDef::structProp(view(type.name), std::move(fields)));
  prop.countRange(0, proc::kMaxListEntries).defaultValue(cd::PropValue::ofList(std::move(items)));
  return prop;
}

/* The property of a literal or list type. @p v is its default, or none for the type's zero. */
cd::PropertyDef property_of(const proc::TypeDef &type, const string &name, const proc::Value &v)
{
  if (type.kind == TypeKind::List) {
    return list_property(*type.list, name, proc::as_list(v.object.get()));
  }
  return literal_property(type.kind, type.items, name, v);
}

/* The items of an enum's socket type, with the first one as its default. */
cd::PropertyDef enum_items(const proc::TypeDef &type)
{
  return literal_property(TypeKind::Enum, type.items, "item", proc::Value());
}

bool same_items(const cd::SocketType &known, const proc::TypeDef &type)
{
  const cd::EnumMeta *meta = known.enumMeta();
  if (!meta || size_t(meta->items.size()) != type.items.size()) {
    return false;
  }
  bool same = known.defaultValue.asString() == type.items[0];
  for (size_t i = 0; i < type.items.size(); i++) {
    same = same && meta->items[i].key == type.items[i] && meta->items[i].value == int64_t(i);
  }
  return same;
}

/* Marks the type as one whose socket type is needed. */
cd::Status check_socket(const cd::SocketTypeRegistry &sockets, const proc::OpTable &table, const string &op,
                        const string &socket, proc::TypeId id, proc::Vector<uint8_t> &used)
{
  const proc::TypeDef &type = *table.type(id);
  const string name = proc_socket_name(type);
  if (name.size() == 0) {
    return refuse(cd::StatusCode::Unsupported, op, socket, "coredcc has no socket for a snapshot or a grid");
  }
  used[id] = 1;
  const cd::SocketType *known = sockets.find(view(name));
  if (known && type.kind == TypeKind::Enum && !same_items(*known, type)) {
    return refuse(cd::StatusCode::AlreadyExists, op, socket,
                  (string("the socket type ") + name +
                   (known->enumMeta() ? " is registered with other items" : " is registered, and isn't an enum"))
                      .c_str());
  }
  if (known && !table.has_literal(id) && known->hasLiteral()) {
    return refuse(cd::StatusCode::AlreadyExists, op, socket,
                  (string("the socket type ") + name + " is registered with a literal").c_str());
  }
  return cd::Status();
}

cd::Status check_op(const cd::Runtime &rt, const proc::OpTable &table, const ProcSnapshots &snapshots,
                    const proc::OpDef &op, proc::Vector<uint8_t> &used)
{
  const cd::SocketTypeRegistry &sockets = const_cast<cd::Runtime &>(rt).ext<cd::SocketTypeRegistry>();
  for (const proc::InputDef &in : op.inputs) {
    CDCC_TRY(check_socket(sockets, table, op.name, string("input ") + in.name, in.type, used));
  }
  for (const proc::OutputDef &out : op.outputs) {
    CDCC_TRY(check_socket(sockets, table, op.name, string("output ") + out.name, out.type, used));
  }
  for (const proc::ParamDef &param : op.params) {
    const proc::TypeDef &type = *table.type(param.type);
    if (!detail::is_block(type)) {
      continue;
    }
    const bool grid = type.kind == TypeKind::Grid;
    const ProcSnapshotKind *kind = snapshots.find(type.name);
    if (!kind || !kind->content || !(grid ? kind->read_grid != nullptr : kind->read != nullptr)) {
      return refuse(cd::StatusCode::Unsupported, op.name, string("parameter ") + param.name,
                    grid ? "nothing says how grids of its type are made" :
                           "nothing says how snapshots of its type are made");
    }
  }
  return cd::Status();
}

/* With @p stand_ins the def needs neither the kind nor a socket type to be registered: other sockets and an
 * output stand in for them. So coredcc can check the rest of it before anything is registered. */
cd::NodeTypeDef node_type(const proc::OpTable &table, const ProcSnapshots &snapshots, const proc::OpDef &op,
                          bool stand_ins = false)
{
  cd::NodeTypeDef def(view(string(kProcPrefix) + op.name));
  def.kind(stand_ins ? "" : kProcKind).version(op.version);
  if (stand_ins && op.outputs.size() == 0) {
    def.output("out", "float"); /* only a kind of its own may have nodes without one */
  }
  for (const proc::InputDef &in : op.inputs) {
    const proc::TypeDef &type = *table.type(in.type);
    if (stand_ins && proc_socket_name(type) != type.name) {
      def.input(cd::PropertyDef::floatProp(view(in.name)));
    }
    else if (type.kind == TypeKind::Enum) {
      def.enumInput(view(in.name), view(proc_socket_name(type)), view(type.items[size_t(in.default_value.i)]));
    }
    else if (table.has_literal(in.type)) {
      def.input(property_of(type, in.name, in.default_value));
    }
    else {
      def.payloadInput(view(in.name), view(proc_socket_name(type)));
    }
  }
  for (const proc::OutputDef &out : op.outputs) {
    const proc::TypeDef &type = *table.type(out.type);
    const string socket = proc_socket_name(type);
    def.output(view(out.name), stand_ins && socket != type.name ? "float" : view(socket));
  }
  for (const proc::ParamDef &param : op.params) {
    if (detail::is_block(*table.type(param.type))) {
      const ProcSnapshotKind &kind = *snapshots.find(table.type(param.type)->name);
      def.param(cd::PropertyDef::pointerProp(view(param.name), cd::StructId::of(view(kind.block))));
      continue;
    }
    cd::PropertyDef prop = property_of(*table.type(param.type), param.name, param.default_value);
    if (param.structural) {
      def.param(std::move(prop));
    }
    else {
      def.valueParam(std::move(prop));
    }
  }
  return def;
}

cd::Status only_links(const cd::GraphValue &, cd::GraphValue &)
{
  return cd::Status::error(cd::StatusCode::Unsupported,
                           "coredcc can't convert values for a group that runs for each row of a table: only the "
                           "evaluator of procedural graphs runs one");
}

/* coredcc refuses a link between two types without a conversion. These are the links into and out of a group that runs
 * once for each row (proc/graph/row_groups.h). */
cd::Status add_row_conversions(cd::SocketTypeRegistry &sockets, const proc::OpTable &table,
                               const proc::Vector<uint8_t> &used)
{
  const proc::RowTypes types(table);
  const auto has = [&](proc::TypeId type) { return type != proc::kNoType && (used[type] || table.has_literal(type)); };
  const auto add = [&](proc::TypeId from, proc::TypeId to) {
    const string a = proc_socket_name(*table.type(from)), b = proc_socket_name(*table.type(to));
    if (sockets.canConvert(*sockets.find(view(a)), *sockets.find(view(b)))) {
      return cd::Status();
    }
    return sockets.addConversion(view(a), view(b), only_links);
  };
  if (!has(types.row) || !has(types.coll) || !has(types.column)) {
    return cd::Status();
  }
  CDCC_TRY(add(types.coll, types.row));
  for (proc::TypeId type = 0; type < table.type_count(); type++) {
    if (types.can_be_cell(type) && has(type)) {
      CDCC_TRY(add(type, types.column));
    }
  }
  return cd::Status();
}

cd::NodeTypeDef script_type()
{
  cd::NodeTypeDef def(kProcScript);
  def.kind(kProcKind).version(kProcScriptVersion);
  def.param(cd::PropertyDef::stringProp(kProcScriptText).defaultValue(cd::PropValue::ofString("")));
  return def;
}

} // namespace

cd::Status register_proc_graphs(cd::Runtime &rt, const proc::OpTable &table, const ProcSnapshots &snapshots,
                                std::span<const MigrationStep> steps)
{
  cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  proc::Vector<int> fresh;
  proc::Vector<uint8_t> used; /* by type: whether an op has a socket of it */
  used.resize(size_t(table.type_count()));
  for (uint8_t &u : used) {
    u = 0;
  }
  for (int i = 0; i < table.op_count(); i++) {
    const proc::OpDef &op = *table.op(i);
    CDCC_TRY(check_op(rt, table, snapshots, op, used));
    const string name = string(kProcPrefix) + op.name;
    if (view(name) == kProcScript) {
      return refuse(cd::StatusCode::AlreadyExists, op.name, "node type", "the name is that of a script's node");
    }
    const cd::NodeType *known = types.find(view(name));
    if (!known) {
      CDCC_TRY(types.checkDef(node_type(table, snapshots, op, true)));
      fresh.append(i);
    }
    else if (known->version != op.version || !known->belongsTo(kProcKind)) {
      return refuse(cd::StatusCode::AlreadyExists, op.name, "node type",
                    "it is registered with another version or kind");
    }
  }

  detail::Migrations &migrations = rt.ext<detail::Migrations>();
  CDCC_TRY(migrations.check(table, steps));

  cd::GraphKindRegistry &kinds = rt.ext<cd::GraphKindRegistry>();
  if (!kinds.has(kProcKind)) {
    CDCC_TRY(kinds.add(kProcKind, detail::migrate_graph));
  }
  cd::SocketTypeRegistry &sockets = rt.ext<cd::SocketTypeRegistry>();
  for (proc::TypeId t = 0; t < table.type_count(); t++) {
    const proc::TypeDef &type = *table.type(t);
    const string name = proc_socket_name(type);
    if (!used[t] || (table.has_literal(t) && type.kind != TypeKind::Enum)) {
      continue;
    }
    CDCC_TRY((type.kind == TypeKind::Enum ? sockets.addEnumType(view(name), enum_items(type)) :
                                            sockets.addNamedPayloadType(view(name)))
                 .status());
  }
  CDCC_TRY(add_row_conversions(sockets, table, used));
  for (int i : fresh) {
    CDCC_TRY(types.checkDef(node_type(table, snapshots, *table.op(i))));
  }
  for (int i : fresh) {
    CDCC_TRY(types.add(node_type(table, snapshots, *table.op(i))).status());
  }
  if (!types.find(kProcScript)) {
    CDCC_TRY(types.add(script_type()).status());
  }
  migrations.add(table, steps);
  return cd::Status();
}

} // namespace ubertopo::dcc
