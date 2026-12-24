#include "ubertopo/dcc/proc/kind.h"

#include "ubertopo/dcc/proc/read_definition.h"
#include "ubertopo/ident/id.h"
#include "ubertopo/proc/list.h"

#include "coredcc/graph/kind.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/socket_type.h"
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
  case TypeKind::Enum:
  case TypeKind::Snapshot:
  case TypeKind::Grid:
    return string();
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

cd::Status check_socket(const cd::SocketTypeRegistry &sockets, const proc::OpTable &table, const string &op,
                        const string &socket, proc::TypeId id)
{
  const proc::TypeDef &type = *table.type(id);
  const string name = proc_socket_name(type);
  if (name.size() == 0) {
    return refuse(cd::StatusCode::Unsupported, op, socket, "coredcc has no socket for an enum, a snapshot or a grid");
  }
  if (type.kind != TypeKind::Pair && !sockets.find(view(name))) {
    return refuse(cd::StatusCode::FailedPrecondition, op, socket,
                  (string("the socket type ") + name + " has to be registered first (dcc/proc/payload.h)").c_str());
  }
  return cd::Status();
}

cd::Status check_op(const cd::Runtime &rt, const proc::OpTable &table, const ProcSnapshots &snapshots,
                    const proc::OpDef &op)
{
  const cd::SocketTypeRegistry &sockets = const_cast<cd::Runtime &>(rt).ext<cd::SocketTypeRegistry>();
  for (const proc::InputDef &in : op.inputs) {
    CDCC_TRY(check_socket(sockets, table, op.name, string("input ") + in.name, in.type));
  }
  for (const proc::OutputDef &out : op.outputs) {
    CDCC_TRY(check_socket(sockets, table, op.name, string("output ") + out.name, out.type));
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

cd::NodeTypeDef node_type(const proc::OpTable &table, const ProcSnapshots &snapshots, const proc::OpDef &op)
{
  cd::NodeTypeDef def(view(string(kProcPrefix) + op.name));
  def.kind(kProcKind).version(op.version);
  for (const proc::InputDef &in : op.inputs) {
    const proc::TypeDef &type = *table.type(in.type);
    if (table.has_literal(in.type)) {
      def.input(property_of(type, in.name, in.default_value));
    }
    else {
      def.payloadInput(view(in.name), view(proc_socket_name(type)));
    }
  }
  for (const proc::OutputDef &out : op.outputs) {
    def.output(view(out.name), view(proc_socket_name(*table.type(out.type))));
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

cd::NodeTypeDef script_type()
{
  cd::NodeTypeDef def(kProcScript);
  def.kind(kProcKind).version(kProcScriptVersion);
  def.param(cd::PropertyDef::stringProp(kProcScriptText).defaultValue(cd::PropValue::ofString("")));
  return def;
}

} // namespace

cd::Status register_proc_graphs(cd::Runtime &rt, const proc::OpTable &table, const ProcSnapshots &snapshots)
{
  cd::NodeTypeRegistry &types = rt.ext<cd::NodeTypeRegistry>();
  proc::Vector<int> fresh;
  for (int i = 0; i < table.op_count(); i++) {
    const proc::OpDef &op = *table.op(i);
    CDCC_TRY(check_op(rt, table, snapshots, op));
    const string name = string(kProcPrefix) + op.name;
    if (view(name) == kProcScript) {
      return refuse(cd::StatusCode::AlreadyExists, op.name, "node type", "the name is that of a script's node");
    }
    const cd::NodeType *known = types.find(view(name));
    if (!known) {
      fresh.append(i);
    }
    else if (known->version != op.version || !known->belongsTo(kProcKind)) {
      return refuse(cd::StatusCode::AlreadyExists, op.name, "node type",
                    "it is registered with another version or kind");
    }
  }

  cd::GraphKindRegistry &kinds = rt.ext<cd::GraphKindRegistry>();
  if (!kinds.has(kProcKind)) {
    CDCC_TRY(kinds.add(kProcKind));
  }
  CDCC_TRY(rt.ext<cd::SocketTypeRegistry>().addPayloadType<FeedbackPair>().status());
  for (int i : fresh) {
    CDCC_TRY(types.checkDef(node_type(table, snapshots, *table.op(i))));
  }
  for (int i : fresh) {
    CDCC_TRY(types.add(node_type(table, snapshots, *table.op(i))).status());
  }
  if (!types.find(kProcScript)) {
    CDCC_TRY(types.add(script_type()).status());
  }
  return cd::Status();
}

} // namespace ubertopo::dcc
