#pragma once

/** \file
 * Internal: what the kit `ubertopo.procedural` keeps in the Runtime. Hosts use kit.h.
 */

#include "ubertopo/dcc/proc/kit.h"

#include <memory>
#include <vector>

namespace ubertopo::dcc::detail {

/** The ops of one plugin that are in the kit's table (plugin_ops.h). */
struct PluginOps {
  proc::string owner;
  /** At least one. */
  proc::Vector<proc::OpDef> ops;
};

/** Made only when the kit is loaded, so kit_ops() finds none otherwise. */
struct ProcOpsExt {
  static constexpr const char *kExtName = "ubertopo.ProcOps";
  explicit ProcOpsExt(coredcc::Runtime *) {}

  ProcOps ops;
  /** In the order in which they came first, which is that of their ops in the table. */
  std::vector<PluginOps> plugins;
  /** The tables before, in case something points into one. The first is that of the product. A table that is put here
   * takes its ops and types along at their addresses. */
  std::vector<std::unique_ptr<const proc::OpTable>> before;
  /** How many ProcOpsInUse there are. */
  int in_use = 0;

  /** Only the ops of the product. */
  const proc::OpTable &product() const
  {
    return before.empty() ? ops.table : *before.front();
  }
};

} // namespace ubertopo::dcc::detail
