/* place.mate and place.joint: attach parts to instances, connector to connector
 * (docs/plans/2026-12-24-placement-record/frames.md, "Attaching a part", and
 * docs/plans/2026-12-28-small-site/ops.md, "place.joint"). Both do the same, and place.joint also turns or shifts each
 * part. */

#include "ubertopo/proc/nodes/place/joint.h"

#include <iterator>
#include <span>

namespace ubertopo::proc {

/* The inputs of both ops. Each number is followed by the column that can replace it. */
constexpr int kItems = 0, kParents = 1, kConnector = 2, kParentConnector = 3, kOffset = 4;
/* Those of place.joint alone. */
constexpr int kValue = 6, kLeast = 8, kMost = 10, kName = 12, kNames = 13;

/* The column that names the parents, and the one with the names of their connectors. */
struct ParentColumns {
  const char *name;
  const Cells *refs;
  const Cells *connectors;
};

/* Finds the row of the parent for each item. Every parent has to be in `parents`, and none in `items`: otherwise the
 * result would depend on the order of the rows. False if the call has failed. */
static bool find_parents(OpCall &call, const Placements &in, const Placements &parents, const ParentColumns &columns,
                         Vector<int, 1> &out)
{
  litestl::util::Map<PersistentId, int> places;
  places.reserve(size_t(parents.size()));
  for (int row = 0; row < parents.size(); row++) {
    places.insert(parents.id(row), row);
  }
  /* by row of the parents: whether it is one of the items too */
  Vector<uint8_t, 1> is_item;
  is_item.resize(size_t(parents.size()));
  for (uint8_t &flag : is_item) {
    flag = 0;
  }
  for (int row = 0; row < in.size(); row++) {
    if (const int *place = places.lookup_ptr(in.id(row))) {
      is_item[*place] = 1;
    }
  }
  out.reserve_exact(size_t(in.size()));
  for (int row = 0; row < in.size(); row++) {
    const PersistentId id = (*columns.refs->refs())[row];
    const int *place = places.lookup_ptr(id);
    if (place && !is_item[*place]) {
      out.append(*place);
      continue;
    }
    string what;
    if (id == ident::kNoId) {
      append(what, "its ");
      append_excerpt(what, columns.name);
      append(what, " is null, so it has no parent");
    }
    else if (place || in.items->ids()->all().index_of(id) >= 0) {
      append(what, "its parent (id ");
      append_hash(what, id);
      append(what, ") is itself a row of items; a part can only be attached to the rows of an earlier collection");
    }
    else {
      append(what, "parents has no row with the id ");
      append_hash(what, id);
      append(what, ", which its ");
      append_excerpt(what, columns.name);
      append(what, " names");
    }
    fail_placement(call, in, row, view(what), place ? kItems : kParents);
    return false;
  }
  return true;
}

/* The connector @p name of the parent of an item. Null if there is none, and then the call has failed. */
static const Connector *needs_parent_connector(OpCall &call, const Placements &in, int row, const Placements &parents,
                                               int parent, std::string_view name)
{
  const Prototype &prototype = parents.prototype(parent);
  if (const Connector *found = prototype.find(name)) {
    return found;
  }
  string what("its parent is ");
  append_row(what, *parents.items->ids(), parent);
  append(what, " of parents, whose prototype has ");
  append_no_connector(what, prototype, name);
  fail_placement(call, in, row, view(what), kParents);
  return nullptr;
}

/* A number for all rows, or a column with one for each row, which wins. */
struct RowNumbers {
  int input = 0;
  double one = 0;
  const Cells *cells = nullptr;
  RowMap rows = {};

