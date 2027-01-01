#pragma once

/** \file
 * Inside the corner solver: which ways there are to join the ring of planes. */

#include <memory>

#include "ubertopo/ops/chamfer/corner_meet.h"

namespace ubertopo::ops::corner_detail {

/** One valid way. Joined planes share a region. */
struct Found {
  Points points;
  Vector<Region> regions;
  /** The end face and the number of its plane, or -1 if there is none. */
  Region end_face;
  int end = -1;
};

/** Planes that are joined: each block is a list of planes of the ring, in order. Every plane is in one block. */
using Partition = Vector<Vector<int>>;

/**
 * Finds the points of a corner whose body is wholly convex or wholly concave. Each such point lies where three planes
 * meet, and no other plane cuts the point off. The ring may have any number of planes. Returns false if the corner
 * turns out to be neither convex nor concave.
 */
bool find_convex(const Ring &ring, Found &out);

/**
 * Where the edge across starts and ends if the chamfers of both parts of a straight edge lie in one plane. @p ray is one of
 * the four rays along the contact lines, and the result is the end on that line.
 */
V3 end_of_edge_across(const Ring &ring, int ray);

/** All ways, by trying every triangulation of the ring. For at most kMostCornerPlanes planes. */
class Search {
public:
  static constexpr int kNoEnd = -1, kAnyEnd = -2;

  explicit Search(const Ring &ring);
  ~Search();

  /** The valid ways that join exactly these planes: without an end face, with one in any plane, or in this one. */
  void run(const Partition &partition, int end, Vector<Found> &out);
  /** Every way to join planes that lie in one plane without crossing, those with the fewest joined first. */
  const Vector<Partition> &partitions() const
  {
    return partitions_;
  }
  const Vector<EndPlane> &ends() const
  {
    return ends_;
  }

private:
  struct Work;
  const Ring &ring_;
  Vector<Partition> partitions_;
  Vector<EndPlane> ends_;
  std::unique_ptr<Work> work_[2];

  Work &work(bool with_end);
  void list_partitions();
};

/** True if the faces, before anything is chamfered, touch only at the vertex and along their edges. */
bool faces_apart(const Ring &ring);

} // namespace ubertopo::ops::corner_detail
