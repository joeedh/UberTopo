#pragma once

/** \file
 * Inside the corner solver: the ways to join a ring of planes, or a smaller ring that is left when planes are joined.
 *
 * Each way is a triangulation of a polygon whose corners are the planes. An end face is one more point inside the
 * polygon. Parts of a triangulation are made from smaller parts, and a part is dropped as soon as one of its faces isn't
 * simple or two of them touch. So few of all triangulations are ever completed. */

#include <memory>

#include "litestl/util/map.h"
#include "ubertopo/ops/chamfer/corner_meet.h"

namespace ubertopo::ops::corner_detail {

/** Outlines and pairs of outlines that were tested before. */
class Tested {
public:
  Tested(const Ring &ring, const Points &points, const Vector<EndPlane> &ends)
      : ring_(ring), points_(points), ends_(ends)
  {
  }

  /** The number of a chain. The same chain always gets the same one. */
  int chain(const Chain &c);
  const Chain &operator[](int chain) const
  {
    return chains_[chain];
  }
  /** The number of the region that has these chains, or -1 if it isn't simple. */
  int region(const Vector<int> &chains);
  /** The same for a region with one chain. */
  int region(int chain);
  const Region &operator()(int region) const
  {
    return shapes_[region]->region;
  }
  /** True if two regions have more in common than whole sides and corners. */
  bool meets(int a, int b);

private:
  struct Shape {
    Vector<int> chains;
    Region region;
    std::unique_ptr<Outline> outline; /* only if it is simple */
  };
  const Ring &ring_;
  const Points &points_;
  const Vector<EndPlane> &ends_;
  Vector<Chain> chains_;
  /** By the hash of a chain: the last one that has it. And for each chain the one before with the same hash. */
  litestl::util::Map<uint64_t, int> hashed_;
  Vector<int> same_hash_;
  /** For each chain: the region with this chain alone, -1 if it isn't simple, -2 if not looked at yet. */
  Vector<int> alone_;
  Vector<std::unique_ptr<Shape>> shapes_;
  /** For each chain: the last region with several chains that starts with it. And the one before that. */
  Vector<int> first_, next_;
  litestl::util::Map<uint64_t, bool> meets_;

  int make(const Vector<int> &chains);
};

/** A ring of planes. Corner t is a plane, or several joined ones, between ray l[t] and ray l[t + 1]. */
using Loop = Vector<int, 16>;

/** One way to join a loop: the chain of each corner, and the chain of the end face, or -1. */
struct Filling {
  Vector<int, 16> chains;
  int end = -1;

  friend bool operator==(const Filling &a, const Filling &b)
  {
    return a.end == b.end && std::equal(a.chains.begin(), a.chains.end(), b.chains.begin(), b.chains.end());
  }
};

/** Finds the ways to join one loop with at least three corners. */
class Filler {
public:
  Filler(Tested &tested, const Meetings &meetings, const Ring &ring, const Loop &loop);

  /** All ways without an end face. */
  void plain(Vector<Filling> &out);
  /** All ways with an end face in this plane. */
  void with_end(int end, Vector<Filling> &out);

private:
  /** A triangulation of the polygon that goes from corner a to corner a + width and straight back. */
  struct Part {
    /** The chains of the corners between the two. */
    Vector<int, 8> chains;
    /** The points at corner a from its side to a + 1 on, and those at the other end up to its side to the one before. */
    Vector<int, 8> at_a, at_b;
  };
  /** The way around an end face, while it is being made. */
  struct Walk {
    int end;
    Vector<int, 16> corners;
    /** The part after each corner, and the point where the end face meets this corner and the next one. */
    Vector<const Part *, 16> parts;
    Vector<int, 16> points;
    /** All chains so far, and the corners that they belong to. */
    Vector<int, 16> chains, owners;
    Vector<Filling> *out;
  };

  Tested &tested_;
  const Meetings &meetings_;
  const Ring &ring_;
  const Loop &loop_;
  int m_;
  Vector<Vector<Part>> parts_;
  Vector<bool> made_;

  int plane(int corner) const
  {
    return ring_.next(loop_[corner]);
  }
  /** False if the corner is a joined plane, which has more parts than this loop knows of. */
  bool whole(const Chain &c) const
  {
    return c.in < 0 || c.in == ring_.next(c.out);
  }
  int meet(int a, int b, int c) const
  {
    return meetings_.of(plane(a), plane(b), plane(c));
  }
  const Vector<Part> &parts(int a, int width);
  /** The chain of a corner, or -1 if its face isn't simple or touches one of @p others. */
  int chain(int corner, const Vector<int, 16> &pts, const int *others, int count);
  /** True if a chain's face, seen alone, doesn't touch those of the others. */
  bool fits(int chain, const int *others, int count);
  void walk(Walk &w);
  void close(Walk &w);
};

} // namespace ubertopo::ops::corner_detail
