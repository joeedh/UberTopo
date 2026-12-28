#include "ubertopo/gen/road/clearance.h"

#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/offset.h"
#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/proc/nodes/columns/column_call.h"
#include "ubertopo/shape/scatter/level_distance.h"

namespace ubertopo::road {

using namespace proc;
using shape::LevelLine;
using shape::LevelPoint;

/* The corners of a foot in the direction of the road, in metres. */
static bool follow_foot(const Corridor &corridor, int side, Vector<LevelPoint> &out, string &why)
{
  curves::Offset2 beside;
  beside.w = corridor.borders[corridor.foot(side)].offset;
  const curves::Offset2View line(&corridor.line, &beside);
  const char *error = nullptr;
  litestl::util::Vector<double> places;
  if (!curves::flatten<2>(line, beside.w.lo(), beside.w.hi(), shape::kBendTolerance * terrain::kSteps, places, &error)) {
    why = string("the foot of the ") + kSideNames[side] + " slope can't be followed: " + error;
    return false;
  }
  out.reserve_exact(size_t(places.size()));
  for (const double s : places) {
    curves::Vec<2> at;
    line.eval(s, 0, &at, curves::Side::Above);
    out.append(LevelPoint{at[0] / terrain::kSteps, at[1] / terrain::kSteps});
  }
  return true;
}

bool road_outline(const Corridor &corridor, Vector<LevelLine> &out, string &why)
{
  Vector<LevelPoint> round, left;
  if (!follow_foot(corridor, kRight, round, why) || !follow_foot(corridor, kLeft, left, why)) {
    return false;
  }
  for (int i = int(left.size()) - 1; i >= 0; i--) {
    round.append(left[i]);
  }
  out.reserve_exact(round.size());
  for (int i = 0; i < int(round.size()); i++) {
    out.append(LevelLine{round[i], round[i + 1 < int(round.size()) ? i + 1 : 0]});
  }
  return true;
}

void corridor_clearance(OpCall &call)
{
  constexpr int kPoints = 0, kCorridor = 1, kFarthest = 2;
  Vector<LevelPoint, 1> points;
  if (!shape::check_farthest(call, kFarthest) || !shape::take_points(call, kPoints, points)) {
    return;
  }
  Vector<LevelLine> outline;
  string why;
  if (!road_outline(call.object<Corridor>(kCorridor), outline, why)) {
    return call.fail(op_says(call) + why, kCorridor);
  }
  shape::give_distances(call, 0, kPoints, shape::level_distances(points, outline, outline, call.number(kFarthest)));
}

} // namespace ubertopo::road
