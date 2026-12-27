#include "ubertopo/proc/nodes/place/layout.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::proc {

/* Inputs. */
constexpr int kWalls = 0, kSpacing = 1, kMargin = 2, kWidth = 3, kHeight = 4, kSill = 5;

/* What may be missing of the last bay, so that rounding doesn't cost a wall that bay: 0.5 mm, but no more than a
 * hundredth of a bay. The corners of a shape are on a grid of 0.12 mm, so the walls of a turned building are up to
 * 0.17 mm shorter or longer than the outline says. */
constexpr double kShortage = 0.0005, kShortagePart = 0.01;

/* Whether the number is above 0, or at least 0. If not, the call fails. */
static bool check_size(OpCall &call, int input, bool may_be_zero)
{
  const double v = call.number(input);
  if (v > 0 || (may_be_zero && v == 0)) {
    return true;
  }
  string message = op_says(call);
  append(message, view(call.op().inputs[input].name));
  append(message, " is ");
  append_float(message, v);
  append(message, may_be_zero ? ", but can't be negative" : ", but has to be above 0");
  call.fail(std::move(message), input);
  return false;
}

/* The order of the operations is part of the result. It is that of the facade graph's group, from which the numbers
 * have to be the same (tests/data/proc/facade.graph.txt). */
static void layout_grid(OpCall &call)
{
  for (const int input : {kSpacing, kMargin, kWidth, kHeight, kSill}) {
    if (!check_size(call, input, input == kMargin || input == kSill)) {
      return;
    }
  }
  const double spacing = call.number(kSpacing), margin = call.number(kMargin), width = call.number(kWidth);
  const double height = call.number(kHeight), sill = call.number(kSill);
  if (width > spacing) {
    return call.fail(op_says(call) + "the openings are wider than the spacing, so they would overlap", kWidth);
  }
  const Collection &walls = call.object<Collection>(kWalls);
  const Cells *lengths = number_column(call, kWalls, "length");
  const Cells *heights = lengths ? number_column(call, kWalls, "height") : nullptr;
  if (!heights) {
    return;
  }

  const double almost_a_bay = std::min(kShortage / spacing, kShortagePart);
  Vector<int64_t, 1> bays;
  Vector<double, 1> rooms;
  int64_t rows = 0;
  for (int w = 0; w < walls.size(); w++) {
    const double room = lengths->as_float(w) + margin * -2;
    double count = 0;
    if (sill + height <= heights->as_float(w)) {
      count = std::floor(std::max(room / spacing + almost_a_bay, 0.0));
    }
    /* more than any limit on rows, also if the division gave infinity */
    bays.append(count < 0x1p40 ? int64_t(count) : int64_t(1) << 40);
    rooms.append(room);
    rows = std::min(rows + bays.last(), int64_t(1) << 40);
  }
  if (!check_row_count(call, rows)) {
    return;
  }

  Rows made{int(rows)};
  CellsBuilder wall(CellType::Ref, int(rows)), number(CellType::Int, int(rows));
  CellsBuilder at_x(CellType::Float, int(rows)), at_y(CellType::Float, int(rows));
  CellsBuilder widths(CellType::Float, int(rows)), opening_heights(CellType::Float, int(rows));
  for (int w = 0; w < walls.size(); w++) {
    const PersistentId id = (*walls.ids())[w];
    const Hash128 key = (*walls.draw_keys())[w];
    for (int64_t bay = 0; bay < bays[w]; bay++) {
      made.add(call.make_id(id, bay), ident::derive(ident::tag::ProcDraw, "bay", key, bay));
      wall.add_ref(id);
      number.add_int(bay);
      at_x.add_float((double(bay) + 0.5) * (rooms[w] / double(bays[w])) + margin);
      at_y.add_float(sill);
      widths.add_float(width);
      opening_heights.add_float(height);
    }
  }
  string why;
  Collection out(std::move(made));
  out.set("wall", wall.finish(why));
  out.set("number", number.finish(why));
  out.set("x", at_x.finish(why));
  out.set("y", at_y.finish(why));
  out.set("width", widths.finish(why));
  out.set("height", opening_heights.finish(why));
  call.give(0, make_object(std::move(out)));
}

bool add_layout_grid(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType);
  if (coll == kNoType) {
    why = "layout.grid needs the type coll in the table first";
    return false;
  }
  /* what a new node has: windows of an ordinary storey */
  const auto metres = [](const char *name, double v) {
    Value value;
    value.type = kFloat;
    value.f[0] = v;
    return InputDef{name, kFloat, false, value};
  };
  OpDef op;
  op.name = "layout.grid";
  op.inputs = Vector<InputDef>{InputDef{"walls", coll, false, Value()}, metres("spacing", 3), metres("margin", 0.5),
                               metres("width", 1.2), metres("height", 1.4), metres("sill", 0.9)};
  op.outputs.append(OutputDef{"openings", coll});
  op.fn = layout_grid;
  op.tier = OpTier::Exact;
  return table.add_op(std::move(op), why) >= 0;
}

} // namespace ubertopo::proc
