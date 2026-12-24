#include "placement_ops.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc_spike {

using proc::CellsBuilder;
using proc::CellType;
using proc::OpCall;
using proc::Placements;

namespace {

/* Adds a copy of @p one where the row stands. The call fails, and the result is false, if a position isn't finite. */
bool add_instance(OpCall &call, const Placements &items, int row, const BodyArrays &one, BodyArrays &all)
{
  const PersistentId instance = items.id(row);
  const proc::FrameMatrix matrix = items.matrix(row);
  const uint32_t first = uint32_t(all.vert_ids.size());
  for (const PersistentId &inner : one.vert_ids) {
    all.vert_ids.append(call.make_id(instance, inner));
  }
  for (const PersistentId &inner : one.face_ids) {
    all.face_ids.append(call.make_id(instance, inner));
  }
  for (size_t v = 0; v < one.vert_ids.size(); v++) {
    double at[3];
    matrix.point(&one.mesh.positions[3 * v], at);
    for (const double x : at) {
      if (!std::isfinite(x)) {
        proc::fail_placement(call, items, row, "a point of its body is too far away for a number", 0);
        return false;
      }
      all.mesh.positions.append(x);
    }
  }
  size_t from = 0;
  for (const uint32_t &size : one.mesh.loop_sizes) {
    for (size_t i = 0; i < size; i++) {
      const size_t corner = items.is_mirrored(row) ? size - 1 - i : i;
      all.mesh.loops.append(first + one.mesh.loops[from + corner]);
    }
    from += size;
  }
  all.mesh.loop_sizes.concat(one.mesh.loop_sizes);
  all.mesh.face_loops.concat(one.mesh.face_loops);
  return true;
}

void realize(OpCall &call)
{
  const Placements items = proc::read_placements(call, 0, proc::PlacementRows::Instances);
  if (!items) {
    return;
  }
  if (items.size() == 0) {
    return call.fail(proc::op_says(call) + "items has no rows, and a body can't be empty", 0);
  }
  const proc::TypeId body = call.op().outputs[0].type;
  for (int row = 0; row < items.size(); row++) {
    const proc::Prototype &prototype = items.prototype(row);
    if (prototype.content().type() != body) {
      string what("its prototype holds a value of the type ");
      what = what + prototype.type_name() + ", not " + call.table().type(body)->name;
      return proc::fail_placement(call, items, row, proc::view(what), 0);
    }
  }
  /* each different prototype once */
  Vector<BodyArrays, 1> bodies;
  for (const proc::ObjectPtr &prototype : items.prototypes->prototypes()) {
    BodyArrays one;
    string why;
    if (!read_body(static_cast<const Body &>(*proc::as_prototype(*prototype).content().object()).k, one, why)) {
      return call.fail(proc::op_says(call) + why, 0);
    }
    bodies.append(std::move(one));
  }
  int64_t ids = 0;
  for (int row = 0; row < items.size(); row++) {
    const BodyArrays &one = bodies[items.prototypes->place(row)];
    ids += int64_t(one.vert_ids.size() + one.face_ids.size());
  }
  if (ids > call.max_ids()) {
    return call.fail(proc::op_says(call) + "the instances have too many elements together", 0);
  }
  BodyArrays all;
  for (int row = 0; row < items.size(); row++) {
    if (!add_instance(call, items, row, bodies[items.prototypes->place(row)], all)) {
      return;
    }
  }
  Body out;
  string why;
  if (!build_body(all, out.k, why)) {
    return call.fail(proc::op_says(call) + why, 0);
  }
  call.give(0, proc::make_object(std::move(out)));
}

void stations(OpCall &call)
{
  constexpr int kCount = 0, kGap = 1, kTurnAt = 2;
  const int64_t count = call.input(kCount).value().i, turn_at = call.input(kTurnAt).value().i;
  const double gap = call.number(kGap);
  if (count < 0 || turn_at < 0) {
    return call.fail(proc::op_says(call) + (count < 0 ? "count" : "turn_at") + " is below 0",
                     count < 0 ? kCount : kTurnAt);
  }
  if (!proc::check_row_count(call, count)) {
    return;
  }
  const int size = int(count);
  proc::Rows rows(size);
  Vector<PersistentId> ids;
  CellsBuilder frames(CellType::Frame, size), numbers(CellType::Int, size), next(CellType::Ref, size);
  CellsBuilder is_last(CellType::Bool, size);
  for (int i = 0; i < size; i++) {
    ids.append(call.make_id(i));
    rows.add(ids[i], ident::derive(ident::tag::ProcDraw, "number", i));
  }
  for (int i = 0; i < size; i++) {
    proc::Frame f;
    f.at[0] = double(std::min<int64_t>(i, turn_at)) * gap;
    f.at[1] = i > turn_at ? double(i - turn_at) * gap : 0;
    f.turn[3] = i >= turn_at ? 1 : 0; /* a quarter turn about z is 1, 0, 0, 1 */
    if (!proc::is_finite(f)) {
      return call.fail(proc::op_says(call) + "the path is too long for a number", kGap);
    }
    proc::add_frame(frames, f);
    numbers.add_int(i);
    next.add_ref(i + 1 < size ? ids[i + 1] : ident::kNoId);
    is_last.add_bool(i + 1 == size);
  }
  string why;
  proc::Collection out(std::move(rows));
  out.set(proc::kFrameColumn, frames.finish(why));
  out.set("number", numbers.finish(why));
  out.set("next", next.finish(why));
  out.set("is_last", is_last.finish(why));
  call.give(0, proc::make_object(std::move(out)));
}

} // namespace

bool add_body_placements(proc::OpTable &table, proc::TypeId body, string &why)
{
  return proc::add_frame_ops(table, why) && proc::add_prototype_ops(table, why) &&
         proc::add_prototypes(table, body, why) >= 0 && proc::add_placement_ops(table, why) &&
         add_op(table, "body.realize", {{"items", table.find_type(proc::kCollType)}}, {{"body", body}}, realize, why);
}

bool add_test_stations(proc::OpTable &table, string &why)
{
  return add_op(table, "test.stations", {{"count", proc::kInt}, {"gap", proc::kFloat}, {"turn_at", proc::kInt}},
                {{"items", table.find_type(proc::kCollType)}}, stations, why);
}

} // namespace ubertopo::proc_spike
