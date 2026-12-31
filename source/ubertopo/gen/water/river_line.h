#pragma once

/* The line of a river: which place of it is nearest to a place on the ground, and how high the water is there. All
 * lengths are in metres. */

#include "ubertopo/gen/terrain/terrain.h"
#include "ubertopo/shape/path/measured.h"

namespace ubertopo::water {

using litestl::util::Vector;

/** The place of the line that is nearest to another one. */
struct RiverPlace {
  /** The square of the distance in plan. HUGE_VAL if the line is farther away than RiverLine was told to look. */
  double square = HUGE_VAL;
  /** From the start of the line. */
  double along = 0;
  /** The height of the line there. */
  double height = 0;
  /** Whether the other place is on the left, seen downstream. */
  bool left = false;

  bool found() const
  {
    return square != HUGE_VAL;
  }
};

/** Bends are taken as straight pieces of at most half a metre. Of several places that are equally near, the first one
 * along the line counts. */
class RiverLine {
public:
  /** Finds places up to @p farthest from the line. @p along has to stay as long as this. */
  RiverLine(const terrain::Terrain &terrain, const shape::Measured &along, double farthest);

  /** For a place on the samples. */
  RiverPlace nearest(double x, double y) const;

  const shape::Measured &along() const
  {
    return along_;
  }

private:
  struct Piece {
    int run = 0;
    double from = 0, to = 1;
    /* where it starts, its direction and its length */
    double x = 0, y = 0, ux = 0, uy = 0, length = 0;
  };
  static double square_to(const Piece &piece, double x, double y, double &on);
  /* Calls @p visit(cell, square) for the cells between samples whose middles are up to a distance from the piece. */
  template <typename Visit> void each_cell(const Piece &piece, double most, Visit &&visit) const;

  const shape::Measured &along_;
  double x0_, y0_, gap_, farthest_;
  int rows_, columns_; /* cells between samples */
  Vector<Piece> pieces_;
  /* For each cell where its pieces begin in near_: all that can be the nearest one of a place in the cell. */
  Vector<int> starts_, near_;
};

} // namespace ubertopo::water
