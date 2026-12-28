/* The part of the evaluator that runs a group once for each row of a table (graph/row_groups.h), and what an error says
 * about the place where it happened. */

#include "ubertopo/proc/nodes/place/prototype.h"
#include "ubertopo/proc/nodes/row/row.h"
#include "ubertopo/proc/run/runner.h"

namespace ubertopo::proc {

static const Collection &as_table(const Datum &v)
{
  return static_cast<const Collection &>(*v.object());
}

/* ---- One frame for each row ---- */

Runner::Fetch Runner::fetch_table(int outer, int node, Datum &out, Task &needed) const
{
  const Plan &p = plan(outer);
  const Source &source = p.def->nodes[node].inputs[p.table_input[node]].source;
  return fetch(outer, source, 0, types_.coll, out, needed); /* no table is a literal */
}

/* A frame takes memory before its first step, so each counts as a step of its own. */
bool Runner::row_frames(Task group, int rows, int &first)
{
  const uint64_t key = key_of(group);
  if (const int *known = children_.lookup_ptr(key)) {
    first = *known;
    return true;
  }
  const Node &node = plan(group.frame).def->nodes[group.vertex];
  if (frames_[group.frame].depth + 1 > limits_.max_depth) {
    return fail(group.frame, node.id, ErrorCode::TooLarge, "groups are nested too deeply");
  }
  result_.stats.steps += rows;
  if (result_.stats.steps > limits_.max_steps) {
    return fail_run(group.frame, node.id, ErrorCode::TooLarge, "the run takes too many steps");
  }
  first = int(frames_.size());
  Frame f;
  f.def = node.group;
  f.parent = group.frame;
  f.node = group.vertex;
  f.depth = frames_[group.frame].depth + 1;
  for (f.row = 0; f.row < rows; f.row++) {
    frames_.append(f);
  }
  children_.insert(key, first);
  return true;
}

/* The value of the input `row`. The table's ids stay outside, so it needs no rename. */
bool Runner::give_row(Task t, const Frame &f)
{
  Datum table;
  Task needed;
  fetch_table(f.parent, f.node, table, needed); /* there already, as step_rows() made the frame from it */
  IdBook book;
  book.depth = f.depth;
  Datum row(table_, types_.row, make_object(Row(table.shared_object(), f.row)), std::move(book), false);
  return done(t, std::move(row), result_.stats.result_bytes, f.parent, plan(f.parent).def->nodes[f.node].id);
}

/* ---- The outputs as columns ---- */

static CellType cell_type(const RowTypes &types, TypeId type)
{
  return type == kBool        ? CellType::Bool :
         type == kInt         ? CellType::Int :
         type == kFloat       ? CellType::Float :
         type == kString      ? CellType::String :
         type == kVec3        ? CellType::Vec3 :
         type == types.frame  ? CellType::Frame :
                                CellType::Prototype;
}

static void add_cell(CellsBuilder &cells, CellType type, const Datum &v)
{
  switch (type) {
  case CellType::Bool:
    return cells.add_bool(v.value().b);
  case CellType::Int:
    return cells.add_int(v.value().i);
  case CellType::String:
    return cells.add_text(view(v.value().s));
  case CellType::Frame:
    return add_frame(cells, static_cast<const FrameValue &>(*v.object()).frame);
  case CellType::Prototype:
    return cells.add_prototype(v.shared_object());
  default:
    return cells.add_vector(v.value().f);
  }
}

bool Runner::step_rows(Task t, int node, int output)
{
  const Node &group = plan(t.frame).def->nodes[node];
  const Plan &inside = plans_[group.group];
  const Source &source = inside.def->results[output].source;
  const int literal = inside.result_literal[output];
  const TypeId type = inside.def->outs[output].type;

  Datum table, v;
  Task needed;
  if (fetch_table(t.frame, node, table, needed) == Fetch::Pending) {
    stack_.append(needed);
    return true;
  }
  const Collection &items = as_table(table);
  int first = 0;
  if (!row_frames(Task{t.frame, node}, items.size(), first)) {
    return false;
  }
  RowsReady &ready = rows_ready_[key_of(t)];
  for (; ready.count < items.size(); ready.count++) {
    if (fetch(first + ready.count, source, literal, type, v, needed) == Fetch::Pending) {
      stack_.append(needed);
      return true;
    }
  }

  const CellType cell = cell_type(types_, type);
  CellsBuilder cells(cell, items.size());
  for (int row = 0; row < items.size(); row++) {
    fetch(first + row, source, literal, type, v, needed);
    add_cell(cells, cell, v);
  }
  string why;
  CellsPtr column = cells.finish(why);
  if (!column) {
    return fail(t.frame, group.id, ErrorCode::TooLarge, std::move(why)); /* the numbers were checked, so it's the texts */
  }
  /* the ids are the table's, with the levels that they have there */
  Vector<Datum, 4> inputs;
  inputs.append(table);
  const Vector<PersistentId> none;
  OutputBook book(table_, rule_, frames_[t.frame].depth, inputs, none, none);
  Datum out;
  if (!book.give(types_.column, make_object(ColumnValues(items.ids(), std::move(column))), limits_.max_ids, out, why)) {
    return fail(t.frame, group.id, ErrorCode::Ids, std::move(why));
  }
  return done(t, std::move(out), result_.stats.result_bytes, t.frame, group.id);
}

/* ---- Errors ---- */

bool Runner::fail(int frame, int64_t node, ErrorCode code, string message)
{
  Error &e = result_.error;
  e = Error();
  e.code = code;
  e.def = frames_[frame].def;
  e.def_label = program_.defs[e.def].label;
  e.node = node;
  e.instance = path_text(path_of(frame, node));
  e.row = rows_text(frame);
  e.message = std::move(message);
  return false;
}

/* "for row 4 (key "store"), for row 0": the rows that the frame and those around it run for. */
string Runner::rows_text(int frame) const
{
  string out;
  for (int f = frame; f >= 0; f = frames_[f].parent) {
    const int row = frames_[f].row;
    if (row < 0) {
      continue;
    }
    append(out, out.size() ? ", for row " : "for row ");
    append_int(out, row);
    Datum table;
    Task needed;
    fetch_table(frames_[f].parent, frames_[f].node, table, needed);
    const Cells *keys = as_table(table).find("key");
    if (keys && keys->type() == CellType::String) {
      append(out, " (key ");
      append_excerpt(out, keys->text(row));
      out += ')';
    }
  }
  return out;
}

/* " is from d1/41 (instance 30/41)": the op that gave a value, looked for through groups and switches. A group that runs
 * for each row has made the value itself, a column. */
string Runner::origin(int frame, const Source &source) const
{
  Source s = source;
  while (true) {
    const Plan &p = plan(frame);
    const Frame &f = frames_[frame];
    if (s.kind == Source::Kind::In && f.parent >= 0) {
      s = plan(f.parent).def->nodes[f.node].inputs[socket_index(p.def->ins, s.id)].source;
      frame = f.parent;
      continue;
    }
    if (s.kind != Source::Kind::Node) {
      return s.kind == Source::Kind::In ? " is an input of the run" : " isn't linked to a node";
    }
    const int n = index_of(*p.def, s.id);
    const Node &node = p.def->nodes[n];
    const OpDef *op = table_.op(node.op);
    if (op && op->role == OpRole::Switch) {
      Datum choice; /* there already, as the switch has given its value */
      Task needed;
      fetch(frame, node.inputs[0].source, literal_of(p, table_, n, 0), kBool, choice, needed);
      s = node.inputs[chosen_side(choice)].source;
      continue;
    }
    const bool looks_inside = node.group >= 0 && p.table_input[n] < 0;
    const int *inner = looks_inside ? children_.lookup_ptr(key_of(Task{frame, n})) : nullptr;
    if (!inner) {
      string out = " is from ";
      append(out, view(program_.defs[f.def].label));
      out += '/';
      append_int(out, s.id);
      append(out, " (instance ");
      append(out, view(path_text(path_of(frame, s.id))));
      const string rows = rows_text(frame);
      append(out, rows.size() ? ", " : "");
      append(out, view(rows));
      out += ')';
      return out;
    }
    s = plan(*inner).def->results[socket_index(plan(*inner).def->outs, s.output)].source;
    frame = *inner;
  }
}

} // namespace ubertopo::proc
