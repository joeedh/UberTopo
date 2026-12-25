#pragma once

/* What an outline in the plane may look like: the checks behind the type `profile`, without keys and ids. */

#include "ubertopo/geom/coord.h"

#include "litestl/util/vector.h"

namespace ubertopo::shape {

using litestl::util::Vector;
using OutlinePoint = geom::Point<double>;

/** Closed rings of corners, one after the other. The first is the outer one, and the others are holes. Or one line of
 * corners, if it is open. */
struct Outline {
  /** z is 0. */
  Vector<OutlinePoint> points;
  /** Where each ring starts, and then the number of points. */
  Vector<int> starts;
  /** If not, there is one ring, and no side from its last corner to its first. */
  bool closed = true;

  int size() const
  {
    return int(points.size());
  }
  int rings() const
  {
    return int(starts.size()) - 1;
  }
  int ring_size(int ring) const
  {
    return starts[ring + 1] - starts[ring];
  }
};

/** What is wrong with an outline. */
struct OutlineFault {
  enum Kind : uint8_t {
    None,
    /** A ring, `a`, has fewer than three corners, or an open line fewer than two. */
    FewCorners,
    /** The side from corner `a` to the next one, `b`, is too short. */
    ShortSide,
    /** The sides that start at `a` and at `b` cross or touch. */
    Crossing,
    /** Corner `a` is too close to the side that starts at `b`. */
    Close,
    /** The ring `a` isn't inside the outer ring. */
    HoleOutside,
    /** The ring `a` is inside the hole `b`. */
    HoleInHole,
  };
  Kind kind = None;
  int a = 0, b = 0;
  /** ShortSide and Close: how far apart. */
  double distance = 0;
};

/** The first fault, or none. No side may be shorter than @p least, and no corner closer than that to a side which it
 * isn't an end of. Crossings and what is inside are decided exactly. The time grows with the square of the number of
 * corners. Coordinates are finite and of a size that the predicates take (geom::to_input()). */
OutlineFault check_outline(const Outline &outline, double least);

/** Whether a ring of an outline without faults runs counter-clockwise. Exact. */
bool runs_left(const Outline &outline, int ring);

} // namespace ubertopo::shape
