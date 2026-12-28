/* The op ground.drape. */

#include "ubertopo/gen/terrain/follow.h"

#include "ubertopo/proc/nodes/columns/column_call.h"

#include <cmath>

namespace ubertopo::terrain {

using namespace proc;
using shape::Path;
using shape::Waypoint;

/* In metres. Closer points would show nothing more of the ground, and make a line of many points. */
constexpr double kLeastStep = 0.1;
/* A run that is longer than a number of steps by less than this part of one doesn't get another point for it. */
constexpr double kNoStepMore = 1e-6;

void ground_drape(OpCall &call)
{
  constexpr int kTerrain = 0, kCurve = 1, kStep = 2, kAbove = 3;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const Path &path = call.object<Path>(kCurve);
  const double step = call.number(kStep), above = call.number(kAbove);
  if (!(step >= kLeastStep)) {
    string message = op_says(call) + "the step is ";
    append_float(message, step);
    append(message, " m, but has to be at least 0.1 m");
    return call.fail(std::move(message), kStep);
  }
  const shape::Measured along(path);
  /* how many pieces each run becomes */
  Vector<double> pieces;
  double count = 0;
  for (int run = 0; run < path.runs(); run++) {
    if (path.bend(run)) {
      string message = op_says(call) + "the curve has a bend at ";
      append_excerpt(message, path.bend_key(run));
      append(message, ", but only a line of straight pieces can be laid on the ground. ground.follow takes bends");
      return call.fail(std::move(message), kCurve);
    }
    pieces.append(std::max(1.0, std::ceil(along.length(run) / step - kNoStepMore)));
    count += pieces.last();
  }
  if (!check_row_count(call, int64_t(std::min(count, 0x1p40)) + 1)) {
    return;
  }
  const HalfTile half = half_tile(terrain);
  const curves::HeightfieldView ground(&terrain.field());
  /* the height above the ground, or a failure */
  const auto put = [&](Waypoint &p) {
    if (!(std::fabs(p.x) <= half.x && std::fabs(p.y) <= half.y)) {
      string message = op_says(call) + "the point ";
      append_excerpt(message, view(p.key));
      append(message, " is at x ");
      append_metres(message, p.x);
      append(message, " and y ");
      append_metres(message, p.y);
      append(message, ", outside the tile, which goes to ");
      append_metres(message, half.x);
      append(message, " and ");
      append_metres(message, half.y);
      append(message, " on both sides of its middle");
      call.fail(std::move(message), kCurve);
      return false;
    }
    p.z = ground.height(p.x * kSteps, p.y * kSteps) / kSteps + above;
    return true;
  };
  Vector<Waypoint> points;
  for (int i = 0; i < path.size(); i++) {
    points.append(Waypoint{make_string(path.key(i)), path.id(i), path.x(i), path.y(i), 0});
    if (!put(points.last())) {
      return;
    }
    const int more = i < path.runs() ? int(pieces[i]) - 1 : 0;
    for (int k = 1; k <= more; k++) {
      const Frame at = along.on_run(i, k / pieces[i]);
      string key = make_string(path.key(i));
      key += '~';
      append_int(key, k);
      points.append(Waypoint{std::move(key), call.make_id("drape", path.id(i), k), at.at[0], at.at[1], 0});
      if (!put(points.last())) {
        return;
      }
    }
  }
  string why;
  ObjectPtr made = shape::make_path(std::move(points), path.closed(), why);
  if (!made) {
    return call.fail(op_says(call) + why, kCurve);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::terrain
