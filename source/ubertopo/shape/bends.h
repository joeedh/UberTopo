#pragma once

/* A bend of a line in plan: a transition, an arc, and a second transition like the first (docs/plans/
 * 2026-12-25-terrain-and-road/ops.md, "The road's line"). In a transition the curvature grows evenly from 0 to that of
 * the arc (a clothoid).
 *
 * Sines and cosines come from detmath only, so the bits are the same on every machine. The order of the operations is
 * part of the results, so a change of it changes hashes. */

#include "ubertopo/curves/cesaro.h"
#include "ubertopo/shape/direction.h"

#include <cmath>

namespace ubertopo::shape {

/** The smallest radius of a bend, in metres. */
inline constexpr double kLeastRadius = 10;
/** The largest turn, 150 degrees, with a little more for turns that are meant to be 150. */
inline constexpr double kMostTurn = 2.6179938779914944 + 1e-12;
/** Longer than any bend that fits between two points, in metres. Curves far beyond it take minutes to make. */
inline constexpr double kMostLength = 0x1p28;
/** A bend is at most this many times as long as the straight line between its ends. The most is 1.7, for a turn of 150
 * degrees without an arc. */
inline constexpr double kMostDetour = 2;
/** The length over which the curvature falls to 0 where a road's line goes on beyond a bend at its end, in metres. */
inline constexpr double kFadeLength = 24;

/** Lengths are in metres, along the line. */
struct Bend {
  /** Of the arc. 0 means that there is no bend. */
  double radius = 0;
  /** The length of each of the two transitions. It is 0 or at least a step of 2^-13 m. */
  double transition = 0;
  /** How far the line turns, in radians. To the left it is positive. */
  double turn = 0;

  explicit operator bool() const
  {
    return radius > 0;
  }
  double length() const
  {
    return std::fabs(turn) * radius + transition;
  }
};

/** How far its beginning and its end are from the corner where the two straight lines would meet. */
double bend_room(const Bend &bend);

/** Adds its parts to @p segments: up to three. There are @p units in a metre. */
void append_bend(const Bend &bend, double units, litestl::util::Vector<curves::CesaroSegment, 4> &segments);

/** A bend between two given points. As both halves of it are alike, it leaves the line between the points by half of the
 * turn, so nothing else is needed to know its direction. */
class BendCurve {
public:
  BendCurve(const Bend &bend, double from_x, double from_y, double to_x, double to_y);

  /** At a part of its length from 0 to 1. At 0 and at 1 it is exactly the two points. */
  void at(double part, double place[2], Direction &direction) const;
  Direction start() const
  {
    return start_;
  }
  Direction end() const
  {
    return end_;
  }
  /** In radians: the direction in which it begins. */
  double start_angle() const
  {
    return start_angle_;
  }
  /** How far its end would be from the second point, if it followed the bend alone. */
  double gap() const
  {
    return std::sqrt(off_[0] * off_[0] + off_[1] * off_[1]);
  }

private:
  /* on the heap, as the evaluator points to it */
  litestl::util::UniquePtr<curves::Cesaro2> curve_;
  litestl::util::UniquePtr<curves::Curve2> eval_;
  Direction start_, end_;
  double start_angle_ = 0;
  double from_[2], to_[2], off_[2] = {0, 0};
};

} // namespace ubertopo::shape
