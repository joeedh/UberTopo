#include "ubertopo/shape/all_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_choice.h"
#include "ubertopo/proc/nodes/columns/compare.h"
#include "ubertopo/proc/nodes/columns/join_equal.h"
#include "ubertopo/proc/nodes/columns/number_ops.h"
#include "ubertopo/proc/nodes/columns/text_ops.h"
#include "ubertopo/proc/nodes/place/assembly.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/proc/nodes/place/layout.h"
#include "ubertopo/proc/nodes/place/merge.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/proc/nodes/place/points.h"
#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/proc/nodes/row/row.h"
#include "ubertopo/proc/nodes/scatter/scatter_ops.h"
#include "ubertopo/shape/deform/deform_ops.h"
#include "ubertopo/shape/deform/place_ops.h"
#include "ubertopo/shape/faces/shape.h"
#include "ubertopo/shape/implicit/implicit_ops.h"
#include "ubertopo/shape/join/realize.h"
#include "ubertopo/shape/path/path.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/scatter/query_ops.h"
#include "ubertopo/shape/scatter/scatter_ops.h"
#include "ubertopo/shape/scatter/stand_ops.h"
#include "ubertopo/shape/sweep/sweep_ops.h"
#include "ubertopo/shape/wire/wire.h"

namespace ubertopo::shape {

bool add_all_ops(proc::OpTable &table, proc::string &why)
{
  /* Each function needs the types of some that are before it. Its header says which. */
  return proc::add_number_ops(table, why) && proc::add_compare_op(table, why) &&
         proc::add_collection_ops(table, why) && proc::add_frame_ops(table, why) &&
         proc::add_prototype_ops(table, why) && proc::add_placement_ops(table, why) && proc::add_logic(table, why) &&
         proc::add_select(table, why) && proc::add_column_text(table, why) && proc::add_layout_grid(table, why) &&
         add_profile_ops(table, why) && add_shape_ops(table, why) && add_path_ops(table, why) &&
         add_sweep_ops(table, why) && add_deform_ops(table, why) && add_wire_ops(table, why) &&
         add_implicit_ops(table, why) && proc::add_assembly_ops(table, why) && add_realize_ops(table, why) &&
         proc::add_column_by_text(table, why) &&
         proc::add_column_join_text(table, why) && proc::add_field_noise(table, why) &&
         proc::add_random_value(table, why) && proc::add_random_turn(table, why) &&
         proc::add_prune_spacing(table, why) && add_scatter_ops(table, why) && add_query_ops(table, why) &&
         proc::add_aggregate(table, why) && add_stand_ops(table, why) &&
         proc::add_row_ops(table, why) && proc::add_place_points(table, why) &&
         proc::add_place_joint(table, why) && proc::add_assembly_place(table, why) &&
         proc::add_assembly_table(table, why) && proc::add_join_equal(table, why) &&
         proc::add_merge(table, why) && proc::add_assembly_merge(table, why) &&
         add_place_deform_ops(table, why);
}

} // namespace ubertopo::shape