  double operator[](int row) const
  {
    return cells ? cells->as_float(rows[row]) : one;
  }
};
/* The input @p input and the column after it. False if the call has failed. */
static bool read_numbers(OpCall &call, const Placements &in, int input, bool takes_ints, RowNumbers &out)
{
  const int column = input + 1;
  out.input = input;
  out.one = call.number(input);
  if (!call.given(column)) {
    return true;
  }
  if (!(takes_ints ? needs_numbers(call, column) : needs_type(call, column, CellType::Float)) ||
      !match_column(call, *in.items->ids(), kItems, column, false, out.rows))
  {
    return false;
  }
  out.input = column;
  out.cells = &call.object<ColumnValues>(column).cells();
  return true;
}

/* What place.joint reads besides the inputs of place.mate, and the columns that it writes. */
struct JointColumns {
  explicit JointColumns(int count)
      : kinds(CellType::String, count), values(CellType::Float, count), leasts(CellType::Float, count),
        mosts(CellType::Float, count), names(CellType::String, count)
  {
  }
  RowNumbers value, least, most;
  std::string_view name;
  const Cells *name_cells = nullptr;
  RowMap name_rows;
  CellsBuilder kinds, values, leasts, mosts, names;
};
static bool read_joints(OpCall &call, const Placements &in, JointColumns &out)
{
  if (!read_numbers(call, in, kValue, true, out.value) || !read_numbers(call, in, kLeast, true, out.least) ||
      !read_numbers(call, in, kMost, true, out.most))
  {
    return false;
  }
  out.name = view(call.input(kName).value().s);
  if (!call.given(kNames)) {
    return true;
  }
  out.name_cells = &call.object<ColumnValues>(kNames).cells();
  return needs_type(call, kNames, CellType::String) &&
         match_column(call, *in.items->ids(), kItems, kNames, false, out.name_rows);
}

/* Adds the joint of a row to the columns and gives it in @p out. False if the call has failed. */
static bool add_joint(OpCall &call, const Placements &in, int row, JointKind kind, JointColumns &joints, Joint &out)
{
  out = Joint{kind, joints.value[row], joints.least[row], joints.most[row]};
  const std::string_view name = joints.name_cells ? joints.name_cells->text(joints.name_rows[row]) : joints.name;
  if (const JointFault fault = check_joint(out); fault != JointFault::None) {
    string what("its ");
    append_joint_fault(what, fault, out, name);
    fail_placement(call, in, row, view(what), fault == JointFault::NoRange ? joints.least.input : joints.value.input);
    return false;
  }
  joints.kinds.add_text(kJointKinds[int(kind)]);
  joints.values.add_float(out.value);
  joints.leasts.add_float(out.least);
  joints.mosts.add_float(out.most);
  joints.names.add_text(name);
  return true;
}

/* Both ops. place.mate has the kind `Fastened`. */
static void attach(OpCall &call, JointKind kind)
{
  const bool has_joints = kind != JointKind::Fastened;
  const Placements in = read_placements(call, kItems, PlacementRows::Instances);
  if (!in || !only_one_frame(call, kItems)) {
    return;
  }
  const Placements parents = read_placements(call, kParents, PlacementRows::Instances);
  if (!parents) {
    return;
  }
  const ParentColumns columns =
      in.connector_of ? ParentColumns{kConnectorOfColumn, in.connector_of, in.connector} :
                        ParentColumns{kAttachedToColumn, in.attached_to, in.attached_connector};
  if (!columns.refs) {
    string message = op_says(call);
    append(message, "items has neither a column \"connector_of\" nor \"attached_to\", which would name the parents");
    append_columns(message, *in.items);
    append(message, "; place.connectors makes \"connector_of\"");
    return call.fail(std::move(message), kItems);
  }
  const int count = in.size();
  RowNumbers gap;
  JointColumns joints(has_joints ? count : 0);
  Vector<int, 1> parent_rows;
  if (!read_numbers(call, in, kOffset, has_joints, gap) || (has_joints && !read_joints(call, in, joints)) ||
      !find_parents(call, in, parents, columns, parent_rows))
  {
    return;
  }

  const std::string_view own_name = view(call.input(kConnector).value().s);
  const std::string_view given_name = view(call.input(kParentConnector).value().s);
  CellsBuilder frames(CellType::Frame, count), own_names(CellType::String, count), gaps(CellType::Float, count);
  CellsBuilder names(CellType::String, count);
  for (int row = 0; row < count; row++) {
    const int parent = parent_rows[row];
    const std::string_view name = given_name.empty() ? columns.connectors->text(row) : given_name;
    const Connector *own = needs_connector(call, in, row, own_name, kItems);
    if (!own) {
      return;
    }
    const Connector *there = needs_parent_connector(call, in, row, parents, parent, name);
    if (!there) {
      return;
    }
    /* Each connector moves with the size of its part. The gap and the joint's value stay as they are. */
    Attachment a;
    a.there = parents.own_connector(parent, *there);
    a.own = in.own_connector(row, *own);
    a.gap = gap[row];
    a.parent_mirrored = parents.is_mirrored(parent);
    a.mirrored = in.is_mirrored(row);
    if (has_joints && !add_joint(call, in, row, kind, joints, a.joint)) {
      return;
    }
    if (!add_new_frame(call, frames, in, row, attached_frame(parents.frame(parent), a), kItems)) {
      return;
    }
    own_names.add_text(own_name);
    names.add_text(name);
    gaps.add_float(a.gap);
  }

  Collection out = *in.items;
  out.set(kAttachedToColumn, CellsPtr(columns.refs));
  const struct {
    const char *name;
    CellsBuilder &cells;
  } made[] = {{kFrameColumn, frames},
              {kAttachedConnectorColumn, names},
              {kMateConnectorColumn, own_names},
              {kMateOffsetColumn, gaps},
              /* from here on only place.joint */
              {kMateColumn, joints.kinds},
              {kMateValueColumn, joints.values},
              {kMateMinColumn, joints.leasts},
              {kMateMaxColumn, joints.mosts},
              {kMateNameColumn, joints.names}};
  constexpr int kOfMate = 4;
  for (const auto &column : std::span(made).first(has_joints ? std::size(made) : kOfMate)) {
    string why;
    CellsPtr cells = column.cells.finish(why);
    if (!cells) {
      return call.fail(op_says(call) + why, kItems);
    }
    out.set(column.name, std::move(cells));
  }
  if (!has_joints) {
    remove_joint(out);
  }
  out.remove(kConnectorOfColumn);
  out.remove(kConnectorColumn);
  call.give(0, make_object(std::move(out)));
}

static void place_mate(OpCall &call)
{
  attach(call, JointKind::Fastened);
}

static void place_joint(OpCall &call)
{
  attach(call, call.param(0).i == 0 ? JointKind::Revolute : JointKind::Slider);
}

/* The inputs that both ops have. */
static Vector<InputDef> mate_inputs(const OpTable &table)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const auto in = [](const char *name, TypeId input, bool optional = false) {
    return InputDef{name, input, optional, Value()};
  };
  return {in("items", coll),    in("parents", coll),        in("connector", kString), in("parent_connector", kString),
          in("offset", kFloat), in("offsets", column, true)};
}

