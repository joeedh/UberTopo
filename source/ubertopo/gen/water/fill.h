#pragma once

/* Which nodes of the fine grid a lake covers.
 *
 * Water goes from a node to its four neighbours, so every order in which nodes are visited gives the same lake. */

#include "ubertopo/gen/water/fine_grid.h"

namespace ubertopo::water {

/** A place in the space of the terrain, in steps. */
struct PlaceInSteps {
  double x = 0, y = 0;
};

/** The fine grid with the ground's heights and the lakes that were filled so far. Nodes are numbered row by row. */
class Filling {
public:
  /** @p marks are those of an earlier water on the same ground, or empty. */
  Filling(const terrain::Terrain &terrain, const FineGround &ground, Vector<uint16_t> marks);

  /** The wet node where a lake begins that has the @p level (in steps) at @p place: the nearest one within two gaps of
   * the fine grid from which a straight line to the place is under water. Among equally near nodes, the function picks
   * the first. It returns -1 if no node qualifies. The place has to be on the samples. */
  int start(PlaceInSteps place, double level) const;

  struct Filled {
    /** The lake that already has one of the nodes, or 0. Its nodes stay as they are. */
    int met = 0;
    /** The first node that both would have. */
    int met_at = -1;
    /** Whether a wet node lies on the edge of the tile or beyond it. */
    bool leaves = false;
  };
  Filled fill(int start, double level, int mark);

  struct Rim {
    /** In metres, a whole number of centimetres. */
    double level = 0;
    /** The highest node on the way out that stays as low as it can. */
    int node = -1;
  };
  /** The highest level at which a lake from @p place would not leave the tile. False if there is no such level, as the
   * water would run out at each at which the place is wet. */
  bool find_rim(PlaceInSteps place, double level, Rim &out) const;

  double height(int node) const
  {
    return heights_[node];
  }
  PlaceInSteps place(int node) const;
  const Vector<uint16_t> &marks() const
  {
    return marks_;
  }
  Vector<uint16_t> take_marks()
  {
    return std::move(marks_);
  }

private:
  /** On the edge of the tile, or beyond it. */
  bool is_outside(int node) const;
  /** The height that has to be crossed on the best way from @p start to the edge of the tile. */
  double way_out(int start, int &highest) const;

  const curves::Heightfield *field_;
  int rows_, columns_;
  /* the first and the last node of the tile, in rows and columns */
  int first_, last_row_, last_column_;
  Vector<double> heights_;
  Vector<uint16_t> marks_;
};

/** Two lakes with different levels that are too close (kLeastGap). */
struct CloseLakes {
  /** Their marks. The first one has the lower level. */
  int low = 0, high = 0;
  /** A node of the lower one, next to the other. */
  int node = -1;
  /** Gaps of the fine grid between the two, along x or along y, whichever are more. */
  int gaps = 0;
};
/** Finds the nearest pair, and of pairs that are equally near the one with the first node. False if there is none.
 * @p levels has the level of the mark n at n - 1. */
bool find_close_lakes(const Vector<uint16_t> &marks, int columns, const Vector<double> &levels, CloseLakes &out);

/** The nearest wet node of each sample, or -1 if there is none at all. Distances are those in plan. */
Vector<int> nearest_wet_nodes(const Vector<uint16_t> &marks, int fine_rows, int fine_columns);

/** The height of the water at each sample if all of it is lakes, as Water::surface() says. @p levels and the result are in steps. */
Vector<double> sample_levels(const Vector<uint16_t> &marks, int fine_rows, int fine_columns,
                             const Vector<double> &levels);

} // namespace ubertopo::water
