#pragma once

/* The product's kits with conversions between sockets that count their calls. The bridge reads the links itself, so
 * coredcc never has to convert a value of a procedural graph. */

#include "proc_generated_rig.h"

#include "coredcc/graph/socket_type.h"
#include "coredcc/graph/value.h"

namespace {

constexpr const char *kCells[] = {"bool", "int", "float", "string", "vec3", "proc.frame", "proc.proto"};

int conversions_called = 0;
cd::Status count_call(const cd::GraphValue &, cd::GraphValue &)
{
  conversions_called++;
  return cd::Status();
}

/* The product's kits, with this test's conversions: the kit leaves those that are there. */
const dcc::ProcOps &load_counting(cd::Runtime &rt)
{
  cd::SocketTypeRegistry &sockets = rt.ext<cd::SocketTypeRegistry>();
  for (const char *name : {"proc.coll", "proc.row", "proc.column", "proc.frame", "proc.proto"}) {
    UT_CHECK(ok(sockets.addNamedPayloadType(name).status()));
  }
  UT_CHECK(ok(sockets.addConversion("proc.coll", "proc.row", count_call)));
  for (const char *cell : kCells) {
    UT_CHECK(ok(sockets.addConversion(cell, "proc.column", count_call)));
  }
  UT_CHECK(ok(rt.kits().add(dcc::ubertopo_kit()).status()) &&
           ok(rt.kits().add(dcc::ubertopo_procedural_kit()).status()));
  return *dcc::kit_ops(rt);
}

} // namespace
