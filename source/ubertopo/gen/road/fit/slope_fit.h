#pragma once

/* The foot of one slope as a line that is on the ground: polynomials for its offset and its height, and the proof that
 * they are close enough (plan 2026-12-25-terrain-and-road, "How the slopes are found"). Lengths are in steps. */

#include "ubertopo/curves/deviation.h"
#include "ubertopo/gen/road/fit/foot.h"

namespace ubertopo::road {

class SlopeFit {
public:
  /** What it gets has to outlive it. @p edge is the road's edge. */
  SlopeFit(const RoadFrame &frame, const curves::HeightfieldView &ground, const FootSamples &foot, const Border &edge,
           const Vector<Gap> &gaps, int side);

  /** Where polynomials begin and end: at least at the ends of the domain and of the gaps. */
  Vector<double> knots;
  /** The lines, once offsets() and heights() made them. */
  curves::Fn1D offset, height;

  /** Makes `offset` with the current knots. Null, or a reason. */
  const char *offsets();
  /** Makes `height`. The pieces in [enter, leave] that aren't close to the ground or to the samples are marked. In a
   * gap the foot isn't on the ground, but goes smoothly from one end to the other. */
  const char *heights(double enter, double leave);
  /** Proves how far the foot is from the ground at most between any two neighbours of @p places. If that can't be done
   * within kMostTolerance, the pieces to blame are marked. In a gap there is nothing to prove, and the distance is 0.
   * @p line is the road's in @p store. Null, or a reason. */
  const char *prove(curves::attr::PoolStore &store, curves::attr::PoolRef line, const Vector<double> &places,
                    Vector<double> &tolerances);

  bool has_marks() const;
  /** Halves the marked pieces. */
  void split();
  /** How often that was done. */
  int rounds() const
  {
    return rounds_;
  }
  /** Where the first marked piece is. */
  double first_mark() const;

private:
  bool in_gap(double from, double to) const;
  double ground_at(double s) const;
  double drop_at(double s) const;
  double height_at(double s) const;

  const RoadFrame &frame_;
  const curves::HeightfieldView &ground_;
  const FootSamples &foot_;
  const Border &edge_;
  const Vector<Gap> &gaps_;
  double sign_ = 1;
  /* the distance from the edge of the road */
  curves::Fn1D width_;
  Vector<uint8_t> marked_;
  int rounds_ = 0;
};

} // namespace ubertopo::road