bool add_place_mate(OpTable &table, string &why)
{
  TypeDef type;
  type.name = kMateType;
  type.kind = TypeKind::Enum;
  type.items = Vector<string>{"fastened"};
  const TypeId mate = table.add_type(std::move(type), why);
  return mate >= 0 && add_place_op(table, "place.mate", mate_inputs(table), place_mate, why,
                                   {ParamDef{"type", mate, true, Value()}});
}

bool add_place_joint(OpTable &table, string &why)
{
  if (table.find_type(kMateType) == kNoType) {
    why = "place.joint needs the ops on placements in the table first";
    return false;
  }
  TypeDef type;
  type.name = kJointType;
  type.kind = TypeKind::Enum;
  type.items = Vector<string>{"revolute", "slider"};
  const TypeId joint = table.add_type(std::move(type), why);
  if (joint < 0) {
    return false;
  }
  const TypeId column = table.find_type(kColumnType);
  Vector<InputDef> inputs = mate_inputs(table);
  const struct {
    const char *name, *column;
    double value;
  } numbers[] = {{"value", "values", 0}, {"least", "leasts", -180}, {"most", "mosts", 180}};
  for (const auto &n : numbers) {
    Value v;
    v.type = kFloat;
    v.f[0] = n.value;
    inputs.append(InputDef{n.name, kFloat, false, v});
    inputs.append(InputDef{n.column, column, true, Value()});
  }
  inputs.append(InputDef{"name", kString, false, Value()});
  inputs.append(InputDef{"names", column, true, Value()});
  return add_place_op(table, "place.joint", std::move(inputs), place_joint, why,
                      {ParamDef{"type", joint, true, Value()}});
}

} // namespace ubertopo::proc
