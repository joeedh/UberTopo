/* assembly.place: copies of a finished assembly, one on each frame, and each with its own pose
 * (docs/plans/2026-12-28-small-site/ops.md, "assembly.place"). All parts of all copies are written out as rows, so
 * everything that takes placements takes them, and nothing is nested. */

#include "ubertopo/proc/nodes/place/assembly_pose.h"

namespace ubertopo::proc {

constexpr int kParts = 0, kFrames = 1, kBefore = 2;

/* The parts of all copies: first those of copy 0, in the order of AssemblyParts. */
struct CopiedParts {
  int copies = 0, parts = 0;
  Vector<PersistentId, 1> ids;
  Vector<Frame, 1> frames;
  /** The values of the joints, if the list has entries. Those of other parts mean nothing. */
  Vector<double, 1> values;

  size_t at(int copy, int part) const { return size_t(copy) * size_t(parts) + size_t(part); }
};

/* False if the call has failed. */
static bool copy_parts(OpCall &call, const AssemblyParts &from, const Placements &frames, AssemblyPoses &poses,
                       CopiedParts &out)
{
  out.copies = frames.size();
  out.parts = from.size();
  const size_t count = out.at(out.copies, 0);
  out.ids.reserve_exact(count);
  out.frames.reserve_exact(count);
  const bool has_poses = poses.entry_count() > 0;
  out.values.reserve_exact(has_poses ? count : 0);
  for (int copy = 0; copy < out.copies; copy++) {
    for (int part = 0; part < out.parts; part++) {
      const AssemblyParts::Part &p = from.parts[part];
      const Placements &items = from.items[p.table];
      out.ids.append(call.make_id(frames.id(copy), items.id(p.row)));
      out.frames.append(items.frame(p.row));
      if (has_poses) {
        out.values.append(items.mate ? items.mate_value->number(p.row) : 0);
      }
    }
    if (!poses.set_copy(call, copy)) {
      return false;
    }
    for (const AssemblyPoses::Move &m : poses.moves()) {
      out.frames[out.at(copy, m.part)] = m.frame;
      if (m.entry >= 0) {
        out.values[out.at(copy, m.part)] = m.value;
      }
    }
    const Frame there = frames.frame(copy);
    const bool mirrored = frames.is_mirrored(copy);
    for (int part = 0; part < out.parts; part++) {
      Frame &f = out.frames[out.at(copy, part)];
      f = compose(there, mirrored ? mirror_image(f) : f);
      if (!is_finite(f)) {
        string what("the new position of ");
        append_part(what, from, part);
        append(what, " is too large for a number");
        fail_placement(call, frames, copy, view(what), kFrames);
        return false;
      }
    }
  }
  return true;
}

/* The refs of a table in all copies. One that names a part of the assembly names that part of the same copy
 * afterwards, whatever its table is. All others stay. */
static CellsPtr copy_refs(const Cells &cells, const AssemblyParts &from, const CopiedParts &made, string &why)
{
  const IdArray &refs = *cells.refs();
  Vector<int, 1> named;
  named.reserve_exact(size_t(refs.size()));
  for (int row = 0; row < refs.size(); row++) {
    named.append(from.find(refs[row]));
  }
  CellsBuilder out(CellType::Ref, refs.size() * made.copies);
  for (int copy = 0; copy < made.copies; copy++) {
    for (int row = 0; row < refs.size(); row++) {
      out.add_ref(named[row] < 0 ? refs[row] : made.ids[made.at(copy, named[row])]);
    }
  }
  return out.finish(why);
}

/* The table @p t in all copies. Null if the call has failed. */
static ObjectPtr copy_table(OpCall &call, const AssemblyParts &from, const Placements &frames, const CopiedParts &made,
                            int t)
{
  const Collection &items = from.tables->items(t);
  const Placements &in = from.items[t];
  const int size = items.size(), count = size * made.copies;
  const bool has_values = in.mate && made.values.size() > 0;
  Rows rows(count);
  RowMap source;
  source.at.reserve_exact(size_t(count));
  CellsBuilder places(CellType::Frame, count), copy_of(CellType::Ref, count), mirrored(CellType::Bool, count);
  CellsBuilder values(CellType::Float, has_values ? count : 0);
  for (int copy = 0; copy < made.copies; copy++) {
    const Hash128 copy_key = (*frames.items->draw_keys())[copy];
    for (int row = 0; row < size; row++) {
      const size_t at = made.at(copy, from.first[t] + row);
      rows.add(made.ids[at], ident::derive(ident::tag::ProcDraw, "copy", copy_key, (*items.draw_keys())[row]));
      source.at.append(row);
      add_frame(places, made.frames[at]);
      copy_of.add_ref(frames.id(copy));
      mirrored.add_bool(frames.is_mirrored(copy) != in.is_mirrored(row));
      if (has_values) {
        values.add_float(made.values[at]);
      }
    }
  }

  Collection out(std::move(rows));
  string why;
  for (const Collection::Column &c : items.columns()) {
    CellsPtr cells =
        c.cells->type() == CellType::Ref ? copy_refs(*c.cells, from, made, why) : take_rows(c.cells, source, why);
    if (!cells) {
      call.fail(op_says(call) + why, kParts);
      return ObjectPtr();
    }
    out.set(view(c.name), std::move(cells));
  }
  /* These have no texts, so they can't be too long. */
  out.set(kFrameColumn, places.finish(why));
  if (in.mirrored || frames.mirrored) {
    out.set(kMirroredColumn, mirrored.finish(why));
  }
  if (has_values) {
    out.set(kMateValueColumn, values.finish(why));
  }
  out.set(kCopyOfColumn, copy_of.finish(why));
  return make_object(std::move(out));
}

static void assembly_place(OpCall &call)
{
  AssemblyParts from;
  const Placements frames = read_placements(call, kFrames, PlacementRows::FramesOnly);
  if (!frames || !read_parts(call, kParts, from)) {
    return;
  }
  if (frames.scales) {
    return call.fail(op_says(call) + "frames has the column \"scale\", but an assembly can't change its size; take the "
                                     "column out with attr.remove",
                     kFrames);
  }
  AssemblyPoses poses;
  if (!check_row_count(call, from.tables->row_count() * int64_t(frames.size())) ||
      !poses.read(call, kBefore, from, frames, kFrames)) {
    return;
  }
  CopiedParts made;
  if (!copy_parts(call, from, frames, poses, made)) {
    return;
  }
  Vector<AssemblyTables::Table, 1> tables;
  for (int t = 0; t < from.tables->size(); t++) {
    ObjectPtr items = copy_table(call, from, frames, made, t);
    if (!items) {
      return;
    }
    tables.append(AssemblyTables::Table{from.tables->name(t), std::move(items)});
  }
  call.give(0, make_object(AssemblyTables(std::move(tables))));
}

bool add_assembly_place(OpTable &table, string &why)
{
  const TypeId assembly = table.find_type(kAssemblyType), coll = table.find_type(kCollType);
  if (assembly == kNoType || coll == kNoType) {
    why = "assembly.place needs the type assembly in the table first";
    return false;
  }
  const auto number = [](double v) {
    Value out;
    out.type = kFloat;
    out.f[0] = v;
    return out;
  };
  ListDef list;
  list.name = kPoseType;
  list.key = "joint";
  list.fields.append(FieldDef{"joint", kString, Value()});
  list.fields.append(FieldDef{"column", kString, Value()});
  list.fields.append(FieldDef{"times", kFloat, number(1)});
  list.fields.append(FieldDef{"plus", kFloat, number(0)});
  const TypeId pose = table.add_list(std::move(list), why);
  if (pose < 0) {
    return false;
  }
  OpDef op;
  op.name = "assembly.place";
  op.inputs.append(InputDef{"parts", assembly, false, Value()});
  op.inputs.append(InputDef{"frames", coll, false, Value()});
  op.inputs.append(InputDef{"before", pose, true, Value()});
  op.outputs.append(OutputDef{"parts", assembly});
  op.params.append(ParamDef{"poses", pose, false, Value()});
  op.fn = assembly_place;
  op.tier = OpTier::Exact;
  op.copy_rows_input = kFrames;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
