/* The op terrain.channel. */

#include "ubertopo/gen/water/river_line.h"
#include "ubertopo/gen/water/water_ops.h"

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/proc/nodes/columns/column_call.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::water {

using namespace proc;
using shape::Measured;
using terrain::append_metres;
using terrain::kSteps;
using terrain::Terrain;

namespace {

/* The bed across the line, as heights above the water. Under water it is a parabola. Above it the rise changes evenly to
 * that of the bank, so nothing has a bend at the shore, where samples would show it as a ragged line. */
struct Section {
  double half = 0, depth = 0, slope = 0;
  /* the rise at the shore, and how far from there it becomes that of the bank */
  double shore = 0, blend = 0;

  Section(double width, double deep, double bank)
      : half(width / 2), depth(deep), slope(bank), shore(2 * deep / half), blend(half / 2)
  {
  }

  double at(double distance) const
  {
    if (distance <= half) {
      const double part = distance / half;
      return depth * (part * part - 1);
    }
    const double out = distance - half, t = std::min(out, blend);
    return t * (shore + (slope - shore) * (t / (2 * blend))) + (out - t) * slope;
  }
  /* A distance from which on it is nowhere lower than this height, which is above 0. */
  double reach(double height) const
  {
    return half + blend + height / slope;
  }
};

} // namespace

void terrain_channel(OpCall &call)
{
  constexpr int kTerrain = 0, kCurve = 1, kWidth = 2, kDepth = 3, kSlope = 4;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const curves::Heightfield &field = terrain.field();
  const Measured along(call.object<shape::Path>(kCurve));
  for (const int input : {kWidth, kDepth, kSlope}) {
    if (!(call.number(input) > 0)) {
      string message = op_says(call);
      append(message, input == kWidth ? "the width is " : input == kDepth ? "the depth is " : "the slope is ");
      append_float(message, call.number(input));
      return call.fail(message + ", but has to be more than 0", input);
    }
  }
  /* the spacing is rounded */
  if (!(call.number(kWidth) >= terrain.spacing() * (1 - 1e-6))) {
    string message = op_says(call) + "the river is ";
    append_metres(message, call.number(kWidth));
    append(message, " wide, but the samples of the terrain are ");
    append_metres(message, terrain.spacing());
    append(message, " apart and can't show a bed that is narrower than that. Take a larger width, or samples that are "
                    "closer together");
    return call.fail(std::move(message), kWidth);
  }
  const Section section(call.number(kWidth), call.number(kDepth), call.number(kSlope));
  double lowest = HUGE_VAL, highest = -HUGE_VAL;
  const int looks = int(std::min(std::ceil(along.length()), 1e6));
  for (int i = 0; i <= looks; i++) {
    lowest = std::min(lowest, along.at_distance(along.length() * i / looks).at[2]);
  }
  Vector<double> heights;
  for (const double z : field.z) {
    heights.append(z / kSteps); /* exact */
    highest = std::max(highest, heights.last());
  }
  const double tile = (terrain.rows() + terrain.columns()) * terrain.spacing();
  const RiverLine line(terrain, along, std::min(section.reach(std::max(highest - lowest, 0.0)), tile));
  double cut = 0;
  bool near = false;
  for (int row = 0; row < terrain.rows(); row++) {
    const double y = (row - (terrain.rows() - 1) / 2.0) * terrain.spacing();
    for (int column = 0; column < terrain.columns(); column++) {
      const RiverPlace place = line.nearest((column - (terrain.columns() - 1) / 2.0) * terrain.spacing(), y);
      if (!place.found()) {
        continue;
      }
      const double distance = std::sqrt(place.square);
      near = near || distance < section.half + terrain.spacing();
      double &height = heights[row * terrain.columns() + column];
      const double bed = place.height + section.at(distance);
      cut = std::max(cut, height - bed);
      height = std::min(height, bed);
    }
  }
  if (!near) {
    return call.fail(op_says(call) + "the line doesn't come near the samples of the terrain", kCurve);
  }
  string why;
  ObjectPtr made = terrain::make_terrain(terrain.rows(), terrain.columns(), heights.data(), terrain.spacing(),
                                         terrain.margin(), why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
  call.give_number(1, cut);
}

} // namespace ubertopo::water
