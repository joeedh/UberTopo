#pragma once

/* The ground at the nodes of the fine grid of a water, and between them. All heights are in steps.
 *
 * The weights of the smooth surface are exact numbers at these nodes, and a node that two cells share gets the same bits
 * from both. Nothing here needs more than + - * / of doubles, so the results have the same bits on every machine. */

#include "ubertopo/gen/water/water.h"

namespace ubertopo::water {

/** A cell of the fine grid at the shore is divided into this many parts along each side. */
inline constexpr int kParts = 8;

/** A place is wet if the ground is at least this much below the level, in steps: about 10^-10 m. Heights from this file
 * and from HeightfieldView differ by less through rounding, so ground that was made exactly as high as the level is dry
 * in all of them. */
inline constexpr double kWetBelow = 0x1p-20;

class FineGround {
public:
  /** Copies the samples of @p field, with one more row and column on each side (Heightfield::ghost). */
  explicit FineGround(const curves::Heightfield &field);

  int fine_rows() const
  {
    return (rows_ - 1) * kFine + 1;
  }
  int fine_columns() const
  {
    return (columns_ - 1) * kFine + 1;
  }
  /** The heights of all nodes, row by row. */
  Vector<double> heights() const;
  /** The heights at the corners of the kParts x kParts parts of a fine cell, first by row. */
  void parts(int row, int column, double out[kParts + 1][kParts + 1]) const;
  /** The mean height over a fine cell, exact but for rounding. */
  double mean(int row, int column) const;
  /** In the fine cells of the cell between samples (row, column) to (row + 1, column + 1), the ground is nowhere farther
   * than this from the bilinear surface through the four corners of the fine cell. */
  double most_bend(int row, int column) const;

private:
  double sample(int row, int column) const
  {
    return samples_[(row + 1) * (columns_ + 2) + column + 1];
  }

  int rows_ = 0, columns_ = 0;
  Vector<double> samples_;
};

} // namespace ubertopo::water
