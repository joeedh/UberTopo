#pragma once

/* The outline of a tile seen from above, and places on it. Everything is in steps, with the origin in the middle. */

#include "ubertopo/gen/terrain/ground_body.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::road {

using litestl::util::string;
using litestl::util::Vector;

struct Place {
  double x = 0, y = 0;
};

inline double distance_of(Place a, Place b)
{
  const double x = b.x - a.x, y = b.y - a.y;
  return std::sqrt(x * x + y * y);
}

/** The sides are those of terrain::TileSide. Seen from above they go counterclockwise. */
class TileEdge {
public:
  /** In whole steps. */
  TileEdge(double half_x, double half_y) : x_(half_x), y_(half_y) {}

  bool holds(Place p) const
  {
    return std::fabs(p.x) < x_ && std::fabs(p.y) < y_;
  }
  bool beyond_x(Place p) const
  {
    return !(std::fabs(p.x) < x_);
  }
  bool beyond_y(Place p) const
  {
    return !(std::fabs(p.y) < y_);
  }
  /** How far a place is from the outline, if it is inside. */
  double depth(Place p) const
  {
    return std::min(x_ - std::fabs(p.x), y_ - std::fabs(p.y));
  }
  /** The side that is closest. */
  int side_of(Place p) const
  {
    const double off[terrain::kSides] = {std::fabs(p.y + y_), std::fabs(x_ - p.x), std::fabs(y_ - p.y),
                                         std::fabs(p.x + x_)};
    int out = 0;
    for (int i = 1; i < terrain::kSides; i++) {
      out = off[i] < off[out] ? i : out;
    }
    return out;
  }
  /** The corner where a side begins. */
  Place corner(int side) const
  {
    return {side == terrain::kSouth || side == terrain::kWest ? -x_ : x_,
            side == terrain::kSouth || side == terrain::kEast ? -y_ : y_};
  }
  /** Where the corner is, along the outline from the south-west corner. */
  double corner_at(int side) const
  {
    return side == 0 ? 0 : side == 1 ? 2 * x_ : side == 2 ? 2 * x_ + 2 * y_ : 4 * x_ + 2 * y_;
  }
  /** The length of the outline. */
  double length() const
  {
    return 4 * x_ + 4 * y_;
  }
  /** Where a place on the outline is along it. */
  double along(Place p) const
  {
    const int side = side_of(p);
    const Place from = corner(side);
    const bool along_x = side == terrain::kSouth || side == terrain::kNorth;
    return corner_at(side) + std::fabs(along_x ? p.x - from.x : p.y - from.y);
  }
  /** The place in whole steps, not beyond the outline. */
  Place on_grid(Place p) const
  {
    return {std::clamp(std::round(p.x), -x_, x_) + 0.0, std::clamp(std::round(p.y), -y_, y_) + 0.0};
  }

private:
  double x_ = 0, y_ = 0;
};

} // namespace ubertopo::road
