#pragma once

/** \file
 * Inside the corner solver: the planes that an end face can lie in, and the points where three planes meet. */

#include <optional>

#include "ubertopo/ops/chamfer/corner_region.h"

namespace ubertopo::ops::corner_detail {

/** A plane for an end face. It goes through the vertex. */
struct EndPlane {
  Plane plane;
  CornerPlane name;
};

/** The planes of the corner's faces, facing either way, and those across the selected edges. Each only once. */
Vector<EndPlane> list_end_planes(const Ring &ring);

/** Three planes and their common point. */
struct Meeting {
  const Plane *plane[3];
  /** The volume that the normals of the three planes span. A smaller span gives a less exact point. */
  double span;
  V3 at;
};

/** Nothing if the planes have no common point that can be computed. */
std::optional<Meeting> meet_planes(const Plane &a, const Plane &b, const Plane &c);

/** Gives each meeting its point. Those with a large span are computed best, so they come first, and a later one that
 * could as well be at the same place joins them. @p ids gets the point of each meeting, in the order of @p all. */
void merge_meetings(const Ring &ring, const Vector<Meeting> &all, Points &points, Vector<int> &ids);

/** The points where three planes of a ring meet, or two of them and an end face. */
class Meetings {
public:
  Meetings(const Ring &ring, const Vector<EndPlane> &ends);

  const Points &points() const
  {
    return points_;
  }
  /** The common point of three planes of the ring, or -1. */
  int of(int i, int j, int k) const;
  /** The common point of an end face and two planes of the ring, or -1. */
  int of_end(int end, int i, int j) const
  {
    return with_end_[(end * n_ + i) * n_ + j];
  }
  /** True if some of them fall together. */
  bool merged() const
  {
    return merged_;
  }

private:
  int n_;
  Points points_;
  Vector<int> in_ring_, with_end_;
  bool merged_ = false;
};

} // namespace ubertopo::ops::corner_detail
