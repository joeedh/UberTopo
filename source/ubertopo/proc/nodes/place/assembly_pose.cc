#include "ubertopo/proc/nodes/place/assembly_pose.h"

#include <algorithm>
#include <cstring>

namespace ubertopo::proc {

/* ---- The parts ---- */

int AssemblyParts::find(PersistentId id) const
{
  const int *at = id == ident::kNoId ? nullptr : places.lookup_ptr(id);
  return at ? *at : -1;
}

void append_part(string &out, const AssemblyParts &from, int part)
{
  const AssemblyParts::Part &p = from.parts[part];
  append_row(out, *from.tables->items(p.table).ids(), p.row);
  append(out, " of ");
  append_excerpt(out, view(from.tables->name(p.table)));
}

bool read_parts(OpCall &call, int input, AssemblyParts &out)
{
  out.tables = &call.object<AssemblyTables>(input);
  out.places.reserve(size_t(out.tables->row_count()));
  out.parts.reserve_exact(size_t(out.tables->row_count()));
  for (int t = 0; t < out.tables->size(); t++) {
    const Collection &items = out.tables->items(t);
    const std::string_view name = view(out.tables->name(t));
    string why;
    Placements rows;
    if (!read_placements(items, name, PlacementRows::Instances, rows, why)) {
      call.fail(op_says(call) + why, input);
      return false;
    }
    for (const Collection::Column &c : items.columns()) {
      if (c.cells->type() == CellType::Frame && view(c.name) != kFrameColumn) {
        string message = op_says(call);
        append(message, "the table ");
        append_excerpt(message, name);
        append(message, " has a second column of frames, ");
        append_excerpt(message, view(c.name));
        append(message, ", which would stay where it is; take it out with attr.remove");
        call.fail(std::move(message), input);
        return false;
      }
    }
    out.items.append(rows);
    out.first.append(out.size());
    for (int row = 0; row < items.size(); row++) {
      out.places.insert(rows.id(row), out.size());
      out.parts.append(AssemblyParts::Part{t, row});
    }
  }
  for (AssemblyParts::Part &p : out.parts) {
    const Placements &items = out.items[p.table];
    if (const Cells *refs = items.attached_to ? items.attached_to : items.connector_of) {
      p.parent = out.find((*refs->refs())[p.row]);
    }
  }
  return true;
}

/* ---- The list ---- */

double AssemblyPoses::Entry::value(int copy) const
{
  /* Two steps that are rounded one after the other. The product isn't kept in more digits, as a fused multiply-add
   * would do: this repository is compiled without them (CMakeLists.txt, "Determinism contract"). */
  const double product = numbers->as_float(copy) * times;
  return product + plus + 0.0; /* no -0 */
}

/* Whether the row has a joint that can have a value. */
static bool has_joint(const Placements &items, int row)
{
  return items.mate && joint_in(items, row).kind != JointKind::Fastened;
}

/* `; it has "pan", "tilt"`, each name once, and how many joints have none. */
static void append_joints(string &out, const AssemblyParts &from)
{
  constexpr int kMostNames = 20;
  Vector<std::string_view, kMostNames + 1> names;
  int nameless = 0;
  for (const AssemblyParts::Part &p : from.parts) {
    const Placements &items = from.items[p.table];
    if (!has_joint(items, p.row)) {
      continue;
    }
    const std::string_view name = items.mate_name->text(p.row);
    nameless += name.empty();
    if (!name.empty() && int(names.size()) <= kMostNames && !names.contains(name)) {
      names.append(name);
    }
  }
  append(out, names.size() == 0 ? "; none of its joints has a name" : "; it has ");
  for (int i = 0; i < std::min(int(names.size()), kMostNames); i++) {
    append(out, i == 0 ? "" : ", ");
    append_excerpt(out, names[i]);
  }
  append(out, int(names.size()) > kMostNames ? " and more" : "");
  if (nameless > 0) {
    append(out, "; joints without a name: ");
    append_int(out, nameless);
    append(out, " (the input name of place.joint gives one)");
  }
}

/* By part: the entry for its joint, or -1. False if the call has failed. */
bool AssemblyPoses::find_joints(OpCall &call, Vector<int, 1> &entry_of) const
{
  constexpr int kParts = 0;
  Vector<int> by_name, found;
  for (int i = 0; i < entry_count(); i++) {
    by_name.append(i);
    found.append(0);
  }
  std::sort(by_name.begin(), by_name.end(), [&](int a, int b) { return entries_[a].joint < entries_[b].joint; });
  entry_of.resize(size_t(from_->size()));
  for (int p = 0; p < from_->size(); p++) {
    entry_of[p] = -1;
    const Placements &items = from_->items_of(p);
    const int row = from_->parts[p].row;
    if (!has_joint(items, row)) {
      continue;
    }
    const std::string_view name = items.mate_name->text(row);
    const auto at = std::lower_bound(by_name.begin(), by_name.end(), name,
                                     [&](int entry, std::string_view text) { return entries_[entry].joint < text; });
    if (at == by_name.end() || entries_[*at].joint != name) {
      continue;
    }
    if (from_->parts[p].parent < 0) {
      string message = op_says(call);
      append_part(message, *from_, p);
      append(message, " has the joint ");
      append_excerpt(message, name);
      append(message, ", but the part it is attached to isn't in the assembly; add that table with assembly.add");
      call.fail(std::move(message), kParts);
      return false;
    }
    entry_of[p] = *at;
    found[*at]++;
  }
  /* The names in a table without rows aren't known. Its joints may be the ones that an entry is for. */
  for (const Placements &items : from_->items) {
    if (items.mate && items.size() == 0) {
      return true;
    }
  }
  for (int i = 0; i < entry_count(); i++) {
    if (found[i] == 0) {
      string message = op_says(call);
      append(message, "the assembly has no joint ");
      append_excerpt(message, entries_[i].joint);
      append_joints(message, *from_);
      call.fail(std::move(message), kParts);
      return false;
    }
  }
  return true;
}

/* ---- The moves ---- */

Frame AssemblyPoses::Move::on_parent(const Frame &parent) const
{
  if (is_attached) {
    return attached_frame(parent, attachment);
  }
  return compose(parent, attachment.parent_mirrored ? mirror_image(attachment.there) : attachment.there);
}

/* What stands between the part of @p m and the one below it. False if the call has failed. */
bool AssemblyPoses::find_connectors(OpCall &call, Move &m) const
{
  const AssemblyParts::Part &part = from_->parts[m.part], &below = from_->parts[part.parent];
  const Placements &items = from_->items[part.table], &parents = from_->items[below.table];
  Attachment &a = m.attachment;
  m.is_attached = items.attached_to != nullptr;
  a.parent_mirrored = parents.is_mirrored(below.row);
  a.mirrored = items.is_mirrored(part.row);

  const std::string_view there_name = (m.is_attached ? items.attached_connector : items.connector)->text(part.row);
  const std::string_view own_name = m.is_attached ? items.mate_connector->text(part.row) : std::string_view();
  const Connector *there = parents.prototype(below.row).find(there_name);
  const Connector *own = m.is_attached ? items.prototype(part.row).find(own_name) : nullptr;
  if (!there || (m.is_attached && !own)) {
    string message = op_says(call);
    append_part(message, *from_, m.part);
    append(message, " has to move with a joint, but ");
    append(message, there ? "its prototype" : "the prototype of the part it stands on");
    append(message, " has no connector ");
    append_excerpt(message, there ? own_name : there_name);
    call.fail(std::move(message), 0);
    return false;
  }
  a.there = parents.own_connector(below.row, *there);
  if (m.is_attached) {
    a.own = items.own_connector(part.row, *own);
    a.gap = items.mate_offset->number(part.row);
    a.joint = joint_in(items, part.row);
  }
  return true;
}

static bool same_bits(const Frame &a, const Frame &b)
{
  return std::memcmp(a.at, b.at, sizeof(a.at)) == 0 && std::memcmp(a.turn, b.turn, sizeof(a.turn)) == 0;
}

/* Lists the parts that the entries can move, each after the one that it stands on. It walks down from every part until
 * it reaches one that it knows, so each part is visited once, however long the chains are. read_assembly() follows only
 * attached parts. Here a placed part moves too, so a loop can go through one. */
bool AssemblyPoses::find_moves(OpCall &call, const Vector<int, 1> &entry_of)
{
  enum : int { kUnknown = -3, kOnTheWay = -2, kStays = -1 }; /* or its place in moves_ */
  Vector<int, 1> state, chain;
  state.resize(size_t(from_->size()));
  std::fill(state.begin(), state.end(), int(kUnknown));
  for (int start = 0; start < from_->size(); start++) {
    chain.clear();
    int at = start;
    while (at >= 0 && state[at] == kUnknown) {
      state[at] = kOnTheWay;
      chain.append(at);
      at = from_->parts[at].parent;
    }
    if (at >= 0 && state[at] == kOnTheWay) {
      string message = op_says(call);
      append_part(message, *from_, at);
      append(message, from_->parts[at].parent == at ? " is attached to itself" :
                                                      " stands on itself, by way of the parts that it stands on");
      call.fail(std::move(message), 0);
      return false;
    }
    for (int i = int(chain.size()) - 1; i >= 0; i--) {
      const int part = chain[i], parent = from_->parts[part].parent;
      state[part] = kStays;
      if (entry_of[part] < 0 && (parent < 0 || state[parent] == kStays)) {
        continue;
      }
      Move m;
      m.part = part;
      m.entry = entry_of[part];
      m.parent = state[parent];
      m.parent_frame = from_->frame(parent);
      m.first_frame = from_->frame(part);
      if (!find_connectors(call, m)) {
        return false;
      }
      m.first_value = m.attachment.joint.value;
      const Frame expected = m.on_parent(m.parent_frame);
      m.is_off = !same_bits(expected, m.first_frame);
      if (m.is_off) {
        m.off = compose(inverse(expected), m.first_frame);
      }
      state[part] = int(moves_.size());
      moves_.append(m);
    }
  }
  return true;
}

bool AssemblyPoses::read(OpCall &call, int before, const AssemblyParts &from, const Placements &frames, int input)
{
  constexpr int kJoint = 0, kColumn = 1, kTimes = 2, kPlus = 3;
  from_ = &from;
  frames_ = &frames;
  input_ = input;
  const Records records = call.records(0, before);
  if (!records) {
    return false;
  }
  list_ = records.list;
  const List &list = *list_;
  for (int i = 0; i < list.size(); i++) {
    Entry e;
    e.joint = view(list.text(i, kJoint));
    e.times = list.number(i, kTimes);
    e.plus = list.number(i, kPlus);
    if (e.joint.empty()) {
      string message = op_says(call);
      append(message, "entry ");
      append_int(message, i);
      append(message, " of the poses has no name of a joint");
      call.fail(std::move(message));
      return false;
    }
    entries_.append(e);
  }
  if (entry_count() == 0) {
    return true;
  }
  Vector<int, 1> entry_of;
  if (!find_joints(call, entry_of)) {
    return false;
  }
  for (int i = 0; i < entry_count(); i++) {
    const std::string_view column = view(list.text(i, kColumn));
    entries_[i].numbers = number_column(call, input, column.empty() ? entries_[i].joint : column);
    if (!entries_[i].numbers) {
      return false;
    }
  }
  return find_moves(call, entry_of);
}

bool AssemblyPoses::set_copy(OpCall &call, int copy)
{
  for (Move &m : moves_) {
    Joint &joint = m.attachment.joint;
    joint.value = m.first_value;
    if (m.entry >= 0) {
      const Entry &e = entries_[m.entry];
      joint.value = e.value(copy);
      if (const JointFault fault = check_joint(joint); fault != JointFault::None) {
        string what;
        const Cells *key = frames_->items->find("key");
        if (key && key->type() == CellType::String) {
          append(what, "in the copy ");
          append_excerpt(what, key->text(copy));
          append(what, " ");
        }
        append(what, "the ");
        append_joint_fault(what, fault, joint, e.joint);
        append(what, "; the joint is that of ");
        append_part(what, *from_, m.part);
        fail_placement(call, *frames_, copy, view(what), input_);
        return false;
      }
    }
    m.value = joint.value;
    const bool is_carried = m.parent >= 0 && moves_[m.parent].has_moved;
    m.has_moved = is_carried || m.value != m.first_value;
    m.frame = m.first_frame;
    if (m.has_moved) {
      m.frame = m.on_parent(is_carried ? moves_[m.parent].frame : m.parent_frame);
      m.frame = m.is_off ? compose(m.frame, m.off) : m.frame;
    }
  }
  return true;
}

} // namespace ubertopo::proc
