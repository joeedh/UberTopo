/* stand.measure and stand.layers.
 *
 * Exact: + - * / and square roots in one order. Sums go in the order of the rows' ids. */

#include "ubertopo/shape/scatter/stand_ops.h"

#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/proc/value/sort_ids.h"
#include "ubertopo/shape/scatter/plant_size.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* ---- What is known of each prototype ---- */

/* The body, or null. */
static const Body *body_in(const Prototype &prototype)
{
  const bool is_body = view(prototype.type_name()) == kBodyType;
  return is_body ? static_cast<const Body *>(prototype.content().object()) : nullptr;
}

/* Numbers that a call keeps for later runs, as a column without ids. */
static Datum kept_numbers(const OpTable &table, const Vector<double, 1> &numbers)
{
  CellsBuilder cells(CellType::Float, int(numbers.size()));
  for (const double v : numbers) {
    cells.add_float(v);
  }
  string why;
  ObjectPtr column = make_object(ColumnValues(make_ids({}), cells.finish(why)));
  return Datum(table, table.find_type(kColumnType), std::move(column), IdBook(), false);
}
static Vector<double, 1> numbers_of(const Datum &kept)
{
  const Cells &cells = static_cast<const ColumnValues &>(*kept.object()).cells();
  Vector<double, 1> out;
  for (int i = 0; i < cells.size(); i++) {
    out.append(cells.number(i));
  }
  return out;
}

/* The numbers of every prototype of @p items, by its place in the column. Each is measured once, and what @p measure
 * finds is kept for later runs. False if the call has failed. */
template <typename Measure>
static bool measure_prototypes(OpCall &call, const Placements &items, int input, int crown_input, const char *kind,
                               Measure measure, Vector<Vector<double, 1>, 1> &out)
{
  if (!items.prototypes) {
    return true;
  }
  const std::string_view crown = view(call.input(crown_input).value().s);
  for (const ObjectPtr &object : items.prototypes->prototypes()) {
    const Prototype &prototype = as_prototype(*object);
    const Hash128 key = Hasher128(ident::tag::ProcColumn).h128(prototype.hash()).str(crown).finish();
    const Datum kept = call.find_kept(kind, key);
    if (!kept.is_none()) {
      out.append(numbers_of(kept));
      continue;
    }
    const Body *body = body_in(prototype);
    string why;
    if (!body) {
      why = "is a ";
      append(why, view(prototype.type_name()));
      append(why, " and not a body");
    }
    Vector<double, 1> numbers;
    if (!body || !measure(*body, crown, numbers, why)) {
      int row = 0;
      while (items.prototypes->place(row) != int(out.size())) {
        row++;
      }
      fail_placement(call, items, row, view(string("its prototype ") + why), input);
      return false;
    }
    call.keep(kind, key, kept_numbers(call.table(), numbers));
    out.append(std::move(numbers));
  }
  return true;
}

/* ---- stand.measure ---- */

static void stand_measure(OpCall &call)
{
  constexpr int kItems = 0, kCrown = 1;
  const Placements items = read_placements(call, kItems, PlacementRows::Instances);
  Vector<Vector<double, 1>, 1> sizes;
  const auto measure = [](const Body &body, std::string_view crown, Vector<double, 1> &out, string &why) {
    PlantSize size;
    if (!measure_plant(body, crown, size, why)) {
      return false;
    }
    out = Vector<double, 1>{size.height, size.crown_base, size.crown_radius};
    return true;
  };
  if (!items || !measure_prototypes(call, items, kItems, kCrown, "size", measure, sizes)) {
    return;
  }
  Collection out = *items.items;
  const char *const names[] = {"height", "crown_base", "crown_radius"};
  for (int i = 0; i < 3; i++) {
    CellsBuilder values(CellType::Float, items.size());
    for (int row = 0; row < items.size(); row++) {
      values.add_float(sizes[items.prototypes->place(row)][i] * items.scale(row));
    }
    string why; /* the numbers are finite, as bodies and sizes have limits */
    out.set(names[i], values.finish(why));
  }
  call.give(0, make_object(std::move(out)));
}

/* ---- stand.layers ---- */

namespace {

constexpr int kItems = 0, kArea = 1, kLayer = 2, kLeafDensity = 3, kLeafDensities = 4, kCrown = 5;

struct Layer {
  /* in m^3 and m^2 */
  double crown = 0, leaves = 0;
};

} // namespace

/* False if the call has failed. */
static bool needs_above_zero(OpCall &call, int input, const char *name)
{
  const double v = call.number(input);
  if (v > 0 && std::isfinite(v)) {
    return true;
  }
  call.fail(op_says(call) + name + " has to be greater than 0", input);
  return false;
}

/* The leaf area in a m^3 of crown, by row. False if the call has failed. */
static bool read_densities(OpCall &call, const Placements &items, Vector<double, 1> &out)
{
  out.reserve_exact(size_t(items.size()));
  if (!call.given(kLeafDensities)) {
    const double density = call.number(kLeafDensity);
    if (!(density >= 0 && std::isfinite(density))) {
      call.fail(op_says(call) + "leaf_density has to be 0 or more", kLeafDensity);
      return false;
    }
    for (int row = 0; row < items.size(); row++) {
      out.append(density);
    }
    return true;
  }
  RowMap map;
  const IdArray &ids = *items.items->ids();
  if (!needs_numbers(call, kLeafDensities) || !match_column(call, ids, kItems, kLeafDensities, false, map)) {
    return false;
  }
  const Cells &densities = call.object<ColumnValues>(kLeafDensities).cells();
  for (int row = 0; row < items.size(); row++) {
    const double density = densities.as_float(map[row]);
    if (density < 0) {
      string what("has the negative leaf density ");
      append_float(what, density);
      fail_row(call, ids, row, view(what), kLeafDensities);
      return false;
    }
    out.append(density);
  }
  return true;
}

