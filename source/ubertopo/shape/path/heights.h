#pragma once

/* The heights of a path that has a profile: a smooth line through rows of a distance, a height and a grade
 * (docs/plans/2026-12-25-terrain-and-road/ops.md, "The road's line"). Each segment between two rows is a cubic curve
 * that matches the height and grade of both rows, so no other row affects the segment. */

#include "ubertopo/proc/nodes/columns/collection.h"

namespace ubertopo::shape {

using litestl::util::Vector;

/** The steepest that a profile can be: 25%. The rest is what rounding leaves. */
inline constexpr double kMostGrade = 0.25 + 1e-9;
/** The heights have to begin and end with the path, to 0.5 mm. */
inline constexpr double kEndTolerance = 0.0005;

struct HeightRow {
  /** Along the path, measured in plan, and the height there. Both in metres. */
  double distance = 0, height = 0;
  /** Metres up for each metre along the path. */
  double grade = 0;
};

/** The height from row @p a to row @p b, as c[0] + c[1] t + c[2] t^2 + c[3] t^3 at t metres behind @p a. */
void cubic_between(const HeightRow &a, const HeightRow &b, double c[4]);

/** Nothing, or at least two rows. Copies share them. */
class HeightLine {
public:
  HeightLine() = default;
  /** Nothing is checked, but that all numbers are finite. If not, the result is empty. */
  explicit HeightLine(const Vector<HeightRow> &rows);

  bool empty() const
  {
    return !cells_;
  }
  int size() const
  {
    return cells_ ? cells_->size() : 0;
  }
  HeightRow row(int i) const
  {
    return {cells_->number(i, 0), cells_->number(i, 1), cells_->number(i, 2)};
  }
  /** The height at a distance. At a row's distance, the function returns exactly the row's height. */
  double at(double distance) const;
  /** The rows as cells with three numbers each. */
  const proc::CellsPtr &cells() const
  {
    return cells_;
  }

private:
  proc::CellsPtr cells_;
};

/** Where a line of heights is steepest. */
struct Steepest {
  /** Without its sign. */
  double grade = 0;
  double distance = 0;
  /** The row behind which that is. */
  int row = 0;
};
Steepest steepest(const HeightLine &heights);
/** `the grade is 31.2% at the distance 412.5 m, and can't be more than 25%` */
proc::string grade_text(const Steepest &at);

/** Gives each row the grade that a parabola through it and its two neighbours has there. The first and the last row get
 * the grade of the straight line to their neighbour. */
void set_grades(Vector<HeightRow> &rows);

/** Whether the rows go from 0 to @p length, with at least 1 cm between two of them, nothing is beyond kMaxCoordinate
 * and nowhere is steeper than kMostGrade. */
bool check_heights(const HeightLine &heights, double length, proc::string &why);

} // namespace ubertopo::shape
