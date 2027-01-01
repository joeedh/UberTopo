#pragma once

/* Where the slope beside a road should meet the ground, before that is made a smooth line (plan
 * 2026-12-25-terrain-and-road, "How the slopes are found"). Lengths are in steps. */

#include "ubertopo/curves/heightfield.h"
#include "ubertopo/gen/road/corridor.h"
#include "ubertopo/gen/road/fit/road_frame.h"

namespace ubertopo::road {

/** If 1 - curvature * offset is less, a line beside the road has a radius of nearly 0. */
inline constexpr double kNearFold = 0.02;

/** The shape of the slopes. */
struct SlopeRule {
  /** Metres to the side for each metre down (cut) or up (fill). */
  double cut = 1.5, fill = 2;
  /** The least and the largest width. */
  double verge = terrain::kSteps, limit = 40 * terrain::kSteps;
};

enum class FootState : uint8_t {
  Found,
  /** The foot lies beyond the samples of the terrain. */
  NoSamples,
  /** At the largest width it doesn't meet the ground. */
  TooFar
};

/** The feet on one side, one for each sample of the line. The widths are measured from the edge of the road. */
struct FootSamples {
  double from = 0;
  /** What the rule asks for: the smallest width w with w^2 = verge^2 + (run * height)^2, where the height is that
   * between the edge of the road and the ground at the foot. */
  Vector<double> wanted;
  /** Smooth, and never less than what is wanted. */
  Vector<double> width;
  Vector<FootState> state;
  /** What is left of the height if the state is TooFar. */
  Vector<double> height_left;

  /** The width at any place, by a cubic through the samples. */
  double width_at(double s) const;
};

/** One value for each sample of the line. */
struct EdgeSamples {
  Vector<double> offset, height;
};

/** @p side is a RoadSide. It uses several threads. The result doesn't depend on how many.
 *
 * In a gap there is no slope that has to meet the ground. The width goes smoothly from that at one end to that at the
 * other, and stays small enough on the inside of a bend that the slope wouldn't fold there. */
FootSamples find_foot(const LineSamples &line, const EdgeSamples &edge, int side, const SlopeRule &rule,
                      const curves::HeightfieldView &ground, const TileEdge &tile, const Vector<Gap> &gaps);

} // namespace ubertopo::road
