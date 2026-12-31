/* find_crossing() and the op ground.follow. */

#include "ubertopo/gen/terrain/follow.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::terrain {

using namespace proc;
using shape::HeightRow;
using shape::Measured;

/* ---- Where a path crosses the tile ---- */

/* A path that is less than this off the edge, in metres, is on it. The place of a point on a bend is known to about
 * 0.4 mm. */
constexpr double kOnEdge = 0x1p-7;
/* The longest that a path can be on the edge where it crosses, in metres. The angle is about one degree then. */
constexpr double kMostOnEdge = 1;

HalfTile half_tile(const Terrain &terrain)
{
  return {terrain.cell_columns() * terrain.spacing() / 2, terrain.cell_rows() * terrain.spacing() / 2};
}

HalfTile half_tile_steps(const Terrain &terrain)
{
  const HalfTile half = half_tile(terrain);
  return {std::trunc(half.x * kSteps), std::trunc(half.y * kSteps)};
}

void append_metres(string &out, double v)
{
  append_float(out, std::floor(v * 100 + 0.5) / 100);
  append(out, " m");
}

/* The one part of the path that is inside of @p half. @p ends_inside: the path may begin or end there. @p area is what
 * messages call the inside. */
static bool find_part(const HalfTile &half, const Measured &along, bool ends_inside, const char *area, Crossing &out,
                      string &why)
{
  /* How far inside the edge the path is, or outside if negative. Along the path it changes by at most 1 m for each metre,
   * so a step of its size can't miss an edge. */
  const auto depth = [&](double distance) {
    const Frame at = along.at_distance(distance);
    return std::min(half.x - std::fabs(at.at[0]), half.y - std::fabs(at.at[1]));
  };
  const auto refuse_end = [&](const char *what, double at) {
    why = "the curve ";
    append(why, what);
    append(why, " inside ");
    append(why, area);
    append(why, ", ");
    append_metres(why, at);
    append(why, " from its edge, but has to do that on the edge or beyond it");
    return false;
  };
  const double length = along.length();
  const double first = depth(0), end = depth(length);
  if (first > kOnEdge && !ends_inside) {
    return refuse_end("begins", first);
  }
  if (end > kOnEdge && !ends_inside) {
    return refuse_end("ends", end);
  }
  /* a path that begins inside enters at its start */
  bool inside = first > kOnEdge;
  int crossed = inside ? 1 : 0;
  double places[2] = {0, 0};
  /* where the path was last clearly on the side where it is now, and since when it has been on the edge, or -1 */
  double last = 0, on_edge = -1;
  const auto cross = [&](double to) {
    if (on_edge >= 0 && to - on_edge > kMostOnEdge) {
      why = "the curve runs along the edge of ";
      append(why, area);
      append(why, " from the distance ");
      append_metres(why, on_edge);
      append(why, " to ");
      append_metres(why, to);
      append(why, ", but has to cross it");
      return false;
    }
    /* the last place that is outside, or the first one that is again */
    double from = last;
    for (int i = 0; i < 64; i++) {
      const double middle = from + (to - from) / 2;
      ((depth(middle) > 0) == inside ? from : to) = middle;
    }
    const double place = inside ? to : from;
    if (crossed == 2) {
      why = "the curve enters ";
      append(why, area);
      append(why, " more than once, at the distances ");
      append_metres(why, places[0]);
      append(why, " and ");
      append_metres(why, place);
      return false;
    }
    places[crossed++] = place;
    inside = !inside;
    return true;
  };
  for (double s = 0; s < length;) {
    const double d = depth(s);
    if (std::fabs(d) < kOnEdge) {
      on_edge = on_edge < 0 ? s : on_edge;
    }
    else {
      if ((d > 0) != inside && !cross(s)) {
        return false;
      }
      last = s;
      on_edge = -1;
    }
    s += std::max(std::fabs(d), kOnEdge);
  }
  if (inside && end > kOnEdge) {
    places[1] = length;
  }
  else if (inside && !cross(length)) {
    return false;
  }
  if (crossed == 0) {
    why = "the curve never enters ";
    append(why, area);
    return false;
  }
  out = {places[0], places[1]};
  return true;
}

