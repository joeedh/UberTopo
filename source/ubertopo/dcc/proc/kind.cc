#include "ubertopo/dcc/proc/kind.h"

#include "ubertopo/dcc/proc/migrate.h"
#include "ubertopo/dcc/proc/node_types.h"
#include "ubertopo/ident/id.h"

#include "coredcc/graph/kind.h"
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

static cd::NodeTypeDef script_type()
{
  cd::NodeTypeDef def(kProcScript);
  def.kind(kProcKind).version(kProcScriptVersion);
  def.param(cd::PropertyDef::stringProp(kProcScriptText).defaultValue(cd::PropValue::ofString("")));
  return def;
}

static cd::Status taken(const proc::OpDef &op, const char *why)
{
  return cd::Status::error(cd::StatusCode::AlreadyExists, string("op ") + op.name + ", node type: " + why);
}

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
    if (view(op.name).starts_with(kPluginOpPrefix)) {
      return cd::Status::error(cd::StatusCode::InvalidArgument,
                               string("op ") + op.name + ": names that start with '" + kPluginOpPrefix +
                                   "' are for the ops of plugins");
    }
    CDCC_TRY(detail::check_op(rt, table, snapshots, op, used));
    const string name = detail::node_type_name(op.name);
    if (view(name) == kProcScript) {
      return taken(op, "the name is that of a script's node");
    }
    const cd::NodeType *known = types.find(view(name));
    if (!known) {
      CDCC_TRY(types.checkDef(detail::node_type_to_check(rt, table, snapshots, op)));
      fresh.append(i);
    }
    else if (known->version != op.version || !known->belongsTo(kProcKind)) {
      return taken(op, "it is registered with another version or kind");
    }
  }

  detail::Migrations &migrations = rt.ext<detail::Migrations>();
  CDCC_TRY(migrations.check(table, steps));

  cd::GraphKindRegistry &kinds = rt.ext<cd::GraphKindRegistry>();
  if (!kinds.has(kProcKind)) {
    CDCC_TRY(kinds.add(kProcKind, detail::migrate_graph));
  }
  CDCC_TRY(detail::add_socket_types(rt, table, used));
  for (int i : fresh) {
    CDCC_TRY(types.checkDef(detail::node_type(table, snapshots, *table.op(i))));
  }
  for (int i : fresh) {
    CDCC_TRY(types.add(detail::node_type(table, snapshots, *table.op(i))).status());
  }
  if (!types.find(kProcScript)) {
    CDCC_TRY(types.add(script_type()).status());
  }
  migrations.add(table, steps);
  return cd::Status();
}

} // namespace ubertopo::dcc
