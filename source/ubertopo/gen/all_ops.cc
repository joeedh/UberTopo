#include "ubertopo/gen/all_ops.h"

#include "ubertopo/gen/road/road_ops.h"
#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/shape/all_ops.h"

namespace ubertopo::generators {

bool add_all_ops(proc::OpTable &table, proc::string &why)
{
  return shape::add_all_ops(table, why) && terrain::add_terrain_ops(table, why) && road::add_road_ops(table, why) &&
         water::add_water_ops(table, why);
}

} // namespace ubertopo::generators
