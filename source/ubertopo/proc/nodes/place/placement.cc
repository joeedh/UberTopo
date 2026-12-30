/* The check of the agreed columns, what the ops place.* share, and place.set, place.at and place.connectors. All ops
 * are exact: they copy, hash, and calculate frames with the functions of frame.h. */

#include "ubertopo/proc/nodes/place/placement.h"

#include "ubertopo/proc/nodes/place/joint.h"

#include <algorithm>
#include <iterator>

namespace ubertopo::proc {

/* ---- The agreed columns ---- */

struct AgreedColumn {
  const char *name;
  CellType type;
  const Cells *Placements::*cells;
  /** For a message: where such a column comes from. */
  const char *source;
  /** What a row has if its table lacks the column. */
  AbsentValue absent = {};
};
static constexpr const char *kMadeByConnectors = "place.connectors makes it";
static constexpr const char *kMadeByMate = "place.mate makes it";
static constexpr const char *kMadeByJoint = "place.joint makes it";
/* Rows of a table without the column have the size 1, and are attached without a joint. */
static constexpr AbsentValue kFullSize = {1, ""}, kNoJoint = {0, "fastened"};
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
    {kScaleColumn, CellType::Float, &Placements::scales, "column.math makes such values", kFullSize},
    {kMateColumn, CellType::String, &Placements::mate, kMadeByJoint, kNoJoint},
    {kMateValueColumn, CellType::Float, &Placements::mate_value, kMadeByJoint},
    {kMateMinColumn, CellType::Float, &Placements::mate_min, kMadeByJoint},
    {kMateMaxColumn, CellType::Float, &Placements::mate_max, kMadeByJoint},
    {kMateNameColumn, CellType::String, &Placements::mate_name, kMadeByJoint},
};
/* Columns that belong together: from which place in kAgreed, and how many. */
struct AgreedGroup {
  int from, count;
};
static constexpr AgreedGroup kPlacedOn = {3, 2}, kAttachment = {6, 4}, kJoint = {11, 5};
static_assert(std::string_view(kAgreed[kPlacedOn.from].name) == kConnectorOfColumn);
static_assert(std::string_view(kAgreed[kAttachment.from].name) == kAttachedToColumn);
static_assert(std::string_view(kAgreed[kJoint.from].name) == kMateColumn);
static_assert(kJoint.from + kJoint.count == std::size(kAgreed));

bool find_agreed_column(std::string_view name, CellType &type, AbsentValue &absent)
{
  for (const AgreedColumn &column : kAgreed) {
    if (name == column.name) {
      type = column.type;
      absent = column.absent;
      return true;
    }
  }
  return false;
}

