#include "ubertopo/gen/road/fit/road_samples.h"

#include "ubertopo/gen/road/fit/lane_lines.h"
#include "ubertopo/gen/terrain/follow.h"
#include "ubertopo/shape/path/measured.h"

namespace ubertopo::road {

using proc::append;
using terrain::append_metres;
using terrain::kSteps;

/* The longest part of a curve in the tile, in metres. */
constexpr double kMostLength = 100000;

/* The width of all lanes together where each is widest. */
static double widest_road(const Lanes &lanes)
{
  double out = 0;
  for (const Vector<Lane> &side : lanes.side) {
    for (const Lane &lane : side) {
      double widest = 0;
      for (const LaneWidth &w : lane.widths) {
        widest = std::max(widest, w.width);
      }
      out += widest;
    }
  }
  return out;
}

bool sample_road(const terrain::Terrain &terrain, const shape::Path &path, const Lanes &lanes, double limit,
                 RoadSamples &out, FitFault &fault)
{
  fault = FitFault();
  const shape::Measured along(path);
  terrain::Crossing crossing;
  if (!terrain::find_crossing(terrain, along, crossing, fault.text)) {
    return false;
  }
  if (!(crossing.leave - crossing.enter >= 1 && crossing.leave - crossing.enter <= kMostLength)) {
    fault.text = "the curve is in the tile for ";
    append_metres(fault.text, crossing.leave - crossing.enter);
    append(fault.text, ", but 1 m to 100 km are possible");
    return false;
  }
  const double beyond = std::ceil(200 + 2 * (limit + widest_road(lanes)));
  if (!shape::make_road_line(path, beyond, kSteps, out.line, fault.text)) {
    return false;
  }
  out.frame = std::make_unique<RoadFrame>(out.line.plan);
  out.enter = out.line.begin + crossing.enter * kSteps;
  out.leave = out.line.begin + crossing.leave * kSteps;
  const double lo = std::max(std::floor(out.enter / kSteps) - beyond, 0.0) * kSteps;
  const double hi = std::min(out.leave + beyond * kSteps, out.line.plan.length());
  out.samples = LineSamples(*out.frame, lo, hi);
  if (const char *error = lane_lines(out.line, lanes, lo, out.samples.s(out.samples.size() - 1), out.lanes)) {
    fault.text = string("the lanes can't be made: ") + error;
    fault.about = FitFault::About::Lanes;
    return false;
  }
  return true;
}

} // namespace ubertopo::road
