#pragma once

/* Which points of a grid's cells are in an area, a row of cells at a time. */

#include "ubertopo/shape/scatter/level_line.h"

namespace ubertopo::shape {

/** For cells of a grid that has a corner at the origin. Rows have to be asked for from below to above, and the columns of
 * a row from left to right. Rows and cells may be left out.
 *
 * The sides form closed outlines. A point is in the area if they go round it, however often: with the inside on the left
 * of each side that is what a profile means, and an area that lies over itself has no hole there.
 *
 * A side of the outline is only compared with points in cells that it may pass, and with those of the rows that it ends
 * in. For the others it is counted once, when the row has passed it. All decisions are exact. */
class AreaRows {
public:
  AreaRows(const Profile &area, double spacing) : AreaRows(sides_of(area), spacing) {}
  AreaRows(const Vector<LevelLine> &sides, double spacing);

  /** Row @p j: the points have y from j to j + 1 spacings, both included. */
  void start_row(int64_t j);

  enum class Cell : uint8_t { Outside, Inside, Unsure };
  /** What is known of the points in cell @p i of the row, x from i to i + 1 spacings. If Unsure, ask has_point(). */
  Cell start_cell(int64_t i);
  /** Whether a point of that cell is in the area or on a side of it. */
  bool has_point(double x, double y) const;

private:
  struct Side {
    double a[2], b[2], low[2], high[2];
  };
  /* A side in the current row. */
  struct InRow {
    int side;
    /* Before the first cell all of it is to the right. After the last, if it passes the whole row, all of it is to the
     * left. */
    int64_t first, last;
  };
  enum class Meets : uint8_t { No, Left, On };
  static Meets meet(const Side &s, double x, double y);
  /* What a side that is to the left counts for. */
  static int turn_of(const Side &s)
  {
    return s.b[1] > s.a[1] ? 1 : -1;
  }

  double spacing_;
  /* by low[1] */
  Vector<Side> sides_;
  int next_side_ = 0;
  /* Those that reach the current row, as places in sides_. */
  Vector<int> reaching_;
  /* The same by first, and those of them that points of the current cell are compared with. */
  Vector<InRow> row_;
  int next_in_row_ = 0;
  Vector<InRow> near_;
  /* Of the sides that were passed: those that go up less those that go down. */
  int turns_ = 0;
};

} // namespace ubertopo::shape
