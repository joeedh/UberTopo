#pragma once

/* The value type `section`: an outline, or a line, that sweep moves along a path and revolve turns about an axis
 * (docs/plans/2026-12-24-barriers-and-power-lines/ops.md, "Sections"). Coordinates are doubles in metres. */

#include "ubertopo/proc/nodes/columns/collection.h"
#include "ubertopo/shape/profile/corner_checks.h"

namespace ubertopo::shape {

inline constexpr const char *kSectionType = "section";
/** The list type of section.make: a string `key`, the floats `x` and `y`, and a string `class`. */
inline constexpr const char *kSectionCornerType = "section_corner";

/** Corners of one section. sweep compares the sides with each other in some runs, which takes time that grows with the
 * square of their number. */
inline constexpr int kMaxSectionCorners = 256;

/** A corner that a section is made from. */
struct SectionCorner {
  proc::string key;
  /** Persistent, as a row's in a collection. */
  proc::PersistentId id;
  /** To the left of the path, or from the axis. */
  double x = 0;
  /** Up. */
  double y = 0;
  /** The class of the faces that the side from this corner to the next one makes. */
  proc::string name;
};

/** What random ops draw from for a corner: it follows from the key alone. */
proc::Hash128 section_corner_draw_key(std::string_view key);

/** Corners with a side from each to the next. A closed section also has one from the last corner to the first. The
 * corners stay in the order that the author gave them, in whichever direction that runs. */
class Section : public proc::Object {
public:
  /** Nothing is checked. There is at least one corner. */
  Section(const Vector<SectionCorner> &corners, bool closed);

  int size() const
  {
    return corners_.size();
  }
  bool closed() const
  {
    return side_->boolean(size() - 1);
  }
  /** How many sides it has. Side i starts at corner i. */
  int sides() const
  {
    return closed() ? size() : size() - 1;
  }
  /** The corner at the end of a side. */
  int end(int side) const
  {
    return side + 1 < size() ? side + 1 : 0;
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
  std::string_view name(int corner) const
  {
    return name_->text(corner);
  }
  proc::PersistentId id(int corner) const
  {
    return (*corners_.ids())[corner];
  }
  proc::Hash128 draw_key(int corner) const
  {
    return (*corners_.draw_keys())[corner];
  }
  /** The same as a table with the columns `class`, `key`, `side`, `x` and `y`. `side` says whether a side starts at the
   * corner. */
  const proc::Collection &corners() const
  {
    return corners_;
  }
  int64_t bytes() const;

private:
  proc::Collection corners_;
  /* the columns of corners_ */
  const proc::Cells *key_, *side_, *x_, *y_, *name_;
};

/** Checks the corners. Null, with a reason that names them by their keys, if there are too few or too many, a key is
 * empty or there twice, a coordinate is too large, or the sides are too short, too close to each other or cross
 * (check_outline()). */
proc::ObjectPtr make_section(Vector<SectionCorner> corners, bool closed, proc::string &why);

/** Whether the corners run counter-clockwise. The line between the ends of an open section closes it here. Exact. */
bool runs_left(const Section &section);

/** The ids of the corners are the value's elements. */
proc::TypeFns section_fns();

} // namespace ubertopo::shape
