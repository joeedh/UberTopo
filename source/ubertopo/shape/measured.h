#pragma once

/* How long the runs of a path are and where they go, for the ops that follow one. The order of the operations is part
 * of their results, so a change of it changes hashes. */

#include "ubertopo/proc/nodes/frame.h"
#include "ubertopo/shape/path.h"

#include <cmath>

namespace ubertopo::shape {

/** A direction this close to an axis lies along it. The rest is what rounding leaves, and without it the frame is an
 * exact quarter turn. Over 2^27 m, twice kMaxCoordinate, that makes 0.13 mm. */
inline constexpr double kAlongAxis = 1e-12;

/** The square of the bisector's length, for two directions of the length 1. Below this it would depend on rounding. */
inline constexpr double kNoBisector = 1e-12;

/** In plan, of the length 1. */
struct Direction {
  double x = 0, y = 0;
};

inline Direction plain(Direction d)
{
  if (std::fabs(d.y) <= kAlongAxis * std::fabs(d.x)) {
    d.y = 0;
  }
  else if (std::fabs(d.x) <= kAlongAxis * std::fabs(d.y)) {
    d.x = 0;
  }
  return d;
}

/** The lengths and directions of a path, in plan. Its corners are numbered along it, the ends of an open path included:
 * corner i is where run i starts, and corner runs() is the end. A closed path ends at its first point. The path has to
 * stay as long as this does. */
class Measured {
public:
  explicit Measured(const Path &p) : path(p)
  {
    double sum = 0;
    for (int run = 0; run < path.runs(); run++) {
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
  Direction direction(int run) const
  {
    return directions_[run];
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

  /** On a run, at a part of its length from 0 to 1. It depends on nothing but the two points of the run. */
  proc::Frame on_run(int run, double part) const
  {
    const int a = run, b = path.end(run);
    const double at[3] = {path.x(a) + (path.x(b) - path.x(a)) * part, path.y(a) + (path.y(b) - path.y(a)) * part,
                          path.z(a) + (path.z(b) - path.z(a)) * part};
    return level(at, directions_[run]);
  }

  /** At a corner, along the bisector of the two runs there. False if they go in opposite directions. */
  bool at_corner(int corner, proc::Frame &out) const
  {
    const int before = run_before(corner), after = run_after(corner);
    Direction d = directions_[before < 0 ? after : before];
    if (before >= 0 && after >= 0) {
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
    proc::frame_from_directions(at, x, up, out); /* x is level and not 0, so nothing can be wrong */
    return out;
  }

  Vector<double> starts_, lengths_;
  Vector<Direction> directions_;
};

} // namespace ubertopo::shape
