#pragma once

/* Where the lines along a road cross the outline of a tile. */

#include "ubertopo/gen/road/fit/road_frame.h"

namespace ubertopo::road {

/** Which of a number of places along a line are in the tile. */
struct InTile {
  /** The first and the last one. -1 if there is none. */
  int first = -1, last = -1;
  /** If some samples between `first` and `last` are outside, these are the last sample before the outside ones and the
   * first sample after them. */
  int left_at = -1, back_at = -1;
};

/** @p place gives the place with a number. */
template <typename Place_> InTile places_in_tile(const TileEdge &tile, int count, Place_ &&place)
{
  InTile out;
  bool was_inside = false;
  for (int i = 0; i < count; i++) {
    const bool inside = tile.holds(place(i));
    if (inside && !was_inside && out.first >= 0 && out.left_at < 0) {
      out.left_at = out.last;
      out.back_at = i;
    }
    if (inside) {
      out.first = out.first < 0 ? i : out.first;
      out.last = i;
    }
    was_inside = inside;
  }
  return out;
}

/** Returns the first place outside the tile between a place inside and a place outside. The result is so close to the
 * outline that rounding it to a whole step puts it on the outline. */
template <typename Place_> double cross_edge(const TileEdge &tile, double inside, double outside, Place_ &&place)
{
  for (int i = 0; i < 80; i++) {
    const double middle = 0.5 * (inside + outside);
    (tile.holds(place(middle)) ? inside : outside) = middle;
  }
  return outside;
}

/** The corners of the tile strictly between two places on its outline, counterclockwise from the one to the other. */
Vector<Place> corners_between(const TileEdge &tile, Place from, Place to);

} // namespace ubertopo::road
