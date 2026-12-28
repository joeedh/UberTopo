/* place.mate: attaches parts to instances, connector to connector
 * (docs/plans/2026-12-24-placement-record/frames.md, "Attaching a part"). */

#include "ubertopo/proc/nodes/place/placement.h"

namespace ubertopo::proc {

constexpr int kItems = 0, kParents = 1, kConnector = 2, kParentConnector = 3, kOffset = 4, kOffsets = 5;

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

static void place_mate(OpCall &call)
{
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
  RowMap gap_rows;
  if (call.given(kOffsets) && (!needs_type(call, kOffsets, CellType::Float) ||
                               !match_column(call, *in.items->ids(), kItems, kOffsets, false, gap_rows))) {
    return;
  }
  Vector<int, 1> parent_rows;
  if (!find_parents(call, in, parents, columns, parent_rows)) {
    return;
  }

  /* The half turn about x makes the z directions of the two connectors face each other. */
  Frame half_turn;
  half_turn.turn[0] = 0;
  half_turn.turn[1] = 1;
  const std::string_view own_name = view(call.input(kConnector).value().s);
  const std::string_view given_name = view(call.input(kParentConnector).value().s);
  const int count = in.size();
  CellsBuilder frames(CellType::Frame, count), own_names(CellType::String, count), gaps(CellType::Float, count);
  CellsBuilder names(CellType::String, count);
  for (int row = 0; row < count; row++) {
    const std::string_view name = given_name.empty() ? columns.connectors->text(row) : given_name;
    const Connector *own = needs_connector(call, in, row, own_name, kItems);
    if (!own) {
      return;
    }
    const Connector *there = needs_parent_connector(call, in, row, parents, parent_rows[row], name);
    if (!there) {
      return;
    }
    const double gap = call.given(kOffsets) ? call.object<ColumnValues>(kOffsets).cells().number(gap_rows[row]) :
                                              call.number(kOffset);
    /* Each connector moves with the size of its part. The gap stays in metres, so it comes afterwards. */
    const int parent = parent_rows[row];
    const Frame from_parent = with_gap(parents.own_connector(parent, *there), gap);
    const Frame target = parents.frame_on(parent, compose(from_parent, half_turn));
    const Frame from_part = in.own_connector(row, *own);
    const Frame back = inverse(in.is_mirrored(row) ? mirror_image(from_part) : from_part);
    if (!add_new_frame(call, frames, in, row, compose(target, back), kItems)) {
      return;
    }
    own_names.add_text(own_name);
    names.add_text(name);
    gaps.add_float(gap);
  }

  Collection out = *in.items;
  out.set(kAttachedToColumn, CellsPtr(columns.refs));
  const struct {
    const char *name;
    CellsBuilder &cells;
  } made[] = {{kFrameColumn, frames},
              {kAttachedConnectorColumn, names},
              {kMateConnectorColumn, own_names},
              {kMateOffsetColumn, gaps}};
  for (const auto &column : made) {
    string why;
    CellsPtr cells = column.cells.finish(why);
    if (!cells) {
      return call.fail(op_says(call) + why, kItems);
    }
    out.set(column.name, std::move(cells));
  }
  out.remove(kConnectorOfColumn);
  out.remove(kConnectorColumn);
  call.give(0, make_object(std::move(out)));
}

bool add_place_mate(OpTable &table, string &why)
{
  TypeDef type;
  type.name = kMateType;
  type.kind = TypeKind::Enum;
  type.items = Vector<string>{"fastened"};
  const TypeId mate = table.add_type(std::move(type), why);
  if (mate < 0) {
    return false;
  }
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  const auto in = [](const char *name, TypeId input, bool optional = false) {
    return InputDef{name, input, optional, Value()};
  };
  return add_place_op(table, "place.mate",
                      {in("items", coll), in("parents", coll), in("connector", kString),
                       in("parent_connector", kString), in("offset", kFloat), in("offsets", column, true)},
                      place_mate, why, {ParamDef{"type", mate, true, Value()}});
}

} // namespace ubertopo::proc