bool find_crossing(const Terrain &terrain, const Measured &along, Crossing &out, string &why)
{
  if (along.path.closed()) {
    why = "the curve is closed, but has to begin and to end outside the tile";
    return false;
  }
  return find_part(half_tile(terrain), along, false, "the tile", out, why);
}

bool find_stretch(const Terrain &terrain, const Measured &along, Crossing &out, string &why)
{
  if (along.path.closed()) {
    why = "the curve is closed, but a river needs a start and an end";
    return false;
  }
  const curves::Heightfield &field = terrain.field();
  return find_part({-field.x0 / kSteps, -field.y0 / kSteps}, along, true, "the samples of the terrain", out, why);
}

/* ---- ground.follow ---- */

/* In metres. The surface between two samples has no detail that closer heights would show. */
constexpr double kLeastGap = 1;

void ground_follow(OpCall &call)
{
  constexpr int kTerrain = 0, kCurve = 1, kSpacing = 2, kAbove = 3;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const shape::Path &path = call.object<shape::Path>(kCurve);
  const double spacing = call.number(kSpacing), above = call.number(kAbove);
  if (!(spacing >= kLeastGap)) {
    string message = op_says(call) + "the spacing is ";
    append_float(message, spacing);
    append(message, " m, but has to be at least 1 m");
    return call.fail(std::move(message), kSpacing);
  }
  const Measured along(path);
  Crossing crossing;
  string why;
  if (!find_crossing(terrain, along, crossing, why)) {
    return call.fail(op_says(call) + why, kCurve);
  }
  /* rows less than 1 cm from an end of the path are at that end */
  const double length = along.length();
  const double enter = crossing.enter < shape::kLeastLength ? 0 : crossing.enter;
  const double leave = length - crossing.leave < shape::kLeastLength ? length : crossing.leave;
  if (!(leave - enter >= kLeastGap)) {
    string message = op_says(call) + "the curve is in the tile for only ";
    append_metres(message, leave - enter);
    append(message, ", but has to cross at least 1 m of it");
    return call.fail(std::move(message), kCurve);
  }
  const double wanted = std::ceil((leave - enter) / spacing);
  if (!check_row_count(call, int64_t(std::min(wanted, 0x1p40)) + 3)) {
    return;
  }
  const curves::HeightfieldView ground(&terrain.field());
  const auto height = [&](double distance) {
    const Frame at = along.at_distance(distance);
    return ground.height(at.at[0] * kSteps, at.at[1] * kSteps) / kSteps;
  };
  const int gaps = std::max(int(wanted), 1);
  const double gap = (leave - enter) / gaps;
  const auto row_at = [&](double at) {
    const double from = std::max(at - gap / 2, enter), to = std::min(at + gap / 2, leave);
    return HeightRow{at, height(at) + above, (height(to) - height(from)) / (to - from)};
  };
  Vector<HeightRow> rows;
  /* outside the tile the grade stays that of the edge */
  if (enter > 0) {
    const HeightRow first = row_at(enter);
    rows.append({0, first.height - first.grade * enter, first.grade});
  }
  for (int i = 0; i <= gaps; i++) {
    rows.append(row_at(i == gaps ? leave : enter + gap * i));
  }
  if (leave < length) {
    const HeightRow last = rows.last();
    rows.append({length, last.height + last.grade * (length - leave), last.grade});
  }
  shape::HeightLine line(rows);
  const shape::Steepest most = shape::steepest(line);
  if (most.grade > shape::kMostGrade) {
    return call.fail(op_says(call) + "the ground is too steep to follow: " + shape::grade_text(most), kCurve);
  }
  ObjectPtr made = shape::make_path(shape::waypoints_of(path), false, why, std::move(line));
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::terrain
