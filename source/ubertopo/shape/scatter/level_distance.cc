#include "ubertopo/shape/scatter/level_distance.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/placement.h"
#include "ubertopo/proc/nodes/scatter/number_order.h"
#include "ubertopo/shape/path/measured.h"
#include "ubertopo/shape/scatter/area_rows.h"
#include "ubertopo/shape/scatter/nearest_line.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

using namespace proc;

bool take_points(OpCall &call, int input, Vector<LevelPoint, 1> &out)
{
  const Cells *frames = typed_column(call, input, kFrameColumn, CellType::Frame);
  if (!frames) {
    return false;
  }
  out.reserve_exact(size_t(frames->size()));
  for (int row = 0; row < frames->size(); row++) {
    out.append(LevelPoint{frames->number(row, 0), frames->number(row, 1)});
  }
  return true;
}

/* ---- In an area ---- */

Vector<uint8_t, 1> points_in_area(const Vector<LevelPoint, 1> &points, const Vector<LevelLine> &sides)
{
  Vector<uint8_t, 1> out;
  out.reserve_exact(points.size());
  out.resize(points.size());
  if (sides.size() == 0 || points.size() == 0) {
    return out;
  }
  double low[2] = {INFINITY, INFINITY}, high[2] = {-INFINITY, -INFINITY};
  for (const LevelLine &side : sides) {
    for (const LevelPoint &p : {side.a, side.b}) {
      low[0] = std::min(low[0], p.x);
      low[1] = std::min(low[1], p.y);
      high[0] = std::max(high[0], p.x);
      high[1] = std::max(high[1], p.y);
    }
  }
  /* About as many rows of cells as cells in a row, and about one point for each cell. With a power of 2 a place divided
   * by the spacing is exact, as is the corner of a cell. The least one keeps the numbers of the cells below 2^46. */
  constexpr double kMostRows = 4096;
  const double rows = std::clamp(std::sqrt(double(points.size())), 1.0, kMostRows);
  double spacing = 0x1p-20;
  while (spacing * rows < std::max(high[0] - low[0], high[1] - low[1])) {
    spacing *= 2;
  }
  const double from[2] = {std::floor(low[0] / spacing), std::floor(low[1] / spacing)};

  Vector<int, 1> inside_box;
  for (int i = 0; i < int(points.size()); i++) {
    const LevelPoint &p = points[i];
    if (p.x >= low[0] && p.x <= high[0] && p.y >= low[1] && p.y <= high[1]) {
      inside_box.append(i);
    }
  }
  const auto cell = [&](int place, int axis) {
    const LevelPoint &p = points[inside_box[place]];
    return std::floor((axis == 0 ? p.x : p.y) / spacing);
  };
  const Vector<int, 1> order = order_by_number(int(inside_box.size()), [&](int place) {
    return (cell(place, 1) - from[1]) * (4 * kMostRows) + (cell(place, 0) - from[0]);
  });

  AreaRows area(sides, spacing);
  double row = NAN, column = NAN;
  AreaRows::Cell known = AreaRows::Cell::Outside;
  for (const int place : order) {
    const double j = cell(place, 1), i = cell(place, 0);
    if (j != row) {
      row = j;
      column = NAN;
      area.start_row(int64_t(j));
    }
    if (i != column) {
      column = i;
      known = area.start_cell(int64_t(i));
    }
    const int point = inside_box[place];
    out[point] = known == AreaRows::Cell::Inside ||
                 (known == AreaRows::Cell::Unsure && area.has_point(points[point].x, points[point].y));
  }
  return out;
}

/* ---- Lines ---- */

/* A place on a bend goes over a chord of the length h by at most h^2 / 8 times the largest curvature there, which is that
 * of the arc. A small gap at the end of a bend is spread evenly along it, which adds no curvature. */
static int64_t pieces_of(const Bend &bend)
{
  return std::max(int64_t(std::ceil(bend.length() / std::sqrt(8 * kBendTolerance * bend.radius))), int64_t(1));
}

bool add_lines(const Path &path, Vector<LevelLine> &out)
{
  int64_t count = int64_t(out.size());
  for (int run = 0; run < path.runs(); run++) {
    const Bend bend = path.bend(run);
    count += bend ? pieces_of(bend) : 1;
    if (count > kMaxLevelLines) {
      return false;
    }
  }
  out.reserve_exact(size_t(count));
  for (int run = 0; run < path.runs(); run++) {
    const int to = path.end(run);
    const LevelPoint end = {path.x(to), path.y(to)};
    LevelPoint from = {path.x(run), path.y(run)};
    if (const Bend bend = path.bend(run)) {
      const BendCurve curve(bend, from.x, from.y, end.x, end.y);
      const int64_t pieces = pieces_of(bend);
      for (int64_t i = 1; i < pieces; i++) {
        double at[2];
        Direction direction;
        curve.at(double(i) / double(pieces), at, direction);
        out.append(LevelLine{from, {at[0], at[1]}});
        from = {at[0], at[1]};
      }
    }
    out.append(LevelLine{from, end});
  }
  return true;
}

/* ---- Distances ---- */

Vector<double, 1> level_distances(const Vector<LevelPoint, 1> &points, const Vector<LevelLine> &lines,
                                  const Vector<LevelLine> &area, double farthest)
{
  const double beyond = std::nextafter(farthest, INFINITY);
  /* a little more, so that rounding can't take a point out that is just within the limit */
  const double most = farthest * farthest * (1 + 0x1p-40);
  const Vector<uint8_t, 1> inside = points_in_area(points, area);
  const NearestLine nearest(lines);
  Vector<double, 1> out;
  out.reserve_exact(points.size());
  for (int i = 0; i < int(points.size()); i++) {
    const double d = inside[i] ? 0 : std::sqrt(nearest.square(points[i], most));
    out.append(d <= farthest ? d : beyond);
  }
  return out;
}

bool check_farthest(OpCall &call, int input)
{
  const double v = call.number(input);
  if (v >= kLeastFarthest && v <= kMostFarthest) {
    return true;
  }
  static_assert(kLeastFarthest == 0.000001 && kMostFarthest == 268435456);
  string message = op_says(call) + "farthest is ";
  append_float(message, v);
  append(message, " m, and only 0.000001 to 268435456 m are possible");
  call.fail(std::move(message), input);
  return false;
}

void give_distances(OpCall &call, int output, int points, const Vector<double, 1> &distances)
{
  CellsBuilder values(CellType::Float, int(distances.size()));
  for (const double d : distances) {
    values.add_float(d);
  }
  string why;
  give_column(call, output, call.object<Collection>(points).ids(), values.finish(why));
}

} // namespace ubertopo::shape
