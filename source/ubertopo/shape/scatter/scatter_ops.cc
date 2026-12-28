/* sample.lattice and profile.area. */

#include "ubertopo/shape/scatter/scatter_ops.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/shape/profile/profile.h"
#include "ubertopo/shape/scatter/area_rows.h"

#include "litestl/util/rng.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

/* ---- sample.lattice ---- */

namespace {

struct LatticePoint {
  int64_t cell[2];
  Hash128 draw_key;
  double at[2];
};

/* The cells of the grid that an area can have points in, both ends included. */
struct CellRange {
  int64_t from[2], to[2];
};

} // namespace

static CellRange cells_of(const Profile &area, double spacing)
{
  double low[2] = {area.x(0), area.y(0)}, high[2] = {area.x(0), area.y(0)};
  for (int i = 1; i < area.size(); i++) {
    const double at[2] = {area.x(i), area.y(i)};
    for (int c = 0; c < 2; c++) {
      low[c] = std::min(low[c], at[c]);
      high[c] = std::max(high[c], at[c]);
    }
  }
  CellRange out;
  for (int c = 0; c < 2; c++) {
    out.from[c] = int64_t(std::floor(low[c] / spacing));
    out.to[c] = int64_t(std::floor(high[c] / spacing));
  }
  return out;
}

static LatticePoint point_in_cell(const litestl::rng::Stream &stream, int64_t i, int64_t j, double spacing)
{
  LatticePoint p{{i, j}, ident::derive(ident::tag::ProcDraw, "lattice", i, j, spacing), {}};
  const litestl::rng::Counter bits = stream.block(litestl::rng::Stream::element_of(p.draw_key), 0, 0);
  for (int c = 0; c < 2; c++) {
    /* 53 bits, as Stream::uniform() takes them */
    const uint64_t part = (uint64_t(bits[2 * c]) | uint64_t(bits[2 * c + 1]) << 32) >> 11;
    p.at[c] = (double(p.cell[c]) + double(part) * 0x1p-53) * spacing;
  }
  return p;
}

static void sample_lattice(OpCall &call)
{
  constexpr int kArea = 0, kSpacing = 1, kSeed = 2;
  const double spacing = call.number(kSpacing);
  if (!(spacing >= kLeastLattice && spacing <= kMaxCoordinate)) {
    static_assert(kLeastLattice == 0.1 && kMaxCoordinate == 67108864);
    return call.fail(op_says(call) + "spacing has to be from 0.1 to 67108864 m", kSpacing);
  }
  const Profile &area = call.object<Profile>(kArea);
  const CellRange cells = cells_of(area, spacing);
  /* at most 2^31 each way, so the product fits */
  const int64_t count = (cells.to[0] - cells.from[0] + 1) * (cells.to[1] - cells.from[1] + 1);
  if (count > kMaxLatticeCells) {
    string message = op_says(call) + "the box round the area has ";
    append_int(message, count);
    append(message, " cells, and at most ");
    append_int(message, kMaxLatticeCells);
    append(message, " are allowed: make spacing larger or the area smaller");
    return call.fail(std::move(message), kSpacing);
  }

  const litestl::rng::Stream stream(
      ident::derive(ident::tag::ProcDraw, "lattice", call.input(kSeed).value().i));
  AreaRows rows(area, spacing);
  Vector<LatticePoint> points;
  /* A cell more on each side: a point can be rounded onto the far side of its cell, and so onto the area's edge. */
  for (int64_t j = cells.from[1] - 1; j <= cells.to[1] + 1; j++) {
    rows.start_row(j);
    for (int64_t i = cells.from[0] - 1; i <= cells.to[0] + 1; i++) {
      const AreaRows::Cell known = rows.start_cell(i);
      if (known == AreaRows::Cell::Outside) {
        continue;
      }
      const LatticePoint p = point_in_cell(stream, i, j, spacing);
      if (known == AreaRows::Cell::Inside || rows.has_point(p.at[0], p.at[1])) {
        points.append(p);
      }
    }
  }
  if (!check_row_count(call, int64_t(points.size()))) {
    return;
  }

  Rows made(int(points.size()));
  CellsBuilder frames(CellType::Frame, int(points.size()));
  for (const LatticePoint &p : points) {
    made.add(call.make_id(p.cell[0], p.cell[1], spacing), p.draw_key);
    Frame frame;
    frame.at[0] = p.at[0];
    frame.at[1] = p.at[1];
    add_frame(frames, frame);
  }
  string why;
  Collection out(std::move(made));
  out.set(kFrameColumn, frames.finish(why));
  call.give(0, make_object(std::move(out)));
}

/* ---- profile.area ---- */

static void profile_area(OpCall &call)
{
  const Profile &p = call.object<Profile>(0);
  /* from the first corner, so an area far from the origin is as good as one near it */
  const double x = p.x(0), y = p.y(0);
  double twice = 0;
  for (int i = 0; i < p.size(); i++) {
    const int to = p.next(i);
    twice += (p.x(i) - x) * (p.y(to) - y) - (p.x(to) - x) * (p.y(i) - y);
  }
  call.give_number(0, twice / 2);
}

/* ---- The table ---- */

bool add_scatter_ops(OpTable &table, string &why)
{
  const TypeId coll = table.find_type(kCollType), profile = table.find_type(kProfileType);
  if (coll == kNoType || profile == kNoType) {
    why = "the ops on areas need the types coll and profile in the table first";
    return false;
  }
  const auto add = [&](const char *name, Vector<InputDef> inputs, OutputDef output, OpFn fn) {
    OpDef op;
    op.name = name;
    op.inputs = std::move(inputs);
    op.outputs.append(std::move(output));
    op.fn = fn;
    op.tier = OpTier::Exact;
    return table.add_op(std::move(op), why) >= 0;
  };
  return add("sample.lattice",
             {InputDef{"area", profile, false, Value()}, InputDef{"spacing", kFloat, false, Value()},
              InputDef{"seed", kInt, false, Value()}},
             OutputDef{"items", coll}, sample_lattice) &&
         add("profile.area", {InputDef{"profile", profile, false, Value()}}, OutputDef{"area", kFloat}, profile_area);
}

} // namespace ubertopo::shape