/* How many layers reach up to @p top, or -1 if they are too many. A plant that ends at a border needs no layer above. */
static int layer_count(double top, double layer)
{
  if (top <= 0) {
    return 0;
  }
  if (top / layer > kMaxLayers + 1) {
    return -1;
  }
  int count = std::max(1, int(std::ceil(top / layer)));
  while (count > 1 && (count - 1) * layer >= top) {
    count--;
  }
  while (count * layer < top) {
    count++;
  }
  return count <= kMaxLayers ? count : -1;
}

/* Adds what a plant of the size @p scale has in each layer. */
static void add_plant(const CrownVolume &crown, double scale, double density, double layer, Vector<Layer, 1> &out)
{
  if (!crown.has_crown()) {
    return;
  }
  const double top = crown.top() * scale, cubed = scale * scale * scale;
  /* one lower than the division says, which may have rounded up */
  int at = int(std::max(0.0, std::floor(crown.base() * scale / layer) - 1));
  int piece = 0;
  double below = crown.below(at * layer / scale, piece);
  for (; at < int(out.size()) && at * layer < top; at++) {
    const double border = (at + 1) * layer;
    const double next = border >= top ? crown.volume() : crown.below(border / scale, piece);
    const double volume = std::max(0.0, next - below) * cubed;
    out[at].crown += volume;
    out[at].leaves += volume * density;
    below = next;
  }
}

static void stand_layers(OpCall &call)
{
  const Placements items = read_placements(call, kItems, PlacementRows::Instances);
  Vector<double, 1> densities;
  Vector<Vector<double, 1>, 1> numbers;
  const auto measure = [](const Body &body, std::string_view crown, Vector<double, 1> &out, string &why) {
    CrownVolume volume;
    if (!CrownVolume::measure(body, crown, volume, why)) {
      return false;
    }
    out = volume.numbers();
    return true;
  };
  if (!items || !needs_above_zero(call, kArea, "area") || !needs_above_zero(call, kLayer, "layer") ||
      !read_densities(call, items, densities) ||
      !measure_prototypes(call, items, kItems, kCrown, "crown", measure, numbers))
  {
    return;
  }
  Vector<CrownVolume, 1> crowns;
  for (const Vector<double, 1> &n : numbers) {
    crowns.append(CrownVolume::from_numbers(n));
  }
  const double area = call.number(kArea), layer = call.number(kLayer);

  struct Row {
    PersistentId id;
    int row;
  };
  Vector<Row, 1> rows;
  rows.reserve_exact(size_t(items.size()));
  double top = 0;
  for (int row = 0; row < items.size(); row++) {
    rows.append(Row{items.id(row), row});
    top = std::max(top, crowns[items.prototypes->place(row)].height() * items.scale(row));
  }
  sort_by_id(rows, &Row::id);
  const int count = layer_count(top, layer);
  if (count < 0) {
    string message = op_says(call) + "the highest plant has ";
    append_float(message, top);
    append(message, " m, which needs more than ");
    append_int(message, kMaxLayers);
    append(message, " layers of ");
    append_float(message, layer);
    append(message, " m");
    return call.fail(std::move(message), kLayer);
  }
  Vector<Layer, 1> layers;
  layers.resize(size_t(count));
  for (const Row &r : rows) {
    add_plant(crowns[items.prototypes->place(r.row)], items.scale(r.row), densities[r.row], layer, layers);
  }

  Rows made(count);
  CellsBuilder from(CellType::Float, count), to(CellType::Float, count);
  CellsBuilder crown(CellType::Float, count), leaves(CellType::Float, count);
  const double air = area * layer;
  for (int i = 0; i < count; i++) {
    made.add(call.make_id(int64_t(i)), ident::derive(ident::tag::ProcDraw, "layer", int64_t(i)));
    from.add_float(i * layer);
    to.add_float((i + 1) * layer);
    crown.add_float(layers[i].crown / air);
    leaves.add_float(layers[i].leaves / air);
  }
  Collection out(std::move(made));
  struct Result {
    const char *name;
    CellsBuilder *cells;
  };
  for (const Result &r : {Result{"from", &from}, Result{"to", &to}, Result{"crown", &crown},
                          Result{"leaf_area_density", &leaves}})
  {
    string why;
    CellsPtr cells = r.cells->finish(why);
    if (!cells) {
      return call.fail(op_says(call) + "the column " + r.name + " would have a number that is too large");
    }
    out.set(r.name, std::move(cells));
  }
  call.give(0, make_object(std::move(out)));
}

/* ---- The table ---- */

bool add_stand_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  if (coll == kNoType || column == kNoType || table.find_type(kBodyType) == kNoType) {
    why = "the ops for stands need the types coll, column and body in the table first";
    return false;
  }
  Value crown, one;
  crown.type = kString;
  crown.s = "crown";
  one.type = kFloat;
  one.f[0] = 1;
  const auto add = [&](const char *name, Vector<InputDef> inputs, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs.append(OutputDef{"items", coll});
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  return add("stand.measure", {InputDef{"items", coll, false, Value()}, InputDef{"crown", kString, false, crown}},
             stand_measure) &&
         add("stand.layers",
             {InputDef{"items", coll, false, Value()}, InputDef{"area", kFloat, false, Value()},
              InputDef{"layer", kFloat, false, one}, InputDef{"leaf_density", kFloat, false, Value()},
              InputDef{"leaf_densities", column, true, Value()}, InputDef{"crown", kString, false, crown}},
             stand_layers);
}

} // namespace ubertopo::shape
