#pragma once

/* The line of a road as a frame: a place is given by the distance s along it and the offset t to its left. Lengths
 * are in steps. */

#include "ubertopo/curves/cesaro.h"
#include "ubertopo/gen/road/fit/tile_edge.h"

namespace ubertopo::road {

/** A place on the line, its direction and its curvature, which is positive in a bend to the left. */
struct LineSample {
  Place at;
  double tx = 0, ty = 0, curvature = 0;

  Place beside(double t) const
  {
    return {at.x - t * ty, at.y + t * tx};
  }
};

class RoadFrame {
public:
  /** @p line has to outlive this. */
  explicit RoadFrame(const curves::Cesaro2 &line) : curve_(line.evaluator()), length_(line.length()) {}

  LineSample at(double s) const
  {
    curves::Vec<2> q[3];
    curve_->eval(s, 2, q, curves::Side::Above);
    return {{q[0][0], q[0][1]}, q[1][0], q[1][1], q[1][0] * q[2][1] - q[1][1] * q[2][0]};
  }
  Place place(double s, double t) const
  {
    curves::Vec<2> q[2];
    curve_->eval(s, 1, q, curves::Side::Above);
    return {q[0][0] - t * q[1][1], q[0][1] + t * q[1][0]};
  }
  /** The (s, t) of a place, searched from @p s on. False if there is none nearby. */
  bool locate(Place p, double &s, double &t) const;

private:
  litestl::util::UniquePtr<curves::Curve2> curve_;
  double length_ = 0;
};

/** The line at equal distances. */
struct LineSamples {
  static constexpr double kGap = terrain::kSteps / 4;
  double from = 0;
  Vector<LineSample> line;

  LineSamples() = default;
  LineSamples(const RoadFrame &frame, double lo, double hi) : from(lo)
  {
    const int gaps = int((hi - lo) / kGap);
    for (int i = 0; i <= gaps; i++) {
      line.append(frame.at(lo + i * kGap));
    }
  }
  int size() const
  {
    return int(line.size());
  }
  double s(int i) const
  {
    return from + i * kGap;
  }
};

} // namespace ubertopo::road
