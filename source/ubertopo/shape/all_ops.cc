#include "ubertopo/shape/all_ops.h"

#include "ubertopo/proc/nodes/assembly.h"
#include "ubertopo/proc/nodes/collection_ops.h"
#include "ubertopo/proc/nodes/column_choice.h"
#include "ubertopo/proc/nodes/compare.h"
#include "ubertopo/proc/nodes/frame.h"
#include "ubertopo/proc/nodes/layout.h"
#include "ubertopo/proc/nodes/placement.h"
#include "ubertopo/proc/nodes/prototype.h"
#include "ubertopo/proc/number_ops.h"
#include "ubertopo/shape/path.h"
#include "ubertopo/shape/profile.h"
#include "ubertopo/shape/realize.h"
#include "ubertopo/shape/shape.h"
#include "ubertopo/shape/sweep_ops.h"
#include "ubertopo/shape/wire.h"

namespace ubertopo::shape {

bool add_all_ops(proc::OpTable &table, proc::string &why)
{
  /* Each function needs the types of some that are before it. Its header says which. */
  return proc::add_number_ops(table, why) && proc::add_compare_op(table, why) &&
         proc::add_collection_ops(table, why) && proc::add_frame_ops(table, why) &&
         proc::add_prototype_ops(table, why) && proc::add_placement_ops(table, why) && proc::add_logic(table, why) &&
         proc::add_select(table, why) && proc::add_column_text(table, why) && proc::add_layout_grid(table, why) &&
         add_profile_ops(table, why) && add_shape_ops(table, why) && add_path_ops(table, why) &&
         add_sweep_ops(table, why) && add_wire_ops(table, why) && proc::add_assembly_ops(table, why) &&
         add_realize_ops(table, why);
}

} // namespace ubertopo::shape
