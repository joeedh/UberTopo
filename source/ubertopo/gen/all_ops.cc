#include "ubertopo/gen/all_ops.h"

#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/shape/all_ops.h"

namespace ubertopo::generators {

bool add_all_ops(proc::OpTable &table, proc::string &why)
{
  return shape::add_all_ops(table, why) && terrain::add_terrain_ops(table, why);
}

} // namespace ubertopo::generators
