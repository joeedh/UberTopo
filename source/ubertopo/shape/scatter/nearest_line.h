#pragma once

/* The distance from the nearest of many lines. */

#include "ubertopo/shape/scatter/level_line.h"

namespace ubertopo::shape {

/** A tree of boxes round the lines. It only saves time: the result is the smallest of the distances from all lines, each
 * calculated alone, so neither the order of the lines nor the form of the tree changes a bit of it. */
class NearestLine {
public:
  explicit NearestLine(const Vector<LevelLine> &lines);

  /** The square of the distance, or @p most if that is smaller. */
  double square(LevelPoint p, double most) const;

private:
  struct Node {
    double low[2], high[2];
    /* A leaf holds lines [first, first + count). With count 0, the first child is the next node and second is the other. */
    int first = 0, count = 0;
    int second = 0;
  };
  struct Entry {
    LevelLine line;
    double middle[2];
    int number;
  };
  int build(Entry *entries, int first, int count);

  Vector<LevelLine, 1> lines_;
  Vector<Node, 1> nodes_;
};

} // namespace ubertopo::shape
