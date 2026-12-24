/* The check of the agreed columns, and the ops place.*. All ops are exact: they copy, hash, and calculate frames with
 * the functions of frame.h. */

#include "ubertopo/proc/nodes/placement.h"

#include <algorithm>

namespace ubertopo::proc {

/* ---- The agreed columns ---- */

struct AgreedColumn {
  const char *name;
  CellType type;
  const Cells *Placements::*cells;
  /** For a message: where such a column comes from. */
  const char *source;
};
static constexpr const char *kMadeByConnectors = "place.connectors makes it";
static constexpr const char *kMadeByMate = "place.mate makes it";
static constexpr AgreedColumn kAgreed[] = {
    {kFrameColumn, CellType::Frame, &Placements::frames, "column.frame makes such values"},
    {kPrototypeColumn, CellType::Prototype, &Placements::prototypes,
     "place.at makes it, and column.lookup finds such values by name"},
    {kMirroredColumn, CellType::Bool, &Placements::mirrored, "column.is and column.compare make such values"},
    {kConnectorOfColumn, CellType::Ref, &Placements::connector_of, kMadeByConnectors},
    {kConnectorColumn, CellType::String, &Placements::connector, kMadeByConnectors},
    {kConnectorKindColumn, CellType::String, &Placements::connector_kind, kMadeByConnectors},
    {kAttachedToColumn, CellType::Ref, &Placements::attached_to, kMadeByMate},
    {kAttachedConnectorColumn, CellType::String, &Placements::attached_connector, kMadeByMate},
    {kMateConnectorColumn, CellType::String, &Placements::mate_connector, kMadeByMate},
    {kMateOffsetColumn, CellType::Float, &Placements::mate_offset, kMadeByMate},
};
/* Columns that belong together: from which place in kAgreed, and how many. */
struct AgreedGroup {
  int from, count;
};
static constexpr AgreedGroup kPlacedOn = {3, 2}, kAttachment = {6, 4};
static_assert(std::string_view(kAgreed[kPlacedOn.from].name) == kConnectorOfColumn);
static_assert(std::string_view(kAgreed[kAttachment.from].name) == kAttachedToColumn);

/* Plan 8 gives instances a scale, and plan 9 gives joints more columns. */
static bool is_reserved(std::string_view name)
{
  constexpr std::string_view kMate = "mate_";
  return name == "scale" || name == "mate" ||
         (name.substr(0, kMate.size()) == kMate && name != kMateConnectorColumn && name != kMateOffsetColumn);
}

/* `; it has "a", "b"; place.connectors makes it` */
static void append_source(string &out, const Collection &items, const AgreedColumn &column)
{
  append_columns(out, items);
  append(out, "; ");
  append(out, column.source);
}

/* Whether the group is complete or not there at all. */
static bool is_whole(const Placements &in, std::string_view name, AgreedGroup group, string &why)
{
  const AgreedColumn *first = nullptr, *missing = nullptr;
  string names;
  for (int i = group.from; i < group.from + group.count; i++) {
    const AgreedColumn &column = kAgreed[i];
    if (in.*column.cells) {
      first = first ? first : &column;
      continue;
    }
    append(names, missing ? ", " : "");
    append_excerpt(names, column.name);
    missing = missing ? missing : &column;
  }
  if (!first || !missing) {
    return true;
  }
  append(why, name);
  append(why, " has the column ");
  append_excerpt(why, first->name);
  append(why, " without ");
  append(why, view(names));
  append_source(why, *in.items, *missing);
  return false;
}

bool read_placements(const Collection &items, std::string_view name, PlacementRows rows, Placements &out, string &why)
{
  out = Placements();
  why = "";
  for (const Collection::Column &c : items.columns()) {
    if (is_reserved(view(c.name))) {
      append(why, name);
      append(why, " has the column ");
      append_excerpt(why, view(c.name));
      append(why, ", a name that is reserved for placements; use another name, or take it out with attr.remove");
      return false;
    }
  }
  Placements found;
  found.items = &items;
  for (const AgreedColumn &column : kAgreed) {
    const Cells *cells = items.find(column.name);
    const bool needed = column.type == CellType::Frame ||
                        (column.type == CellType::Prototype && rows == PlacementRows::Instances);
    if (cells ? cells->type() == column.type : !needed) {
      found.*column.cells = cells;
      continue;
    }
    append(why, name);
    append(why, cells ? " has the column " : " has no column ");
    append_excerpt(why, column.name);
    if (cells) {
      append(why, " with values of the type ");
      append(why, cell_type_name(cells->type()));
      append(why, ", not ");
      append(why, cell_type_name(column.type));
    }
    append_source(why, items, column);
    return false;
  }
  if (!is_whole(found, name, kPlacedOn, why) || !is_whole(found, name, kAttachment, why)) {
    return false;
  }
  if (found.connector_of && found.attached_to) {
    append(why, name);
    append(why, " has the columns \"connector_of\" and \"attached_to\", which would both name a parent; take out ");
    append(why, "\"connector_of\" and \"connector\", or the four columns of the attachment, with attr.remove");
    return false;
  }
  out = found;
  return true;
}

Placements read_placements(OpCall &call, int input, PlacementRows rows)
{
  Placements out;
  string why;
  if (!read_placements(call.object<Collection>(input), view(call.op().inputs[input].name), rows, out, why)) {
    call.fail(op_says(call) + why, input);
  }
  return out;
}

FrameMatrix Placements::matrix(int row) const
{
  FrameMatrix out = matrix_of(frame(row));
  if (is_mirrored(row)) {
    for (auto &line : out.m) {
      line[1] = 0 - line[1]; /* no -0 */
    }
  }
  return out;
}

Frame Placements::connector_frame(int row, const Connector &c) const
{
  return compose(frame(row), is_mirrored(row) ? mirror_image(c.frame) : c.frame);
}

/* ---- What the ops share ---- */

void fail_placement(OpCall &call, const Placements &items, int row, std::string_view what, int input)
{
  string message = op_says(call);
  append_row(message, *items.items->ids(), row);
  append(message, ": ");
  append(message, what);
  call.fail(std::move(message), input);
}

bool only_one_frame(OpCall &call, int input)
{
  for (const Collection::Column &c : call.object<Collection>(input).columns()) {
    if (c.cells->type() != CellType::Frame || view(c.name) == kFrameColumn) {
      continue;
    }
    string message = op_says(call);
    append(message, view(call.op().inputs[input].name));
    append(message, " has a second column of frames, ");
    append_excerpt(message, view(c.name));
    append(message, ", which would stay where it is; take it out with attr.remove, or do this before the attr.join");
    call.fail(std::move(message), input);
    return false;
  }
  return true;
}

const Connector *needs_connector(OpCall &call, const Placements &items, int row, std::string_view name, int input)
{
  const Prototype &prototype = items.prototype(row);
  if (const Connector *found = prototype.find(name)) {
    return found;
  }
  constexpr int kMostNames = 20;
  const int count = int(prototype.connectors().size());
  string what("its prototype has no connector ");
  append_excerpt(what, name);
  append(what, count == 0 ? ", as it has none" : "; it has ");
  for (int i = 0; i < std::min(count, kMostNames); i++) {
    append(what, i == 0 ? "" : ", ");
    append_excerpt(what, view(prototype.connectors()[i].name));
  }
  if (count > kMostNames) {
    append(what, " and ");
    append_int(what, count - kMostNames);
    append(what, " more");
  }
  fail_placement(call, items, row, view(what), input);
  return nullptr;
}

bool add_new_frame(OpCall &call, CellsBuilder &frames, const Placements &items, int row, const Frame &f, int input)
{
  if (!is_finite(f)) {
    fail_placement(call, items, row, "its new position is too large for a number", input);
    return false;
  }
  add_frame(frames, f);
  return true;
}

/* Copies the columns of @p items to @p out, whose rows were made from them: each from the one that @p from says. A ref
 * to a row of @p items is changed to the row of @p out that partner(row of out, row of items) gives, or to null if that
 * is -1. Any other ref stays. False if the call has failed. */
template <typename Partner>
static bool carry_columns(OpCall &call, const Collection &items, int input, const RowMap &from, const Partner &partner,
                          Collection &out)
{
  litestl::util::Map<PersistentId, int> places;
  bool has_places = false;
  for (const Collection::Column &c : items.columns()) {
    string why;
    CellsPtr cells;
    if (c.cells->type() != CellType::Ref) {
      cells = take_rows(c.cells, from, why);
      if (!cells) {
        call.fail(op_says(call) + why, input);
        return false;
      }
      out.set(view(c.name), std::move(cells));
      continue;
    }
    if (!has_places) {
      has_places = true;
      places.reserve(size_t(items.size()));
      for (int row = 0; row < items.size(); row++) {
        places.insert((*items.ids())[row], row);
      }
    }
    CellsBuilder refs(CellType::Ref, out.size());
    for (int row = 0; row < out.size(); row++) {
      PersistentId id = (*c.cells->refs())[from[row]];
      if (const int *named = places.lookup_ptr(id)) {
        const int made = partner(row, *named);
        id = made < 0 ? ident::kNoId : (*out.ids())[made];
      }
      refs.add_ref(id);
    }
    out.set(view(c.name), refs.finish(why));
  }
  return true;
}

/* ---- The ops ---- */

static void place_set(OpCall &call)
{
  constexpr int kPrototype = 0, kFrame = 1, kMirrored = 2, kKey = 3;
  if (!check_row_count(call, 1)) {
    return;
  }
  Rows rows(1);
  rows.add(call.make_id(), ident::derive(ident::tag::ProcDraw, "key", call.input(kKey).value().i));
  CellsBuilder frames(CellType::Frame, 1), prototypes(CellType::Prototype, 1), mirrored(CellType::Bool, 1);
  add_frame(frames, call.object<FrameValue>(kFrame).frame);
  prototypes.add_prototype(call.input(kPrototype).shared_object());
  mirrored.add_bool(call.input(kMirrored).value().b);
  string why;
  Collection out(std::move(rows));
  out.set(kFrameColumn, frames.finish(why));
  out.set(kPrototypeColumn, prototypes.finish(why));
  out.set(kMirroredColumn, mirrored.finish(why));
  call.give(0, make_object(std::move(out)));
}

static void place_at(OpCall &call)
{
  constexpr int kFrames = 0, kPrototype = 1, kMirror = 2;
  const Placements in = read_placements(call, kFrames, PlacementRows::FramesOnly);
  if (!in) {
    return;
  }
  const bool given = call.given(kPrototype);
  if (given == (in.prototypes != nullptr)) {
    string message = op_says(call);
    if (given) {
      append(message, "frames has a column \"prototype\", and the input prototype is given too; only one can say ");
      append(message, "what stands there");
    }
    else {
      append(message, "the input prototype isn't given, and frames has no column \"prototype\"");
      append_columns(message, *in.items);
    }
    return call.fail(std::move(message), given ? kPrototype : kFrames);
  }
  const int count = in.size();
  if (!check_row_count(call, count)) {
    return;
  }
  Rows rows(count);
  for (int row = 0; row < count; row++) {
    rows.add(call.make_id(in.id(row)), (*in.items->draw_keys())[row]);
  }
  /* The new instance isn't the one that was attached. */
  Collection kept = *in.items;
  for (int i = 0; i < kAttachment.count; i++) {
    kept.remove(kAgreed[kAttachment.from + i].name);
  }
  RowMap same;
  same.same = true;
  Collection out(std::move(rows));
  if (!carry_columns(call, kept, kFrames, same, [](int, int named) { return named; }, out)) {
    return;
  }
  string why;
  if (given) {
    CellsBuilder prototypes(CellType::Prototype, count);
    const ObjectPtr prototype = call.input(kPrototype).shared_object();
    for (int row = 0; row < count; row++) {
      prototypes.add_prototype(prototype);
    }
    out.set(kPrototypeColumn, prototypes.finish(why));
  }
  /* The column stays, so that the names of the columns don't depend on the flag. */
  if (in.mirrored && !call.input(kMirror).value().b) {
    CellsBuilder mirrored(CellType::Bool, count);
    for (int row = 0; row < count; row++) {
      mirrored.add_bool(false);
    }
    out.set(kMirroredColumn, mirrored.finish(why));
  }
  call.give(0, make_object(std::move(out)));
}

static void place_connectors(OpCall &call)
{
  constexpr int kItems = 0, kName = 1;
  const Placements in = read_placements(call, kItems, PlacementRows::Instances);
  if (!in) {
    return;
  }
  const std::string_view name = view(call.input(kName).value().s);
  const bool all = name.empty();
  int64_t count = 0;
  for (int i = 0; i < in.size(); i++) {
    if (!all && !needs_connector(call, in, i, name, kItems)) {
      return;
    }
    count += all ? int64_t(in.prototype(i).connectors().size()) : 1;
  }
  if (!check_row_count(call, count)) {
    return;
  }
  Rows rows{int(count)};
  RowMap from;               /* by new row: the instance */
  Vector<int, 1> first_rows; /* by instance: its first new row */
  from.at.reserve_exact(size_t(count));
  first_rows.reserve_exact(size_t(in.size()));
  CellsBuilder frames(CellType::Frame, int(count)), mirrored(CellType::Bool, int(count));
  CellsBuilder instances(CellType::Ref, int(count)), names(CellType::String, int(count));
  CellsBuilder kinds(CellType::String, int(count));
  for (int i = 0; i < in.size(); i++) {
    first_rows.append(rows.size());
    const auto add = [&](const Connector &c) {
      rows.add(call.make_id(in.id(i), view(c.name)),
               ident::derive(ident::tag::ProcDraw, "connector", (*in.items->draw_keys())[i], view(c.name)));
      from.at.append(i);
      mirrored.add_bool(in.is_mirrored(i));
      instances.add_ref(in.id(i));
      names.add_text(view(c.name));
      kinds.add_text(view(c.kind));
      return add_new_frame(call, frames, in, i, in.connector_frame(i, c), kItems);
    };
    if (!all) {
      if (!add(*in.prototype(i).find(name))) {
        return;
      }
      continue;
    }
    for (const Connector &c : in.prototype(i).connectors()) {
      if (!add(c)) {
        return;
      }
    }
  }
  /* A ref to an instance becomes one to the connector of the same name there. */
  const auto partner = [&](int row, int named) {
    if (!all) {
      return named;
    }
    const Prototype &own = in.prototype(from[row]), &other = in.prototype(named);
    const int place = row - first_rows[from[row]];
    if (&own == &other) {
      return first_rows[named] + place;
    }
    const Connector *found = other.find(view(own.connectors()[place].name));
    return found ? first_rows[named] + int(found - other.connectors().data()) : -1;
  };
  Collection kept = *in.items;
  for (const AgreedColumn &column : kAgreed) {
    kept.remove(column.name);
  }
  Collection out(std::move(rows));
  if (!carry_columns(call, kept, kItems, from, partner, out)) {
    return;
  }
  const struct {
    const char *name;
    CellsBuilder &cells;
  } made[] = {{kFrameColumn, frames},
              {kMirroredColumn, mirrored},
              {kConnectorOfColumn, instances},
              {kConnectorColumn, names},
              {kConnectorKindColumn, kinds}};
  for (const auto &column : made) {
    string why;
    CellsPtr cells = column.cells.finish(why);
    if (!cells) {
      return call.fail(op_says(call) + why, kItems);
    }
    out.set(column.name, std::move(cells));
  }
  call.give(0, make_object(std::move(out)));
}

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

/* ---- The table ---- */

bool add_placement_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), frame = table.find_type(kFrameType);
  const TypeId proto = table.find_type(kProtoType);
  if (coll == kNoType || frame == kNoType || proto == kNoType) {
    why = "placements need the types coll, frame and proto in the table first";
    return false;
  }
  Value yes;
  yes.type = kBool;
  yes.b = true;
  const auto in = [](const char *name, TypeId type, bool optional = false) {
    return InputDef{name, type, optional, Value()};
  };
  const auto add = [&](const char *name, Vector<InputDef> inputs, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs.append(OutputDef{"items", coll});
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  return add("place.set", {in("prototype", proto), in("frame", frame), in("mirrored", kBool), in("key", kInt)},
             place_set) &&
         add("place.at", {in("frames", coll), in("prototype", proto, true), {"mirror", kBool, false, yes}}, place_at) &&
         add("place.connectors", {in("items", coll), in("name", kString)}, place_connectors) &&
         add("place.move", {in("items", coll), in("by", frame), in("mirrored", kBool)}, place_move);
}

} // namespace ubertopo::proc
