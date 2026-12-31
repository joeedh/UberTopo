/* What a Runtime migrates graphs with, and the function that coredcc calls for each graph that it reads. */

#include "ubertopo/dcc/proc/migrate.h"

#include "ubertopo/dcc/proc/kind.h"

#include "coredcc/graph/node_type.h"

namespace ubertopo::dcc::detail {

namespace cd = coredcc;
using proc::string;
using proc::view;

/* ---- the steps ---- */

std::string_view op_of_type(std::string_view node_type)
{
  const std::string_view prefix = kProcPrefix;
  if (!node_type.starts_with(prefix) || node_type == kProcScript) {
    return std::string_view();
  }
  return node_type.substr(prefix.size());
}

static cd::Status refuse(const MigrationStep &step, const char *why)
{
  string message = string("the migration step of ") + step.op + " ";
  proc::append_int(message, step.version);
  return cd::Status::error(cd::StatusCode::InvalidArgument, message + ": " + why);
}

cd::Status Migrations::check(const proc::OpTable &table, std::span<const MigrationStep> steps) const
{
  for (size_t i = 0; i < steps.size(); i++) {
    const MigrationStep &s = steps[i];
    if (!s.run || s.version == 0) {
      return refuse(s, "it needs a function, and a version from 1");
    }
    const MigrationStep *other = step(s.op, s.version);
    for (size_t j = 0; j < i; j++) {
      other = steps[j].version == s.version && std::string_view(steps[j].op) == s.op ? &steps[j] : other;
    }
    if (other && other->run != s.run) {
      return refuse(s, "there is another one for this version");
    }
    const Op known = op(s.op);
    const proc::OpDef *now = known.def ? known.def : table.op(table.find_op(s.op));
    if (now && s.version >= now->version) {
      return refuse(s, "it would never run, because the op has no later version");
    }
  }
  return cd::Status();
}

void Migrations::add(const proc::OpTable &table, std::span<const MigrationStep> steps)
{
  bool fresh = false;
  for (int i = 0; i < table.op_count(); i++) {
    fresh = fresh || !op(view(table.op(i)->name)).def;
  }
  if (fresh) {
    tables_.push_back(std::make_unique<const proc::OpTable>(table));
    const proc::OpTable &kept = *tables_.back();
    for (int i = 0; i < kept.op_count(); i++) {
      ops_.try_emplace(std::string(view(kept.op(i)->name)), Op{&kept, kept.op(i)});
    }
    for (proc::TypeId t = 0; t < kept.type_count(); t++) {
      const proc::TypeDef &type = *kept.type(t);
      any_former_ = any_former_ || type.former.size() > 0;
      if (type.kind == proc::TypeKind::Enum && type.former.size() > 0) {
        renamed_enums_.try_emplace(std::string(view(proc_socket_name(type))), &type);
      }
    }
  }
  for (const MigrationStep &s : steps) {
    if (!step(s.op, s.version)) {
      steps_.push_back(s);
    }
  }
}

void Migrations::use_plugins(const proc::OpTable &table, int first)
{
  plugin_ops_.clear();
  for (int i = first; i < table.op_count(); i++) {
    plugin_ops_.try_emplace(std::string(view(table.op(i)->name)), Op{&table, table.op(i)});
  }
}

Migrations::Op Migrations::op(std::string_view name) const
{
  if (const auto found = ops_.find(name); found != ops_.end()) {
    return found->second;
  }
  const auto found = plugin_ops_.find(name);
  return found == plugin_ops_.end() ? Op() : found->second;
}

const MigrationStep *Migrations::step(std::string_view op, uint32_t version) const
{
  for (const MigrationStep &s : steps_) {
    if (s.version == version && op == s.op) {
      return &s;
    }
  }
  return nullptr;
}

const proc::TypeDef *Migrations::renamed_enum(std::string_view socket) const
{
  const auto found = renamed_enums_.find(socket);
  return found == renamed_enums_.end() ? nullptr : found->second;
}

/* ---- a graph ---- */

namespace {

/* Whether a node is from an older version, or from a newer one, which no function can change. */
enum class Age { Present, Older, Newer };

Age age_of(const cd::GraphNode &n, const Migrations &all)
{
  if (n.type() && n.typeVersion() == n.type()->version) {
    return Age::Present; /* nearly every node, without looking up a name */
  }
  const std::string_view op = op_of_type(view(n.typeName()));
  if (op.empty()) {
    return Age::Present;
  }
  if (all.step(op, n.typeVersion())) {
    return Age::Older;
  }
  const Migrations::Op now = all.op(op);
  if (!now.def) {
    return Age::Newer; /* unknown, so it may be of an op that came later */
  }
  return n.typeVersion() < now.def->version ? Age::Older : Age::Newer;
}

void migrate_node(cd::GraphUpgrade &upgrade, const Migrations &all, cd::NodeId id)
{
  cd::Result<cd::GraphNodeChange> change = upgrade.changeOf(id);
  if (!change.ok()) {
    return;
  }
  MigratedNode work(upgrade, all, std::move(*change));
  if (!work.run()) {
    upgrade.fail(id, view(work.failure));
    return;
  }
  if (const cd::Status s = upgrade.replace(work.change); !s.ok()) {
    upgrade.fail(id, view(string(kBroken) + s.message()));
    return;
  }
  for (const MigratedNode::Warning &w : work.warnings) {
    upgrade.warn(w.node, view(w.text));
  }
}

} // namespace

void migrate_graph(cd::GraphUpgrade &upgrade)
{
  const cd::GraphDef &graph = upgrade.def();
  const Migrations *all = graph.runtime().findExt<Migrations>();
  if (!all) {
    return;
  }
  if (all->any_former()) {
    for (const cd::InterfaceSocket &s : graph.interfaceSockets(cd::SocketSide::Input)) {
      const proc::TypeDef *type = all->renamed_enum(view(s.typeName));
      cd::PropValue value = s.defaultValue;
      if (type && rename_item(*type, value)) {
        (void)upgrade.setInterfaceDefault(s.id, value); /* it fails only for an id that isn't there */
      }
    }
  }
  /* A node that is replaced is another object, so the ids come first. */
  std::vector<cd::NodeId> older, present;
  graph.forEachNode([&](const cd::GraphNode &n) {
    const Age age = age_of(n, *all);
    if (age == Age::Older) {
      older.push_back(n.id());
    }
    else if (age == Age::Present && all->any_former() && (n.literals().size() > 0 || n.params().size() > 0)) {
      present.push_back(n.id());
    }
  });
  for (const cd::NodeId id : present) {
    cd::Result<cd::GraphNodeChange> change = upgrade.changeOf(id);
    if (change.ok() && rename_formers(*all, graph, *change, 0)) {
      if (const cd::Status s = upgrade.replace(*change); !s.ok()) {
        upgrade.fail(id, view(string("its old names couldn't be replaced: ") + s.message()));
      }
    }
  }
  for (const cd::NodeId id : older) {
    migrate_node(upgrade, *all, id);
  }
}

} // namespace ubertopo::dcc::detail
