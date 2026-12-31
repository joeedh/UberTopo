/* water.at */

#include "ubertopo/gen/terrain/level_places.h"
#include "ubertopo/gen/water/shore.h"
#include "ubertopo/gen/water/water_ops.h"
#include "ubertopo/shape/scatter/level_distance.h"
#include "ubertopo/shape/scatter/nearest_line.h"

#include <cmath>

namespace ubertopo::water {

using namespace proc;
using shape::LevelLine;
using shape::LevelPoint;
using terrain::kSteps;
using terrain::Terrain;

void water_at(OpCall &call)
{
  constexpr int kWater = 0, kTerrain = 1, kAt = 2, kFarthest = 3;
  const Water &water = call.object<Water>(kWater);
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  Vector<LevelPoint, 1> points;
  if (!check_ground(call, kWater, terrain) || !shape::check_farthest(call, kFarthest) ||
      !shape::take_points(call, kAt, points))
  {
    return;
  }
  const IdArrayPtr &rows = call.object<Collection>(kAt).ids();
  const Cells *keys = terrain::keys_of(call.object<Collection>(kAt));
  for (int row = 0; row < int(points.size()); row++) {
    string name = "the place ";
    keys ? append_excerpt(name, keys->text(row)) : append_row(name, *rows, row);
    if (!check_on_samples(call, kAt, terrain, points[row].x, points[row].y, name)) {
      return;
    }
  }
  const Shore shore(terrain, water);
  Vector<LevelLine> lines;
  if (!shore.is_too_long()) {
    shore.lines(lines);
  }
  if (shore.is_too_long() || int64_t(lines.size()) > shape::kMaxLevelLines) {
    return call.fail(op_says(call) + "the shore is too long to measure distances from it", kWater);
  }
  const shape::NearestLine nearest(lines);
  const double farthest = call.number(kFarthest), beyond = std::nextafter(farthest, INFINITY);
  /* a little more, so that rounding can't take a point out that is just within the limit */
  const double most = farthest * farthest * (1 + 0x1p-40);
  const int count = int(points.size());
  CellsBuilder depths(CellType::Float, count), surfaces(CellType::Float, count);
  Vector<double, 1> distances;
  distances.reserve_exact(size_t(count));
  for (const LevelPoint &p : points) {
    const WaterPlace place = shore.at(p.x * kSteps, p.y * kSteps);
    const double distance = place.source ? 0 : std::sqrt(nearest.square(p, most));
    depths.add_float(place.depth);
    distances.append(distance <= farthest ? distance : beyond);
    surfaces.add_float(place.surface);
  }
  string why;
  CellsPtr depth = depths.finish(why), surface = surfaces.finish(why);
  if (!depth || !surface) {
    return call.fail(op_says(call) + why, kAt);
  }
  give_column(call, 0, rows, std::move(depth));
  shape::give_distances(call, 1, kAt, distances);
  give_column(call, 2, rows, std::move(surface));
}

} // namespace ubertopo::water