/* Other kinds of joints may need more columns. */
static bool is_reserved(std::string_view name)
{
  return name.starts_with("mate_") && std::none_of(std::begin(kAgreed), std::end(kAgreed),
                                                   [&](const AgreedColumn &column) { return name == column.name; });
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

/* `row 3 (id …) of items has the size 200 in the column "scale"` */
static void append_size(string &out, const Placements &in, std::string_view name, int row)
{
  append_row(out, *in.items->ids(), row);
  append(out, " of ");
  append(out, name);
  append(out, " has the size ");
  append_float(out, in.scale(row));
  append(out, " in the column \"scale\"");
}

/* Whether all sizes are allowed. A negative one would be a second way to mirror. */
static bool has_good_sizes(const Placements &in, std::string_view name, string &why)
{
  static_assert(kLeastScale == 0.01 && kMostScale == 100);
  for (int row = 0; in.scales && row < in.size(); row++) {
    const double size = in.scale(row);
    if (!(size >= kLeastScale && size <= kMostScale)) { /* also for a NaN */
      append_size(why, in, name, row);
      append(why, ", but a size has to be from 0.01 to 100");
      return false;
    }
  }
  return true;
}

/* Whether the joints, if there are any, belong to an attachment and have kinds that exist. */
static bool has_good_joints(const Placements &in, std::string_view name, string &why)
{
  if (!in.mate) {
    return true;
  }
  if (!in.attached_to) {
    append(why, name);
    append(why, " has the columns of a joint, but no column \"attached_to\" that says what the part is attached to; ");
    append(why, "take out mate, mate_value, mate_min, mate_max and mate_name with attr.remove");
    return false;
  }
  for (int row = 0; row < in.size(); row++) {
    JointKind kind;
    if (joint_kind(in.mate->text(row), kind)) {
      continue;
    }
    append_row(why, *in.items->ids(), row);
    append(why, " of ");
    append(why, name);
    append(why, " has ");
    append_excerpt(why, in.mate->text(row));
    append(why, " in the column \"mate\", which can only be \"fastened\", \"revolute\" or \"slider\"");
    return false;
  }
  return true;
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
  if (!is_whole(found, name, kPlacedOn, why) || !is_whole(found, name, kAttachment, why) ||
      !is_whole(found, name, kJoint, why))
  {
    return false;
  }
  if (found.connector_of && found.attached_to) {
    append(why, name);
    append(why, " has the columns \"connector_of\" and \"attached_to\", which would both name a parent; take out ");
    append(why, "\"connector_of\" and \"connector\", or the ");
    append(why, found.mate ? "nine" : "four");
    append(why, " columns of the attachment, with attr.remove");
    return false;
  }
  if (!has_good_sizes(found, name, why) || !has_good_joints(found, name, why)) {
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

FrameMatrix placement_matrix(const Frame &f, bool mirrored, double scale)
{
  FrameMatrix out = matrix_of(f);
  for (auto &line : out.m) {
    for (int c = 0; c < 3; c++) {
      line[c] *= scale;
    }
  }
  if (mirrored) {
    for (auto &line : out.m) {
      line[1] = 0 - line[1]; /* no -0 */
    }
  }
  return out;
}

Frame Placements::frame_on(int row, const Frame &own) const
{
  return compose(frame(row), is_mirrored(row) ? mirror_image(own) : own);
}

Frame Placements::own_connector(int row, const Connector &c) const
{
  Frame out = c.frame;
  for (double &x : out.at) {
    x *= scale(row);
  }
  return out;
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

bool is_free_row(OpCall &call, const Placements &items, int row, int input)
{
  if (!items.attached_to || (*items.attached_to->refs())[row] == ident::kNoId) {
    return true;
  }
  string what("it is attached by its connector ");
  append_excerpt(what, items.mate_connector->text(row));
  append(what, items.mate ? "; attr.remove of attached_to, attached_connector, mate_connector, mate_offset, mate, "
                            "mate_value, mate_min, mate_max and mate_name detaches it" :
                            "; attr.remove of attached_to, attached_connector, mate_connector and mate_offset "
                            "detaches it");
  fail_placement(call, items, row, view(what), input);
  return false;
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

void append_no_connector(string &out, const Prototype &prototype, std::string_view name)
{
  constexpr int kMostNames = 20;
  const int count = int(prototype.connectors().size());
  append(out, "no connector ");
  append_excerpt(out, name);
  append(out, count == 0 ? ", as it has none" : "; it has ");
  for (int i = 0; i < std::min(count, kMostNames); i++) {
    append(out, i == 0 ? "" : ", ");
    append_excerpt(out, view(prototype.connectors()[i].name));
  }
  if (count > kMostNames) {
    append(out, " and ");
    append_int(out, count - kMostNames);
    append(out, " more");
  }
}

const Connector *needs_connector(OpCall &call, const Placements &items, int row, std::string_view name, int input)
{
  const Prototype &prototype = items.prototype(row);
  if (const Connector *found = prototype.find(name)) {
    return found;
  }
  string what("its prototype has ");
  append_no_connector(what, prototype, name);
  fail_placement(call, items, row, view(what), input);
  return nullptr;
}

static void remove_group(Collection &items, AgreedGroup group)
{
  for (int i = group.from; i < group.from + group.count; i++) {
    items.remove(kAgreed[i].name);
  }
}

void remove_joint(Collection &items)
{
  remove_group(items, kJoint);
}

void remove_attachment(Collection &items)
{
  remove_group(items, kAttachment);
  remove_group(items, kJoint);
}

Frame with_gap(const Frame &connector, double gap)
{
  Frame along;
  along.at[2] = gap;
  return compose(connector, along);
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
  /* The new instance isn't the one that was attached. Its size is that of the row in `frames`. */
  Collection kept = *in.items;
  remove_attachment(kept);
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
  /* The size goes out too: what is placed on a connector has its own. */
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

/* ---- The table ---- */

bool add_place_op(OpTable &table, const char *name, Vector<InputDef> inputs, OpFn fn, string &why,
                  Vector<ParamDef> params)
{
  OpDef op;
  op.name = name;
  op.inputs = std::move(inputs);
  op.outputs.append(OutputDef{"items", table.find_type(kCollType)});
  op.params = std::move(params);
  op.fn = fn;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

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
  return add_place_op(table, "place.set",
                      {in("prototype", proto), in("frame", frame), in("mirrored", kBool), in("key", kInt)}, place_set,
                      why) &&
         add_place_op(table, "place.at",
                      {in("frames", coll), in("prototype", proto, true), {"mirror", kBool, false, yes}},
                      place_at, why) &&
         add_place_op(table, "place.connectors", {in("items", coll), in("name", kString)}, place_connectors, why) &&
         add_place_mate(table, why) && add_place_moves(table, why);
}

} // namespace ubertopo::proc
