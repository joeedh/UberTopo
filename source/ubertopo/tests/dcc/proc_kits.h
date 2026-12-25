#pragma once

/* The kits that a host with procedural graphs loads, for a Doc (proc_graph_rig.h). */

#include "proc_graph_rig.h"

#include "ubertopo/dcc/complex_api.h"

#include "coredcc/base/kit.h"

namespace {

/* Into a Runtime that refuses registrations outside kits. */
inline const dcc::ProcOps &load_kits(cd::Runtime &rt)
{
  rt.kits().setStrict();
  const bool good = ok(rt.kits().add(dcc::ubertopo_kit()).status()) &&
                    ok(rt.kits().add(dcc::ubertopo_procedural_kit()).status()) && dcc::kit_ops(rt);
  if (!good) {
    UT_CHECK(false);
    exit(1);
  }
  return *dcc::kit_ops(rt);
}

} // namespace
