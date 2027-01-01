#pragma once

/* The value type `curve`: a path through the world, along which posts, walls and wires are placed (docs/plans/
 * 2026-12-24-barriers-and-power-lines/ops.md, "Paths"), or the line of a road with bends and a profile (docs/plans/
 * 2026-12-25-terrain-and-road/ops.md, "The road's line"). Coordinates are doubles in metres. */

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/shape/path/bends.h"
#include "ubertopo/shape/path/heights.h"

namespace ubertopo::shape {

using litestl::util::Vector;

inline constexpr const char *kCurveType = "curve";
/** The list type of curve.polyline: a string `key`, and the floats `x`, `y` and `z`. */
inline constexpr const char *kWaypointType = "waypoint";
/** An enum: `exact` or `even` (curve.stations). */
inline constexpr const char *kSpreadType = "station_spread";
/** The list type of curve.alignment: a string `key`, and the floats `x`, `y`, `radius` and `transition`. */
inline constexpr const char *kBendPointType = "bend_point";

/** What the keys of the points at the beginning and at the end of a bend have behind the key of the bend. */
inline constexpr std::string_view kBendIn = "/in", kBendOut = "/out";

/** Names the kind of segment from one path point to the next. The numbers are part of the saved form. */
enum class RunKind : int64_t {
  /** Nothing: the last point of an open path. */
  None = 0,
  Straight = 1,
  /** A transition, an arc and a transition (bends.h). */
  Bend = 2,
};

/** A point that a path is made from. */
struct Waypoint {
  proc::string key;
  /** Persistent, as a row's in a collection. */
  proc::PersistentId id;
  double x = 0, y = 0, z = 0;
  /** That of the run which starts here, or none if that run is straight. */
  Bend bend = {};
};

/** What random ops draw from for a point: it follows from the key alone. */
proc::Hash128 waypoint_draw_key(std::string_view key);

/** Points with a run from each to the next. A closed path also has a run from the last point to the first. It has
 * neither bends nor a profile.
 *
 * A path without bends has no columns for them, and one without a profile saves nothing about it: such a path has the
 * hash and the bytes that it had before there were any (PD-017). */
class Path : public proc::Object {
public:
  /** Nothing is checked. There is at least one point. */
  Path(const Vector<Waypoint> &points, bool closed, HeightLine heights = HeightLine());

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
  bool has_bends() const
  {
    return radius_;
  }
  /** Of a run. It is empty for a straight one. */
  Bend bend(int run) const
  {
    return radius_ ? Bend{radius_->number(run), transition_->number(run), turn_->number(run)} : Bend();
  }
  /** The key of a bend, which is that of its end without `/out`. */
  std::string_view bend_key(int run) const
  {
    const std::string_view out = key(end(run));
    return out.substr(0, out.size() - kBendOut.size());
  }
  /** The profile: the heights between the points, and at them. Without one, a height follows the straight line between
   * two points. */
  const HeightLine &heights() const
  {
    return heights_;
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
  /** The same as a table with the columns `key`, `run`, `x`, `y` and `z`, but for the profile. `run` is the RunKind of
   * the run that starts at the point. With bends it also has `radius`, `transition` and `turn`, which are 0 for the
   * other runs. */
  const proc::Collection &points() const
  {
    return points_;
  }
  int64_t bytes() const;

private:
  proc::Collection points_;
  /* the columns of points_ */
  const proc::Cells *key_, *run_, *x_, *y_, *z_;
  /* null without bends */
  const proc::Cells *radius_, *transition_, *turn_;
  HeightLine heights_;
};

/** Checks the points. Null, with a reason that names them by their keys, if there are fewer than two (three if the path
 * is closed), a key is empty or there twice, a coordinate is beyond kMaxCoordinate (corner_checks.h), or a run is
 * shorter than 1 cm in plan. Beside a bend, a run can be as short as a step (units.h).
 *
 * A bend has to end where its radius, its transition and its turn lead, and the line can't have a corner where a bend
 * begins or ends. The profile has to go from 0 to the length of the path. It replaces the heights of the points. */
proc::ObjectPtr make_path(Vector<Waypoint> points, bool closed, proc::string &why, HeightLine heights = HeightLine());

/** The points that a path is made from. */
Vector<Waypoint> waypoints_of(const Path &path);

/** The ids of the points are the value's elements. */
proc::TypeFns path_fns();

/** Adds the types `curve`, `waypoint`, `station_spread` and `bend_point`, and the ops curve.polyline, curve.stations,
 * curve.chords, curve.alignment, curve.profile, curve.raise, waypoint.add, bend_point.add and switch.curve. The table
 * needs the types `coll`, `column` and `frame` first (add_collection_types() and add_frame_ops()). */
bool add_path_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
