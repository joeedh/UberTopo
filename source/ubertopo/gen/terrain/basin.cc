/* The op terrain.basin. */

#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/gen/terrain/level.h"

#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/profile/profile.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::terrain {

using namespace proc;
using shape::Profile;

/* A frame that is less upright than this is refused. The number is the z part of its upward direction. */
constexpr double kUpright = 1 - 1e-9;
/* The ground is read this many times in each gap between two samples, along the outline. */
constexpr int kReads = 4;

namespace {

struct Point {
  double x = 0, y = 0;
};
/* A side of the outline. */
struct Side {
  Point a, b;
};

} // namespace

/* The outline on the terrain. */
static Vector<Side> sides_on_ground(const Profile &area, const Frame &frame)
{
  const FrameMatrix m = matrix_of(frame);
  const auto corner = [&](int i) {
    const double at[3] = {area.x(i), area.y(i), 0};
    double out[3];
    m.point(at, out);
    return Point{out[0], out[1]};
  };
  Vector<Side> out;
  for (int i = 0; i < area.size(); i++) {
    out.append({corner(i), corner(area.next(i))});
  }
  return out;
}

/* Which samples lie in the outline: along each row, every crossing of a side changes from outside to inside or back. */
static Vector<uint8_t> samples_inside(const SampleGrid &grid, const Vector<Side> &sides)
{
  Vector<uint8_t> out;
  out.resize(grid.size());
  std::fill(out.begin(), out.end(), uint8_t(0));
  Vector<double> crossings;
  for (int row = 0; row < grid.rows; row++) {
    const double y = grid.y(row);
    crossings.clear();
    for (const Side &s : sides) {
      if ((s.a.y <= y) != (s.b.y <= y)) {
        /* from the lower end, so that the direction of the side doesn't matter */
        const Point &p = s.a.y <= s.b.y ? s.a : s.b, &q = s.a.y <= s.b.y ? s.b : s.a;
        crossings.append(p.x + (q.x - p.x) * ((y - p.y) / (q.y - p.y)));
      }
    }
    std::sort(crossings.begin(), crossings.end());
    int next = 0;
    for (int column = 0; column < grid.columns; column++) {
      while (next < int(crossings.size()) && crossings[next] < grid.x(column)) {
        next++;
      }
      out[row * grid.columns + column] = next % 2;
    }
  }
  return out;
}

/* A place on the outline, with the height of the ground there. */
struct RimPoint {
  double x = 0, y = 0, height = 0;
};

/* Places on the outline, close to each other. Those beyond the samples are left out. */
static Vector<RimPoint> rim_points(const Terrain &terrain, const Vector<Side> &sides)
{
  const curves::Heightfield &field = terrain.field();
  const curves::HeightfieldView ground(&field);
  /* no side needs more points than fit across all samples, however long it is */
  const double most = double(terrain.rows() + terrain.columns()) * kReads * 4;
  Vector<RimPoint> out;
  for (const Side &s : sides) {
    const double x = s.b.x - s.a.x, y = s.b.y - s.a.y, length = std::sqrt(x * x + y * y);
    const int count = int(std::clamp(std::ceil(length * kReads / terrain.spacing()), 1.0, most));
    for (int i = 0; i < count; i++) {
      const double px = s.a.x + x * i / count, py = s.a.y + y * i / count;
      if (std::fabs(px * kSteps) <= -field.x0 && std::fabs(py * kSteps) <= -field.y0) {
        out.append({px, py, ground.height(px * kSteps, py * kSteps) / kSteps});
      }
    }
  }
  return out;
}

void terrain_basin(OpCall &call)
{
  constexpr int kTerrain = 0, kArea = 1, kFrame = 2, kDepth = 3, kSlope = 4;
  const Terrain &terrain = call.object<Terrain>(kTerrain);
  const Frame frame = call.object<FrameValue>(kFrame).frame;
  const double depth = call.number(kDepth), slope = call.number(kSlope);
  for (const int input : {kDepth, kSlope}) {
    if (!(call.number(input) > 0)) {
      string message = op_says(call) + (input == kDepth ? "the depth is " : "the slope is ");
      append_float(message, call.number(input));
      return call.fail(message + ", but has to be more than 0", input);
    }
  }
  if (!(matrix_of(frame).m[2][2] >= kUpright)) {
    return call.fail(op_says(call) + "the frame is tilted. A hollow needs one whose z direction points straight up",
                     kFrame);
  }
  const curves::Heightfield &field = terrain.field();
  if (!(std::fabs(frame.at[0] * kSteps) <= -field.x0 && std::fabs(frame.at[1] * kSteps) <= -field.y0)) {
    string message = op_says(call) + "the frame is at x ";
    append_metres(message, frame.at[0]);
    append(message, " and y ");
    append_metres(message, frame.at[1]);
    return call.fail(message + ", outside the samples of the terrain", kFrame);
  }
  const double ground = curves::HeightfieldView(&field).height(frame.at[0] * kSteps, frame.at[1] * kSteps) / kSteps;
  const double floor = ground - depth;
  const SampleGrid grid{terrain.rows(), terrain.columns(), terrain.spacing()};
  const Vector<Side> sides = sides_on_ground(call.object<Profile>(kArea), frame);
  const Vector<uint8_t> inside = samples_inside(grid, sides);
  if (std::find(inside.begin(), inside.end(), uint8_t(1)) == inside.end()) {
    string message = op_says(call) + "no sample of the terrain lies in the area, which is too small or beside the "
                                     "tile. The samples are ";
    append_metres(message, grid.spacing);
    return call.fail(message + " apart", kArea);
  }
  /* No sample gets lower than a bank from the outline, for each place on the outline. So two neighbours in the hollow
   * are never steeper than the slope, unless they were so before. */
  Vector<double> bottom;
  bottom.resize(grid.size());
  std::fill(bottom.begin(), bottom.end(), floor);
  for (const RimPoint &p : rim_points(terrain, sides)) {
    const double far = (p.height - floor) / slope;
    if (!(far > 0)) {
      continue;
    }
    const SampleRange near = samples_near(grid, {p.x, p.y, 1, 0, far, far});
    for (int row = near.row0; row <= near.row1; row++) {
      const double y = grid.y(row) - p.y;
      for (int column = near.column0; column <= near.column1; column++) {
        const double x = grid.x(column) - p.x;
        double &height = bottom[row * grid.columns + column];
        height = std::max(height, p.height - slope * std::sqrt(x * x + y * y));
      }
    }
  }
  Vector<double> heights;
  for (int i = 0; i < grid.size(); i++) {
    const double was = field.z[i] / kSteps;
    heights.append(inside[i] ? std::min(was, bottom[i]) : was);
  }
  string why;
  ObjectPtr made = make_terrain(grid.rows, grid.columns, heights.data(), grid.spacing, terrain.margin(), why);
  if (!made) {
    return call.fail(op_says(call) + why);
  }
  call.give(0, std::move(made));
}

} // namespace ubertopo::terrain
