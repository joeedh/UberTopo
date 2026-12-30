/* terrain.level_mouth: the ground below the piece that closes the gap between a drive and the road. It is an op on
 * terrain, but it needs a mouth, and gen/terrain doesn't know roads. */

#include "ubertopo/gen/road/mouth/level_mouth.h"

#include "ubertopo/gen/road/check_number.h"
#include "ubertopo/gen/road/mouth/apron_surface.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/terrain/level.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using namespace proc;
using shape::Path;
using terrain::FixedSample;
using terrain::Rectangle;
using terrain::SampleGrid;
using terrain::Terrain;

/* Whether a sample moves the ground below the piece, for each one. */
static Vector<uint8_t> samples_below(const SampleGrid &grid, const Mouth &mouth, const ApronSurface &surface)
{
  Vector<uint8_t> out;
  out.resize(grid.size());
  std::fill(out.begin(), out.end(), uint8_t(0));
  for (int i = 0; i < surface.columns(); i++) {
    /* a column as a rectangle that reaches as far as its longer side */
    const double length = std::max(surface.edge(i), surface.edge(i + 1));
    const ApronSurface::Point middle = surface.place((surface.offset(i) + surface.offset(i + 1)) / 2, length / 2);
    const Rectangle column{middle.x, middle.y, mouth.toward_x, mouth.toward_y, length / 2,
                           surface.half_width() / surface.columns()};
    const terrain::SampleRange range = samples_near(grid, column);
    for (int row = range.row0; row <= range.row1; row++) {
      for (int c = range.column0; c <= range.column1; c++) {
        uint8_t &below = out[row * grid.columns + c];
        below = below || sample_touches(grid, column, row, c);
      }
    }
  }
  return out;
}

/* The height of the drive's line at its place that is nearest to (x, y) in plan. */
static double nearest_height(const Path &drive, double x, double y)
{
  double nearest = HUGE_VAL, height = 0;
  for (int i = drive.size() - 1; i > 0; i--) {
    const double dx = drive.x(i - 1) - drive.x(i), dy = drive.y(i - 1) - drive.y(i);
    const double px = x - drive.x(i), py = y - drive.y(i), square = dx * dx + dy * dy;
    const double part = square > 0 ? std::clamp((px * dx + py * dy) / square, 0.0, 1.0) : 0;
    const double ax = px - part * dx, ay = py - part * dy, distance = ax * ax + ay * ay;
    if (distance < nearest) {
      nearest = distance;
      height = drive.z(i) + (drive.z(i - 1) - drive.z(i)) * part;
    }
  }
  return height;
}

/* Whether the piece lies in the tile, so that there is ground below all of it. */
static bool check_inside(OpCall &call, int input, const Terrain &terrain, const ApronSurface &surface)
{
  const terrain::HalfTile half = half_tile(terrain);
  double most = 0;
  for (int i = 0; i <= surface.columns(); i++) {
    for (const double u : {0.0, surface.edge(i)}) {
      const ApronSurface::Point p = surface.place(surface.offset(i), u);
      most = std::max({most, std::fabs(p.x) - half.x, std::fabs(p.y) - half.y});
    }
  }
  if (most <= 0) {
    return true;
  }
  string message = op_says(call) + "the piece between the drive and the road reaches ";
  terrain::append_metres(message, most);
  append(message, " beyond the edge of the tile; the drive has to meet the road further inside");
  call.fail(std::move(message), input);
  return false;
}

void terrain_level_mouth(OpCall &call)
{
  constexpr int kTerrain = 0, kMouth = 1, kDrive = 2, kBelow = 3;
  constexpr double kMostBelow = 10;
  /* The ground beside the piece rises or falls by at most this much for each metre, unless the piece itself is
   * steeper. It is the slope that terrain.level_along has by default. */
  constexpr double kSlope = 0.5;
  if (!check_number(call, kBelow, "the depth of the ground below the piece", 0, kMostBelow, " m")) {
    return;
  }
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const Mouth &mouth = call.object<Mouth>(kMouth);
  const Path &drive = call.object<Path>(kDrive);
  const double below = call.number(kBelow);
  ApronSurface surface;
  string why;
  if (!ApronSurface::make(mouth, drive, surface, why)) {
    return call.fail(op_says(call) + why, kDrive);
  }
  if (!check_inside(call, kMouth, terrain, surface)) {
    return;
  }
  const SampleGrid grid{terrain.rows(), terrain.columns(), terrain.spacing()};
  const Vector<uint8_t> is_below = samples_below(grid, mouth, surface);
  Vector<FixedSample> fixed;
  Vector<double> heights;
  for (int i = 0; i < grid.size(); i++) {
    heights.append(terrain.field().z[i] / terrain::kSteps); /* exact */
    if (is_below[i]) {
      const double x = grid.x(i % grid.columns), y = grid.y(i / grid.columns);
      double off = 0, u = 0;
      surface.locate(x, y, off, u);
      /* below the drive's body the ground follows its line */
      fixed.append({i, (u < 0 ? nearest_height(drive, x, y) : surface.ground_height(off, u)) - below});
    }
  }
  terrain::SteepPair steep;
  if (!lead_to_fixed(grid, fixed, kSlope, heights, steep)) {
    /* This is the slope of the steepest pair, so it does for all of them. */
    if (!lead_to_fixed(grid, fixed, steep.slope, heights, steep)) {
      return call.fail(op_says(call) + "the piece between the drive and the road is too steep for the ground", kDrive);
    }
  }
  ObjectPtr made = terrain::make_terrain(grid.rows, grid.columns, heights.data(), grid.spacing, terrain.margin(), why);
  if (!made) {
    return call.fail(op_says(call) + why, kTerrain);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::road
