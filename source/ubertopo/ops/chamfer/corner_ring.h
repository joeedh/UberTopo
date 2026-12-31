#pragma once

/** \file
 * Inside the corner solver: the ring of planes around a vertex. Distances are divided by the largest one, so that 1 is
 * the size of the corner. The ring starts at the face with the smallest id, wherever the input starts, so that the
 * result is the same to the last bit. */

#include <cmath>
#include <string>

#include "litestl/util/vector.h"
#include "ubertopo/ops/chamfer/corner.h"

namespace ubertopo::ops::corner_detail {

using litestl::util::Vector;

struct V3 {
  double x = 0, y = 0, z = 0;

  friend V3 operator+(V3 a, V3 b)
  {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
  }
  friend V3 operator-(V3 a, V3 b)
  {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
  }
  friend V3 operator*(double s, V3 a)
  {
    return {s * a.x, s * a.y, s * a.z};
  }
};
inline double dot(V3 a, V3 b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}
inline V3 cross(V3 a, V3 b)
{
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(V3 a)
{
  return std::sqrt(dot(a, a));
}

struct V2 {
  double x = 0, y = 0;

  friend V2 operator+(V2 a, V2 b)
  {
    return {a.x + b.x, a.y + b.y};
  }
  friend V2 operator-(V2 a, V2 b)
  {
    return {a.x - b.x, a.y - b.y};
  }
  friend V2 operator*(double s, V2 a)
  {
    return {s * a.x, s * a.y};
  }
};
inline double dot(V2 a, V2 b)
{
  return a.x * b.x + a.y * b.y;
}
inline double cross(V2 a, V2 b)
{
  return a.x * b.y - a.y * b.x;
}
inline double length(V2 a)
{
  return std::sqrt(dot(a, a));
}

/** The points with n . p = d, seen from the side of n, with x to the right and y up. */
struct Plane {
  V3 n;
  double d = 0;
  V3 x, y;
  /** The stand-in plane at a rim. Nothing is there, so nothing can cross it, and it can't lie wrong. */
  bool rim = false;

  double height(V3 p) const
  {
    return dot(n, p) - d;
  }
  V2 flat(V3 p) const
  {
    return {dot(x, p), dot(y, p)};
  }
};
Plane make_plane(V3 n, double d);

/** The line between two planes that are neighbours, far from the vertex. */
struct Ray {
  V3 dir;
  /** The point of the line that is closest to the vertex. */
  V3 at;
};

/** Neighbouring faces in one plane. They are solved as one. */
struct Group {
  /** Indices of the input's faces, counter-clockwise. */
  Vector<int> faces;
  /** The edges between them, as indices of Ring::rays: one less than there are faces. */
  Vector<int> inner;
  Vector<ident::PersistentId> inner_ids;
};

struct RingPlane {
  Plane plane;
  /** The group, or for a chamfer the index of the input's edge. */
  int source = 0;
  CornerPlane name;
};

/** On a lattice, points of a corner of size 1 that are farther apart than this never become one. */
inline constexpr double kMostMerge = 0.2;
/** Joining points moves some of them out of their planes. On a lattice, it may be by this many steps at most. */
inline constexpr double kMostOff = 3;

struct Ring {
  /** Counter-clockwise. Ray p lies between plane p and plane p + 1. */
  Vector<RingPlane> planes;
  /** One for each plane, then those inside groups. */
  Vector<Ray> rays;
  Vector<Group> groups;
  /** What the distances were divided by. */
  double unit = 1;
  /** Points closer than this are one. */
  double merge = 1e-9;
  /** Things closer than this touch. */
  double touch = 1e-11;
  /** The lattice's step in units, or 0. */
  double grid = 0;
  /** How far rounding can move things against each other. Outlines with strips narrower than this aren't used. 0 allows
   * them. */
  double rounding = 1e-9;
  /** 1 if every edge is convex, -1 if every edge is concave, seen from the fronts, else 0. */
  int bend = 0;
  /** ChamferCorner::square */
  bool square = false;

  int size() const
  {
    return int(planes.size());
  }
  /** True if the vertex is in the middle of a straight edge. */
  bool straight() const
  {
    return groups.size() == 2;
  }
  int next(int p) const
  {
    return p + 1 == size() ? 0 : p + 1;
  }
  int prev(int p) const
  {
    return p == 0 ? size() - 1 : p - 1;
  }
  /** True if the two lie in one plane and have their fronts on the same side. */
  bool same_plane(int p, int q) const;
  /** True if joining points has moved a corner of plane @p p too far away from it. */
  bool too_far(V3 at, int p) const
  {
    return grid > 0 && std::fabs(planes[p].plane.height(at)) > kMostOff * grid;
  }
};

/** What was wrong with the input. */
struct Refusal {
  CornerCode code = CornerCode::Ok;
  ident::PersistentId id;
  std::string message;
};

/** Checks the input and makes the ring. A corner in the middle of a straight edge has only two groups of faces. It is
 * refused unless @p straight is set. */
Refusal make_ring(const ChamferCorner &corner, Ring &ring, bool straight = false);

} // namespace ubertopo::ops::corner_detail
