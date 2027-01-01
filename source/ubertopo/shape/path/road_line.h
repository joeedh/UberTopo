#pragma once

/* The line of a road as the curves that its surfaces are made from (docs/plans/2026-12-25-terrain-and-road/ops.md,
 * "The road"): what the ops corridor.fit and corridor.place need of a path. */

#include "ubertopo/curves/fn1d.h"
#include "ubertopo/shape/path/path.h"

namespace ubertopo::shape {

/** A path in plan and its heights, and more of both beyond its two ends. Everything is in one unit, distances along the
 * line too. `curves::build_road()` takes the two. */
struct RoadLine {
  curves::Cesaro2 plan;
  /** Over the whole length of `plan`. */
  curves::Fn1D heights;
  /** Where the path begins and ends on it. A distance d along the path is at `begin` + d. */
  double begin = 0, end = 0;
  struct Bend {
    /** Of the point of curve.alignment. */
    proc::string key;
    /** The middle of its arc. */
    double middle = 0;
  };
  /** In their order along the line. */
  Vector<Bend> bends;
};

/** The heights of an open path as rows from 0 to its length: those of its profile, or one grade from end to end. False,
 * with a reason, if it has no profile and a corner in its heights. */
bool height_rows(const Path &path, Vector<HeightRow> &out, proc::string &why);

/** The line of an open path with bends, or of a straight one. It goes on for `beyond` metres behind both ends: first
 * with a curvature that falls to 0 over kFadeLength, if the path ends in a bend, and then straight. The grade there
 * is that of the end.
 *
 * There are @p units in a metre; a body's steps are 0x1p13. If that is a power of two, the line is the same one in every
 * unit, to the last bit.
 *
 * False, with a reason, if the path is closed, or has a corner in plan or, without a profile, in its heights. */
bool make_road_line(const Path &path, double beyond, double units, RoadLine &out, proc::string &why);

} // namespace ubertopo::shape
