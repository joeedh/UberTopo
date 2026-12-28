/* prune.spacing: leaves out rows until no two are too close. The strongest rows come first.
 *
 * Exact: comparisons, whole numbers, and + - * / in one order (spacing.h). */

#include "ubertopo/proc/nodes/scatter/scatter_ops.h"

#include "ubertopo/proc/nodes/columns/collection_ops.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/proc/nodes/scatter/number_order.h"
#include "ubertopo/proc/nodes/scatter/spacing.h"
#include "ubertopo/proc/value/sort_ids.h"

#include "litestl/util/rng.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc {

constexpr int kItems = 0, kRadius = 1, kRadii = 2, kPriority = 3, kSeed = 4;

/* A step takes about 5 ns, and a row usually has about 10 of them. So the op gives up after 5 s, or later if there are
 * more than a million rows. */
constexpr int64_t kMostSteps = 1'000'000'000, kStepsPerRow = 1000;

/* The rows, the strongest first. False if the call has failed. */
static bool rank_rows(OpCall &call, const Collection &items, Vector<int, 1> &out)
{
  const Cells *given = nullptr;
  RowMap map;
  if (call.given(kPriority)) {
    if (!needs_numbers(call, kPriority) || !match_column(call, *items.ids(), kItems, kPriority, false, map)) {
      return false;
    }
    given = &call.object<ColumnValues>(kPriority).cells();
  }
  struct Entry {
    Hash128 draw_key;
    int row;
  };
  const IdArray &ids = *items.ids(), &draw_keys = *items.draw_keys();
  const int count = items.size();
  Vector<Entry, 1> entries;
  entries.reserve_exact(size_t(count));
  for (int row = 0; row < count; row++) {
    entries.append(Entry{draw_keys[row], row});
  }
  sort_by_id(entries, &Entry::draw_key);
  Entry *all = entries.data();
  for (int from = 0, to = 0; from < count; from = to) {
    while (to < count && all[to].draw_key == all[from].draw_key) {
      to++;
    }
    if (to - from > 1) {
      std::sort(all + from, all + to, [&](const Entry &a, const Entry &b) { return ids[a.row] < ids[b.row]; });
    }
  }
  /* Equal priorities stay in that order. */
  const litestl::rng::Stream stream(ident::derive(ident::tag::ProcDraw, "spacing", call.input(kSeed).value().i));
  const Vector<int, 1> order = order_by_number(count, [&](int i) {
    return given ? -given->as_float(map[all[i].row]) :
                   -stream.uniform(litestl::rng::Stream::element_of(all[i].draw_key));
  });
  out.reserve_exact(size_t(count));
  for (const int i : order) {
    out.append(all[i].row);
  }
  return true;
}

/* By row. False if the call has failed. */
static bool read_radii(OpCall &call, const Collection &items, Vector<double, 1> &out)
{
  const int count = items.size();
  out.reserve_exact(size_t(count));
  if (!call.given(kRadii)) {
    const double radius = call.number(kRadius);
    if (!(radius >= 0 && std::isfinite(radius))) {
      call.fail(op_says(call) + "radius has to be 0 or more", kRadius);
      return false;
    }
    for (int row = 0; row < count; row++) {
      out.append(radius);
    }
    return true;
  }
  RowMap map;
  if (!needs_numbers(call, kRadii) || !match_column(call, *items.ids(), kItems, kRadii, false, map)) {
    return false;
  }
  const Cells &radii = call.object<ColumnValues>(kRadii).cells();
  for (int row = 0; row < count; row++) {
    const double radius = radii.as_float(map[row]);
    if (radius < 0) {
      string what("has the negative radius ");
      append_float(what, radius);
      fail_row(call, *items.ids(), row, view(what), kRadii);
      return false;
    }
    out.append(radius);
  }
  return true;
}

static void prune_spacing(OpCall &call)
{
  const Collection &items = call.object<Collection>(kItems);
  const Cells *frames = typed_column(call, kItems, kFrameColumn, CellType::Frame);
  Vector<double, 1> radii;
  Vector<int, 1> ranked;
  if (!frames || !read_radii(call, items, radii) || !rank_rows(call, items, ranked)) {
    return;
  }
  const int count = items.size();
  Vector<Circle, 1> circles;
  circles.reserve_exact(size_t(count));
  for (const int row : ranked) {
    circles.append(Circle{frames->number(row, 0), frames->number(row, 1), radii[row]});
  }
  Vector<uint8_t, 1> stays;
  if (!keep_spaced(std::span(circles.data(), circles.size()), std::max(kMostSteps, kStepsPerRow * count), stays)) {
    return call.fail(op_says(call) + "these rows take too many steps to compare: too many small circles lie round "
                                     "large ones that come later. Use fewer rows, radii that differ less, or a priority "
                                     "that puts large radii first",
                     call.given(kRadii) ? kRadii : kItems);
  }
  Vector<uint8_t, 1> by_row;
  by_row.reserve_exact(size_t(count));
  by_row.resize(size_t(count));
  for (int i = 0; i < count; i++) {
    by_row[ranked[i]] = stays[i];
  }
  Vector<int, 1> sides[2];
  for (int row = 0; row < count; row++) {
    sides[by_row[row] ? 0 : 1].append(row);
  }
  for (int side = 0; side < 2; side++) {
    call.give(side, make_object(items.some_rows(sides[side])));
  }
}

bool add_prune_spacing(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), column = table.find_type(kColumnType);
  if (coll == kNoType || column == kNoType) {
    why = "prune.spacing needs the types coll and column in the table first";
    return false;
  }
  Value one;
  one.type = kFloat;
  one.f[0] = 1;
  OpDef op;
  op.name = "prune.spacing";
  op.inputs = Vector<InputDef>{InputDef{"items", coll, false, Value()}, InputDef{"radius", kFloat, false, one},
                               InputDef{"radii", column, true, Value()}, InputDef{"priority", column, true, Value()},
                               InputDef{"seed", kInt, false, Value()}};
  op.outputs = Vector<OutputDef>{OutputDef{"match", coll}, OutputDef{"rest", coll}};
  op.fn = prune_spacing;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
