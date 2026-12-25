#pragma once

/* The value type `curve`: a path through the world, along which posts, walls and wires are placed (docs/plans/
 * 2026-12-24-barriers-and-power-lines/ops.md, "Paths"). Coordinates are doubles in metres. */

#include "ubertopo/proc/nodes/collection.h"

namespace ubertopo::shape {

using litestl::util::Vector;

inline constexpr const char *kCurveType = "curve";
/** The list type of curve.polyline: a string `key`, and the floats `x`, `y` and `z`. */
inline constexpr const char *kWaypointType = "waypoint";
/** An enum: `exact` or `even` (curve.stations). */
inline constexpr const char *kSpreadType = "station_spread";

/** What lies between a point of a path and the next one. The numbers are part of the saved form. */
enum class RunKind : int64_t {
  /** Nothing: the last point of an open path. */
  None = 0,
  Straight = 1,
};

/** A point that a path is made from. */
struct Waypoint {
  proc::string key;
  /** Persistent, as a row's in a collection. */
  proc::PersistentId id;
  double x = 0, y = 0, z = 0;
};

/** What random ops draw from for a point: it follows from the key alone. */
proc::Hash128 waypoint_draw_key(std::string_view key);

/** Points with a run from each to the next. A closed path also has a run from the last point to the first. */
class Path : public proc::Object {
public:
  /** Nothing is checked. There is at least one point. */
  Path(const Vector<Waypoint> &points, bool closed);

  int size() const
  {
    return points_.size();
  }
  bool closed() const
  {
    return run_->whole(size() - 1) != int64_t(RunKind::None);
  }
  /** How many runs it has. Run i starts at point i. */
  int runs() const
  {
    return closed() ? size() : size() - 1;
  }
  /** The point at the end of a run. */
  int end(int run) const
  {
    return run + 1 < size() ? run + 1 : 0;
  }
  double x(int point) const
  {
    return x_->number(point);
  }
  double y(int point) const
  {
    return y_->number(point);
  }
  double z(int point) const
  {
    return z_->number(point);
  }
  std::string_view key(int point) const
  {
    return key_->text(point);
  }
  proc::PersistentId id(int point) const
  {
    return (*points_.ids())[point];
  }
  proc::Hash128 draw_key(int point) const
  {
    return (*points_.draw_keys())[point];
  }
  /** The same as a table with the columns `key`, `run`, `x`, `y` and `z`. `run` is the RunKind of the run that
   * starts at the point. */
  const proc::Collection &points() const
  {
    return points_;
  }
  int64_t bytes() const;

private:
  proc::Collection points_;
  /* the columns of points_ */
  const proc::Cells *key_, *run_, *x_, *y_, *z_;
};

/** Checks the points. Null, with a reason that names them by their keys, if there are fewer than two (three if the path
 * is closed), a key is empty or there twice, a coordinate is beyond kMaxCoordinate (corner_checks.h), or a run is
 * shorter than 1 cm in plan. */
proc::ObjectPtr make_path(Vector<Waypoint> points, bool closed, proc::string &why);

/** The ids of the points are the value's elements. */
proc::TypeFns path_fns();

/** Adds the types `curve`, `waypoint` and `station_spread`, and the ops curve.polyline, curve.stations, waypoint.add
 * and switch.curve. The table needs the types `coll` and `frame` first (add_collection_types() and add_frame_ops()). */
bool add_path_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
