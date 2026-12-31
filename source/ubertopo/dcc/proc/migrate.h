#pragma once

/* For kind.cc and migrate*.cc: how saved nodes become present ones. migrations.h is what the author of an op uses. */

#include "ubertopo/dcc/proc/migrations.h"

#include "coredcc/graph/upgrade.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ubertopo::dcc::detail {

/* What a Runtime's graphs are migrated with: the ops of today and all steps. A Runtime extension, since coredcc calls
 * the upgrade function with nothing but the graph. */
class Migrations {
public:
  static constexpr const char *kExtName = "ubertopo.ProcMigrations";
  explicit Migrations(coredcc::Runtime *) {}

  struct Op {
    const proc::OpTable *table = nullptr;
    const proc::OpDef *def = nullptr;
  };

  /* Whether add() would take them. Refused: two steps for one version of an op, and one that never runs, because the
   * op of today isn't newer. A step that was added before is fine. */
  coredcc::Status check(const proc::OpTable &table, std::span<const MigrationStep> steps) const;
  /* Keeps copies. An op that is known already stays as it is. */
  void add(const proc::OpTable &table, std::span<const MigrationStep> steps);

  /* The ops of plugins, which have no steps: those of @p table from the index @p first on, in place of the ones from the
   * last call. They are read until the next call, so the table has to stay as it is. */
  void use_plugins(const proc::OpTable &table, int first);

  /* The op of today, or nulls. @p name is the op's, without `proc.`. */
  Op op(std::string_view name) const;
  const MigrationStep *step(std::string_view op, uint32_t version) const;
  /* The enum with that socket type (proc_socket_name), if it has former names; otherwise null. */
  const proc::TypeDef *renamed_enum(std::string_view socket) const;
  /* Whether any item or field has a former name. */
  bool any_former() const
  {
    return any_former_;
  }

private:
  std::vector<std::unique_ptr<const proc::OpTable>> tables_;
  std::map<std::string, Op, std::less<>> ops_, plugin_ops_;
  std::map<std::string, const proc::TypeDef *, std::less<>> renamed_enums_;
  std::vector<MigrationStep> steps_;
  bool any_former_ = false;
};

/* The name of a node type's op; empty if it isn't one of an op (group, script, another kind's). */
std::string_view op_of_type(std::string_view node_type);

/* ---- former names (migrate_names.cc) ---- */

/* The present name for the item in @p v, a string. False if there is nothing to change. */
bool rename_item(const proc::TypeDef &type, coredcc::PropValue &v);
/* The present names in everything of a node that is typed by its op of today, or by its sockets if it is a group or
 * the graph's output. False if there is nothing to change. */
bool rename_formers(const Migrations &all, const coredcc::GraphDef &graph, coredcc::GraphNodeChange &change,
                    size_t node);

/* ---- one node (migrate_node.cc) ---- */

/* The nodes of a change are numbered: 0 is the old node, and then those that were added. */
inline size_t node_count(const coredcc::GraphNodeChange &c)
{
  return 1 + size_t(c.added.size());
}
inline coredcc::NodeState &node_at(coredcc::GraphNodeChange &c, size_t i)
{
  return i == 0 ? c.node : c.added[int(i - 1)];
}

/* What the message of a failure starts with if no step has given it: the value of a node or the step is wrong. */
inline constexpr const char *kBroken = "the node couldn't be brought up to date: ";

/* The copy of one node that its steps work on, with the nodes that they add. */
class MigratedNode {
public:
  MigratedNode(const coredcc::GraphUpgrade &upgrade, const Migrations &all, coredcc::GraphNodeChange change)
      : upgrade_(upgrade), all_(all), change(std::move(change))
  {
  }
  /* Runs every step that there is, and checks what they gave. False on a failure, which @p failure says. */
  bool run();

  const coredcc::GraphUpgrade &upgrade_;
  const Migrations &all_;
  coredcc::GraphNodeChange change;
  /* Each about the node it stands with. */
  struct Warning {
    coredcc::NodeId node;
    proc::string text;
  };
  std::vector<Warning> warnings;
  proc::string failure;

  coredcc::NodeState &state(coredcc::NodeId id);
  void fail(proc::string text);
  /* A failure that no step has meant. */
  void broken(const proc::string &text);
  void warn(coredcc::NodeId id, proc::string text);
  int64_t new_id(std::string_view a, std::string_view b, std::string_view c, int64_t node);
  /* Removes what stands under a name, each with a warning that ends with @p why. */
  void drop_input(coredcc::NodeId id, std::string_view name, const char *why);
  void drop_param(coredcc::NodeId id, std::string_view name, const char *why);
  void drop_output(coredcc::NodeId id, std::string_view name, const char *why);

  /* The step that runs, and whether it called become(). */
  const MigrationStep *step = nullptr;
  bool became = false;

private:
  /* Steps until the node is of the present version of an op. */
  bool update(size_t node);
  void tidy(size_t node);
  void tidy_values(coredcc::NodeState &n, const Migrations::Op &op, const coredcc::NodeType &type);
  void tidy_params(coredcc::NodeState &n, const Migrations::Op &op, const coredcc::NodeType &type);
  void tidy_links(coredcc::NodeState &n, const Migrations::Op &op);

  int rounds_ = 0;
};

/* ---- a graph (migrate.cc) ---- */

/* The upgrade function of the graph kind (coredcc/graph/upgrade.h). */
void migrate_graph(coredcc::GraphUpgrade &upgrade);

} // namespace ubertopo::dcc::detail
