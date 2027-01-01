#include "ubertopo/dcc/proc/kit.h"

#include "ubertopo/dcc/proc/generated_block.h"
#include "ubertopo/dcc/proc/generated_commands.h"
#include "ubertopo/dcc/proc/generated_overlaps.h"
#include "ubertopo/dcc/proc/height_block.h"
#include "ubertopo/dcc/proc/height_commands.h"
#include "ubertopo/dcc/proc/implicit_commands.h"
#include "ubertopo/dcc/proc/kind.h"
#include "ubertopo/dcc/proc/kit_state.h"
#include "ubertopo/gen/all_ops.h"

#include "coredcc/graph/commands.h"
#include "coredcc/scene/commands.h"

namespace ubertopo::dcc {

namespace cd = coredcc;

static cd::Status register_kit(cd::Runtime &rt)
{
  ProcOps ops;
  proc::string why;
  if (!generators::add_all_ops(ops.table, why)) {
    return cd::Status::error(cd::StatusCode::Internal, proc::string("the table of ops: ") + why);
  }
  CDCC_TRY(cd::registerGraphCommands(rt));
  CDCC_TRY(register_heights(rt));
  ops.snapshots.add(heights_kind());
  CDCC_TRY(register_proc_graphs(rt, ops.table, ops.snapshots, proc_migrations()));
  CDCC_TRY(cd::registerSceneCommands(rt));
  CDCC_TRY(register_generated(rt));
  CDCC_TRY(register_generated_commands(rt));
  CDCC_TRY(register_implicit_commands(rt));
  CDCC_TRY(register_generated_overlaps(rt));
  CDCC_TRY(register_height_commands(rt));
  rt.ext<detail::ProcOpsExt>().ops = std::move(ops);
  return cd::Status();
}

cd::KitDef ubertopo_procedural_kit()
{
  cd::KitDef def(kProcKit);
  def.version(1)
      .uiName("UberTopo procedural")
      .description("Procedural graphs that make buildings, barriers, power lines and ground: the graph kind, its "
                   "nodes, and the block that shows what a graph makes")
      .dependency("ubertopo", 1)
      .registerFn(register_kit);
  return def;
}

const ProcOps *kit_ops(const cd::Runtime &rt)
{
  const detail::ProcOpsExt *found = rt.findExt<detail::ProcOpsExt>();
  return found ? &found->ops : nullptr;
}

ProcOpsInUse::ProcOpsInUse(const cd::Runtime &rt)
{
  if (detail::ProcOpsExt *found = rt.findExt<detail::ProcOpsExt>()) {
    count_ = &found->in_use;
    ++*count_;
  }
}

ProcOpsInUse::~ProcOpsInUse()
{
  if (count_) {
    --*count_;
  }
}

} // namespace ubertopo::dcc
