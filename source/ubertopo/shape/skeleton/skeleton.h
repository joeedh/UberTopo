#pragma once

/* The straight skeleton of an outline: all sides move to their left at the same speed, until nothing is left or up to a
 * distance. What a side passes over is its face. On a roof, each face forms the slope above its side, and the corner
 * paths form the ridges, hips and valleys. See docs/plans/2026-12-30-other-outlines.md, "The calculation". */

#include "ubertopo/shape/profile/outline.h"
#include "ubertopo/shape/skeleton/plane.h"

#include <span>

namespace ubertopo::shape {

/** More corners take too long: 256 take up to 0.2 s, and 512 took 4 s. The callers check it. */
inline constexpr int kMaxSkeletonCorners = 256;

/** What to try one after the other as SkeletonOptions::tolerance. The first one is right for nearly all outlines. */
inline constexpr double kSkeletonTolerances[] = {3e-4, 1e-6, 1e-4, 1e-5, 1e-3, 1e-7, 1e-9};

struct SkeletonOptions {
  /** Corners and sides that are within twice this distance when something happens are taken as one place, in metres. */
  double tolerance = kSkeletonTolerances[0];
  /** How far the sides move. Without a value, until nothing is left. */
  double until = 1e300;
};

/** A place where paths of corners begin, meet or end. */
struct SkeletonNode {
  PlaneVector at;
  /** How far the sides had moved when they were here. Multiplying the distance by the roof pitch gives the height above
   * the eaves. */
  double distance = 0;
};

/** A corner of what is left at SkeletonOptions::until. */
struct FrontCorner {
  PlaneVector at;
  /** The side of the outline that ends here, and the one that starts here. */
  int in = 0, out = 0;
};

struct Skeleton {
  /** Node i is corner i of the outline, for all its corners. The others follow. */
  Vector<SkeletonNode> nodes;
  /** The direction of each side, with the length 1. Side i starts at corner i. The side moves to left_of() it. */
  Vector<PlaneVector> directions;
  /** The nodes around each face, counter-clockwise, one face after the other: see face(). */
  Vector<int> face_nodes;
  Vector<int> face_starts;
  /** What is left, in rings that have it on their left, one after the other. Empty if nothing is left. */
  Vector<FrontCorner> rest;
  Vector<int> rest_starts;
  /** How far the sides moved: `until`, or where the last part vanished. */
  double reached = 0;
  /** Where the outline first was in more parts than at the beginning. Below 0 if it never was. */
  double fell_apart = -1;

  int sides() const
  {
    return int(directions.size());
  }
  /** The nodes of a side's face. The list starts with the side's own corner and then the next corner. */
  std::span<const int> face(int side) const
  {
    return std::span(face_nodes.data() + face_starts[side], size_t(face_starts[side + 1] - face_starts[side]));
  }
  /** How far a point is to the left of the line of a side. */
  double distance_to(int side, PlaneVector point) const
  {
    return dot(point - nodes[side].at, left_of(directions[side]));
  }
};

/** Calculates it and checks the result: every face is one closed ring that doesn't cross itself, its nodes are as far
 * from the side as they say, up to 1 cm, and all faces together have the area that was passed over.
 *
 * The outline is closed and has what moves inwards on its left: an outer ring runs counter-clockwise and holes run
 * clockwise. If all rings run the other way, everything around the outline is covered; then `until` is needed. The
 * outline has no faults of its own (check_outline()).
 *
 * False, with a reason for people who look for a fault here, if there is no good result with this tolerance. Then try
 * the next one of kSkeletonTolerances. The time grows with the third power of the number of corners. */
bool make_skeleton(const Outline &outline, const SkeletonOptions &options, Skeleton &out, const char *&why);

} // namespace ubertopo::shape
