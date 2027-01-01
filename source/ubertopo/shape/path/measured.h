#pragma once

/* How long the runs of a path are and where they go, for the ops that follow one. The order of the operations is part
 * of their results, so a change of it changes hashes. */

#include "ubertopo/proc/nodes/place/frame.h"
#include "ubertopo/shape/path/path.h"

#include <cmath>

namespace ubertopo::shape {

/** The square of the bisector's length, for two directions of the length 1. Below this it would depend on rounding. */
inline constexpr double kNoBisector = 1e-12;

/** The lengths and directions of a path, in plan. Its corners are numbered along it, the ends of an open path included:
 * corner i is where run i starts, and corner runs() is the end. A closed path ends at its first point. The path has to
 * stay as long as this does.
 *
 * A bend is a run like the others, and its length is that of the curve. The code computes every place on a bend from
 * the two points and three numbers of the bend. All frames are level, also where the path climbs. */
class Measured {
public:
  explicit Measured(const Path &p) : path(p)
  {
    double sum = 0;
    for (int run = 0; run < path.runs(); run++) {
      if (const Bend bend = path.bend(run)) {
        const int a = run, b = path.end(run);
        starts_.append(sum);
        lengths_.append(bend.length());
        directions_.append(Direction());
        curve_at_.append(int(curves_.size()));
        curves_.append(BendCurve(bend, path.x(a), path.y(a), path.x(b), path.y(b)));
        sum += bend.length();
        continue;
      }
      curve_at_.append(-1);
      const int a = run, b = path.end(run);
      const double x = path.x(b) - path.x(a), y = path.y(b) - path.y(a), length = std::sqrt(x * x + y * y);
      starts_.append(sum);
      lengths_.append(length);
      directions_.append(plain(Direction{x / length, y / length}));
      sum += length;
    }
    starts_.append(sum);
  }

  const Path &path;

  int runs() const
  {
    return path.runs();
  }
  /** How far a corner is from the start. */
  double start(int corner) const
  {
    return starts_[corner];
  }
  double length() const
  {
    return starts_[runs()];
  }
  double length(int run) const
  {
    return lengths_[run];
  }
  /** Of a straight run. */
  Direction direction(int run) const
  {
    return directions_[run];
  }
  /** Null for a straight run. */
  const BendCurve *curve(int run) const
  {
    return curve_at_[run] < 0 ? nullptr : &curves_[curve_at_[run]];
  }
  /** The run that ends at a corner, or -1 at the start of an open path. */
  int run_before(int corner) const
  {
    return corner > 0 ? corner - 1 : path.closed() ? runs() - 1 : -1;
  }
  /** The run that starts there, or -1 at the end of an open path. */
  int run_after(int corner) const
  {
    return corner < runs() ? corner : path.closed() ? 0 : -1;
  }
  /** The number of the corner's point in the path. */
  int point_of(int corner) const
  {
    return corner < path.size() ? corner : 0;
  }

  /** On a run, at a part of its length from 0 to 1. It depends on nothing but the two points of the run and, on a path
   * with a profile, the heights of that. */
  proc::Frame on_run(int run, double part) const
  {
    const int a = run, b = path.end(run);
    double at[3] = {path.x(a) + (path.x(b) - path.x(a)) * part, path.y(a) + (path.y(b) - path.y(a)) * part,
                    path.z(a) + (path.z(b) - path.z(a)) * part};
    Direction direction = directions_[run];
    if (const BendCurve *bend = curve(run)) {
      bend->at(part, at, direction);
    }
    if (!path.heights().empty()) {
      at[2] = path.heights().at(starts_[run] + lengths_[run] * part);
    }
    return level(at, direction);
  }

  /** At a distance from the start, which lies on the path. Used where a place isn't one of a run. */
  proc::Frame at_distance(double distance) const
  {
    int low = 0, high = runs();
    while (high - low > 1) {
      const int middle = (low + high) / 2;
      (starts_[middle] <= distance ? low : high) = middle;
    }
    return on_run(low, std::clamp((distance - starts_[low]) / lengths_[low], 0.0, 1.0));
  }

  /** At a corner, along the bisector of the two runs there. False if they go in opposite directions. Where a bend begins
   * or ends there is no corner, and it is the direction of the line. */
  bool at_corner(int corner, proc::Frame &out) const
  {
    const int before = run_before(corner), after = run_after(corner);
    const BendCurve *bend_before = before < 0 ? nullptr : curve(before);
    const BendCurve *bend_after = after < 0 ? nullptr : curve(after);
    Direction d = directions_[before < 0 ? after : before];
    if (bend_before || bend_after) {
      /* A straight run gives the most exact value. */
      d = bend_before && after >= 0 && !bend_after ? directions_[after] :
          bend_before                              ? bend_before->end() :
          before >= 0                              ? directions_[before] :
                                                     bend_after->start();
    }
    else if (before >= 0 && after >= 0) {
      d.x += directions_[after].x;
      d.y += directions_[after].y;
      if (d.x * d.x + d.y * d.y < kNoBisector) {
        return false;
      }
      d = plain(d);
    }
    const int p = point_of(corner);
    const double at[3] = {path.x(p), path.y(p), path.z(p)};
    out = level(at, d);
    return true;
  }

private:
  static proc::Frame level(const double at[3], Direction d)
  {
    const double x[3] = {d.x, d.y, 0}, up[3] = {0, 0, 1};
    proc::Frame out;
    proc::frame_from_directions(at, x, up, out); /* x is level and nonzero, so the call cannot fail. */
    return out;
  }

  Vector<double> starts_, lengths_;
  Vector<Direction> directions_;
  /* those of the bends, and by run where its own is in them, or -1 */
  Vector<BendCurve> curves_;
  Vector<int> curve_at_;
};

} // namespace ubertopo::shape
