#pragma once

/* Samples of a road's line and lanes at equal distances, reaching well beyond the tile. The fit of the road to the
 * ground uses these samples, as does the search for stretches over water. Lengths are in steps. */

#include "ubertopo/gen/road/fit/road_frame.h"
#include "ubertopo/gen/road/fit_corridor.h"
#include "ubertopo/shape/path/road_line.h"

namespace ubertopo::road {

struct RoadSamples {
  shape::RoadLine line;
  std::unique_ptr<RoadFrame> frame;
  /** Where the curve itself crosses the edge of the tile. */
  double enter = 0, leave = 0;
  LineSamples samples;
  /** Of the lanes, over all samples: from the road's edge on the right to that on the left. */
  curves::RoadBorders lanes;

  RoadSamples() = default;
  /* the frame has a reference to the line */
  RoadSamples(const RoadSamples &) = delete;
  RoadSamples &operator=(const RoadSamples &) = delete;

  /** The distance along the curve from its first point, in metres. */
  double distance(double s) const
  {
    return (s - line.begin) / terrain::kSteps;
  }
};

/** Takes the samples. @p limit is the largest width of a slope, in metres. False, with the fault, if the curve doesn't
 * cross the tile once, or if the line or the lanes can't be made. */
bool sample_road(const terrain::Terrain &terrain, const shape::Path &path, const Lanes &lanes, double limit,
                 RoadSamples &out, FitFault &fault);

} // namespace ubertopo::road
