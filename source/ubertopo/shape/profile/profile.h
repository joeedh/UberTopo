#pragma once

/* The value type `profile`: an outline with holes, from which walls are made (docs/plans/2026-12-24-simple-building/
 * ops.md, "Outlines"). Coordinates are doubles in metres and are not on the grid. */

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/shape/profile/corner_checks.h"

namespace ubertopo::shape {

inline constexpr const char *kProfileType = "profile";
/** The list type of profile.make: a string `key`, the floats `x` and `y`, and an int `ring`, 0 for the outer one. */
inline constexpr const char *kCornerType = "corner";
/** The list type of profile.pick, a table with the corners of many outlines: the strings `key`, `outline` (which one the
 * corner belongs to) and `corner` (its key in the profile), then `x`, `y` and `ring` as in `corner`. */
inline constexpr const char *kOutlineCornerType = "outline_corner";

/** Corners of one profile. Checking an outline takes time that grows with the square of their number. */
inline constexpr int kMaxCorners = 4096;
/** A corner that a profile is made from. */
struct Corner {
  proc::string key;
  /** Persistent, as a row's in a collection. */
  proc::PersistentId id;
  double x = 0, y = 0;
  int64_t ring = 0;
};

/** What random ops draw from for a corner: it follows from the key alone. */
proc::Hash128 corner_draw_key(std::string_view key);

/** The rings one after the other, the outer one first. That one runs counter-clockwise and the holes clockwise, so the
 * inside is always on the left of a side. Side i starts at corner i. */
class Profile : public proc::Object {
public:
  /** @p corners are sorted by ring, and the rings are numbered from 0 without gaps. Nothing is checked. */
  explicit Profile(const Vector<Corner> &corners);

  int size() const
  {
    return corners_.size();
  }
  int rings() const
  {
    return int(starts_.size()) - 1;
  }
  /** The first corner of a ring; of rings(), the number of all corners. */
  int start(int ring) const
  {
    return starts_[ring];
  }
  int ring(int corner) const
  {
    return int(ring_->whole(corner));
  }
  /** The next corner of the same ring. */
  int next(int corner) const
  {
    const int end = starts_[ring(corner) + 1];
    return corner + 1 < end ? corner + 1 : starts_[ring(corner)];
  }
  double x(int corner) const
  {
    return x_->number(corner);
  }
  double y(int corner) const
  {
    return y_->number(corner);
  }
  std::string_view key(int corner) const
  {
    return key_->text(corner);
  }
  proc::PersistentId id(int corner) const
  {
    return (*corners_.ids())[corner];
  }
  proc::Hash128 draw_key(int corner) const
  {
    return (*corners_.draw_keys())[corner];
  }
  /** The same as a table with the columns `key`, `ring`, `x` and `y`. */
  const proc::Collection &corners() const
  {
    return corners_;
  }
  int64_t bytes() const;

private:
  proc::Collection corners_;
  Vector<int> starts_;
  /* the columns of corners_ */
  const proc::Cells *key_, *ring_, *x_, *y_;
};

/** Checks the corners and turns the rings. They are sorted by ring, and the rings are numbered from 0 without gaps. A
 * ring that has to be turned keeps its first corner. Null, with a reason that names the corners by their keys, if a key
 * is empty or there twice, a coordinate is too large, or the outline has a fault (check_outline()). */
proc::ObjectPtr make_profile(Vector<Corner> corners, proc::string &why);

/** The ids of the corners are the value's elements. */
proc::TypeFns profile_fns();

/** Adds the types `profile`, `corner` and `outline_corner`, and the ops profile.make, profile.pick, profile.rect,
 * frame.fit, profile.inset, corner.add and outline_corner.add. The table needs the types `coll` and `frame` first (add_collection_types() and add_frame_ops()). */
bool add_profile_ops(proc::OpTable &table, proc::string &why);

} // namespace ubertopo::shape
