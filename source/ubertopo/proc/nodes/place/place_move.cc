/* place.move, place.offset and place.turn: the same instances at other places
 * (docs/plans/2026-12-24-placement-record/record.md, "Moving" and "Turning"). None of them sees the other tables of an
 * assembly, so parts that stand on the instances stay behind. read_assembly() reports those. */

#include "ubertopo/proc/nodes/place/placement.h"

namespace ubertopo::proc {

static void place_move(OpCall &call)
{
  constexpr int kItems = 0, kBy = 1, kMirrored = 2;
  const Placements in = read_placements(call, kItems, PlacementRows::FramesOnly);
  if (!in || !only_one_frame(call, kItems)) {
    return;
  }
  const Frame &by = call.object<FrameValue>(kBy).frame;
  const bool mirror = call.input(kMirrored).value().b;
  CellsBuilder frames(CellType::Frame, in.size()), mirrored(CellType::Bool, in.size());
  for (int row = 0; row < in.size(); row++) {
    const Frame old = in.frame(row);
    if (!add_new_frame(call, frames, in, row, compose(by, mirror ? mirror_image(old) : old), kItems)) {
      return;
    }
    mirrored.add_bool(in.is_mirrored(row) != mirror);
  }
  string why;
  Collection out = *in.items;
  out.set(kFrameColumn, frames.finish(why));
  /* also if nothing is mirrored, so that the names of the columns don't depend on the flag */
  out.set(kMirroredColumn, mirrored.finish(why));
  call.give(0, make_object(std::move(out)));
}

static void place_offset(OpCall &call)
{
  constexpr int kItems = 0, kBy = 1, kHeights = 2;
  const Placements in = read_placements(call, kItems, PlacementRows::FramesOnly);
  if (!in || !only_one_frame(call, kItems)) {
    return;
  }
  const Cells *by = nullptr, *heights = nullptr;
  RowMap by_rows, height_rows;
  if (call.given(kBy)) {
    if (!needs_type(call, kBy, CellType::Vec3) ||
        !match_column(call, *in.items->ids(), kItems, kBy, false, by_rows)) {
      return;
    }
    by = &call.object<ColumnValues>(kBy).cells();
  }
  if (call.given(kHeights)) {
    if (!needs_type(call, kHeights, CellType::Float) ||
        !match_column(call, *in.items->ids(), kItems, kHeights, false, height_rows)) {
      return;
    }
    heights = &call.object<ColumnValues>(kHeights).cells();
  }
  if (!by && !heights) {
    return call.give(0, call.input(kItems).shared_object());
  }
  CellsBuilder frames(CellType::Frame, in.size());
  for (int row = 0; row < in.size(); row++) {
    /* No sum here is -0, as the position of a frame isn't. */
    Frame f = in.frame(row);
    for (int c = 0; by && c < 3; c++) {
      f.at[c] += by->number(by_rows[row], c);
    }
    if (heights) {
      f.at[2] += heights->number(height_rows[row]);
    }
    if (!add_new_frame(call, frames, in, row, f, kItems)) {
      return;
    }
  }
  string why;
  Collection out = *in.items;
  out.set(kFrameColumn, frames.finish(why));
  call.give(0, make_object(std::move(out)));
}

static void place_turn(OpCall &call)
{
  constexpr int kItems = 0, kBy = 1, kEach = 2;
  const Placements in = read_placements(call, kItems, PlacementRows::FramesOnly);
  if (!in || !only_one_frame(call, kItems)) {
    return;
  }
  if (call.given(kBy) == call.given(kEach)) {
    return call.fail(op_says(call) + (call.given(kBy) ? "the inputs by and each are both given; only one can say how a "
                                                        "row turns" :
                                                        "neither the input by nor the input each is given"),
                     call.given(kBy) ? kEach : -1);
  }
  RowMap each_rows;
  if (call.given(kEach) && (!needs_type(call, kEach, CellType::Frame) ||
                            !match_column(call, *in.items->ids(), kItems, kEach, false, each_rows))) {
    return;
  }
  CellsBuilder frames(CellType::Frame, in.size());
  for (int row = 0; row < in.size(); row++) {
    if (in.attached_to && (*in.attached_to->refs())[row] != ident::kNoId) {
      string what("it is attached by its connector ");
      append_excerpt(what, in.mate_connector->text(row));
      append(what, in.mate ? "; attr.remove of attached_to, attached_connector, mate_connector, mate_offset, mate, "
                             "mate_value, mate_min, mate_max and mate_name detaches it" :
                             "; attr.remove of attached_to, attached_connector, mate_connector and mate_offset "
                             "detaches it");
      return fail_placement(call, in, row, view(what), kItems);
    }
    const Frame by = call.given(kBy) ? call.object<FrameValue>(kBy).frame :
                                       frame_in(call.object<ColumnValues>(kEach).cells(), each_rows[row]);
    /* The part is turned first and then placed as before. So the turn of a mirrored part is mirrored too. The shift
     * of `by` stays in metres, whatever the size of the part. */
    if (!add_new_frame(call, frames, in, row, in.frame_on(row, by), kItems)) {
      return;
    }
  }
  string why;
  Collection out = *in.items;
  out.set(kFrameColumn, frames.finish(why));
  call.give(0, make_object(std::move(out)));
}

bool add_place_moves(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const TypeId frame = table.find_type(kFrameType);
  const auto in = [](const char *name, TypeId type, bool optional = false) {
    return InputDef{name, type, optional, Value()};
  };
  return add_place_op(table, "place.move", {in("items", coll), in("by", frame), in("mirrored", kBool)}, place_move,
                      why) &&
         add_place_op(table, "place.offset", {in("items", coll), in("by", column, true), in("heights", column, true)},
                      place_offset, why) &&
         add_place_op(table, "place.turn", {in("items", coll), in("by", frame, true), in("each", column, true)},
                      place_turn, why);
}

} // namespace ubertopo::proc
