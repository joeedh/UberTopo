#pragma once

/** \file
 * Inside the corner solver: faces that go on forever, as outlines in their plane, and the tests whether they are simple
 * and don't touch each other. Outlines go to infinity along the rays of the ring, so nothing depends on how far away a
 * cut-off would be. */

#include "ubertopo/ops/chamfer/corner_ring.h"

namespace ubertopo::ops::corner_detail {

/** The corners of a solution. Places that fall together are one point. */
struct Points {
  Vector<V3> at;

  /** The point at @p p, new if there is none. */
  int add(const Ring &ring, V3 p);
  bool same(const Ring &ring, V3 p, V3 q) const;
};

/** A part of an outline: in along the ray `in`, through the points, out along the ray `out`. The face is on the left.
 * There is at least one point.
 *
 * An end face has no rays: its last point is followed by the first. Both rays are then -1 - e for the end plane e. */
struct Chain {
  int in = 0, out = 0;
  Vector<int, 8> pts;

  bool closed() const
  {
    return in < 0;
  }
  /** The number of sides between two points. */
  int sides() const
  {
    return int(pts.size()) - (closed() ? 0 : 1);
  }
  int last() const
  {
    return pts[int(pts.size()) - 1];
  }
  /** The point at the end of side i, which starts at point i. */
  int after(int i) const
  {
    return pts[i + 1 == int(pts.size()) ? 0 : i + 1];
  }

  friend bool operator==(const Chain &a, const Chain &b)
  {
    return a.in == b.in && a.out == b.out && std::equal(a.pts.begin(), a.pts.end(), b.pts.begin(), b.pts.end());
  }
};

/** One face, or several joined ones. */
struct Region {
  Plane plane;
  /** The planes of the ring that it is made of. Chain i goes from member i to member i + 1. */
  Vector<int> members;
  Vector<Chain> chains;
};

/** One edge of an outline, from point a to point b. The edge is a ray if either a or b is -1. */
struct Side {
  int a = -1, b = -1;
  int ray = -1;
  /** The finite end, or a, and the direction from there. */
  V2 p, u;
  double len = 0;

  bool same_edge(const Side &s) const
  {
    return ray >= 0 ? ray == s.ray : s.ray < 0 && ((a == s.a && b == s.b) || (a == s.b && b == s.a));
  }
  bool has(int point) const
  {
    return point >= 0 && (a == point || b == point);
  }
};

/** A region made ready for the tests. */
class Outline {
public:
  Outline(const Ring &ring, const Points &points, const Region &region);

  /** True if no two sides touch, except neighbours at their common point, and no side runs back along the one before. */
  bool simple() const;
  /** Where a point of the plane is: 0 outside, 1 on a side (@p side says on which), 2 inside. */
  int where(V2 x, int *side = nullptr) const;
  /** True if the two outlines have more in common than whole sides and corners. */
  bool meets(const Outline &o) const;
  /** The segment between two corners lies inside and touches nothing else. */
  bool clear(int from, int to) const;

  const Vector<Side> &sides() const
  {
    return sides_;
  }
  const Plane &plane() const
  {
    return plane_;
  }
  double tolerance(V2 x) const
  {
    return ring_->touch * std::max(1.0, std::max(std::fabs(x.x), std::fabs(x.y)));
  }

private:
  const Ring *ring_;
  const Points *points_;
  Plane plane_;
  Vector<Side> sides_;
  /** A direction in which the face goes on forever. */
  V2 open_;
  /** For a chamfer, `open_` runs along its two contact lines, and these are their places across it. */
  bool strip_ = false;
  double right_ = 0, left_ = 0;
  /** An end face, which ends everywhere. */
  bool closed_ = false;
  /** True for an end face, or for a one-part face whose angle at infinity is less than 180 degrees. */
  bool narrow_ = false;

  double across(V2 x) const
  {
    return cross(open_, x);
  }
  bool meets_in_plane(const Outline &o) const;
  bool shared_near(const Outline &o, V3 x, double angle) const;
};

/** The distance from a point to a side. */
double distance(V2 x, const Side &s);
/** True if two sides cross or come closer than @p touch. */
bool touching(const Side &s, const Side &t, double touch);

/** True if the faces around every point form one fan, and every side has a face on both sides. */
bool one_fan_each(const Vector<Region> &regions, int points);

} // namespace ubertopo::ops::corner_detail
