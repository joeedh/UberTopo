/* The run from event to event, the faces, and the checks. */

#include "ubertopo/shape/skeleton/skeleton.h"

#include "ubertopo/shape/skeleton/wavefront.h"

#include <algorithm>

namespace ubertopo::shape {

/* ---- The run ---- */

static bool run(Wavefront &front, double until, Skeleton &out, const char *&why)
{
  const int parts = front.parts(), most_events = 20 * int(front.directions.size()) + 100;
  int standing = 0;
  for (int events = 0; front.rings.size() > 0; events++) {
    const double left = front.next_event();
    if (front.moved + left >= until || left > 1e200) {
      if (until > 1e200) {
        why = "the sides move on for ever";
        return false;
      }
      front.move(until - front.moved);
      return true;
    }
    standing = left > 0 ? 0 : standing + 1;
    if (standing > 5 || events > most_events) {
      why = "it doesn't come to an end";
      return false;
    }
    front.move(left);
    if (!front.join(why)) {
      return false;
    }
    if (out.fell_apart < 0 && front.parts() > parts) {
      out.fell_apart = front.moved;
    }
  }
  return true;
}

/* ---- The faces ---- */

/* Puts the edges of each face in order, from its own side on. Of several that go on from a node the last one is taken. */
static bool make_faces(const Vector<FaceEdge> &edges, Skeleton &out, const char *&why)
{
  Vector<Vector<FaceEdge>> of_side;
  of_side.resize(out.directions.size());
  for (const FaceEdge &e : edges) {
    of_side[e.side].append(e);
  }
  for (int side = 0; side < out.sides(); side++) {
    Vector<FaceEdge> &left = of_side[side];
    out.face_starts.append(int(out.face_nodes.size()));
    int at = side;
    do {
      int found = int(left.size()) - 1;
      while (found >= 0 && left[found].from != at) {
        found--;
      }
      if (found < 0) {
        why = "a face isn't closed";
        return false;
      }
      out.face_nodes.append(at);
      at = left[found].to;
      left.remove_at(found);
    } while (at != side);
    if (left.size() > 0) {
      why = "a face has more than one ring";
      return false;
    }
  }
  out.face_starts.append(int(out.face_nodes.size()));
  return true;
}

/* ---- The checks ---- */

/* Whether two edges of a face cross clearly, by more than a hundredth of a millimetre. */
static bool cross_clearly(PlaneVector a, PlaneVector b, PlaneVector c, PlaneVector d)
{
  constexpr double kClear = 1e-5, kShort = 1e-4;
  const double ab = length(b - a), cd = length(d - c);
  if (ab < kShort || cd < kShort) {
    return false;
  }
  const auto both_sides = [](double p, double q) {
    return (p > kClear && q < -kClear) || (p < -kClear && q > kClear);
  };
  return both_sides(cross(b - a, c - a) / ab, cross(b - a, d - a) / ab) &&
         both_sides(cross(d - c, a - c) / cd, cross(d - c, b - c) / cd);
}

static double ring_area(const Vector<PlaneVector> &ring)
{
  double area = 0;
  for (int i = 0; i < int(ring.size()); i++) {
    area += cross(ring[i], ring[(i + 1) % int(ring.size())]);
  }
  return area / 2;
}

/* What the outline covers less what is left: the area of all faces together. */
static double passed_area(const Outline &outline, const Skeleton &s)
{
  double area = 0;
  for (int ring = 0; ring < outline.rings(); ring++) {
    Vector<PlaneVector> points;
    for (int i = outline.starts[ring]; i < outline.starts[ring + 1]; i++) {
      points.append(s.nodes[i].at);
    }
    area += ring_area(points);
  }
  for (int ring = 0; ring + 1 < int(s.rest_starts.size()); ring++) {
    Vector<PlaneVector> points;
    for (int i = s.rest_starts[ring]; i < s.rest_starts[ring + 1]; i++) {
      points.append(s.rest[i].at);
    }
    area -= ring_area(points);
  }
  return area;
}

static bool check(const Outline &outline, const Skeleton &s, const char *&why)
{
  constexpr double kFlat = 1e-2, kArea = 1e-3;
  double area = 0, size = 0;
  for (const SkeletonNode &n : s.nodes) {
    size = std::max({size, std::fabs(n.at.x), std::fabs(n.at.y)});
  }
  /* a face that was stopped may be a strip without a width */
  const double rounding = 1e-12 * size * size, least = s.rest.size() > 0 ? -1e-6 - rounding : 0;
  for (int side = 0; side < s.sides(); side++) {
    Vector<PlaneVector> ring;
    for (const int node : s.face(side)) {
      ring.append(s.nodes[node].at);
      if (!(std::fabs(s.distance_to(side, ring.last()) - s.nodes[node].distance) <= kFlat)) {
        why = "a node isn't at its distance from a side";
        return false;
      }
    }
    const double face = ring_area(ring);
    if (!(face > least)) {
      why = "a face has no area";
      return false;
    }
    area += face;
    const int count = int(ring.size());
    for (int i = 0; i < count; i++) {
      for (int j = i + 2; j < count; j++) {
        if ((i > 0 || j < count - 1) && cross_clearly(ring[i], ring[i + 1], ring[j], ring[(j + 1) % count])) {
          why = "a face crosses itself";
          return false;
        }
      }
    }
  }
  if (!(std::fabs(area - passed_area(outline, s)) <= kArea + rounding)) {
    why = "the faces don't cover the outline";
    return false;
  }
  return true;
}

bool make_skeleton(const Outline &outline, const SkeletonOptions &options, Skeleton &out, const char *&why)
{
  out = Skeleton();
  for (int ring = 0; ring < outline.rings(); ring++) {
    for (int i = outline.starts[ring]; i < outline.starts[ring + 1]; i++) {
      const int next = i + 1 < outline.starts[ring + 1] ? i + 1 : outline.starts[ring];
      if (outline.points[i][0] == outline.points[next][0] && outline.points[i][1] == outline.points[next][1]) {
        why = "a side has no length";
        return false;
      }
    }
  }
  Wavefront front(outline, options.tolerance);
  if (!run(front, options.until, out, why)) {
    return false;
  }
  front.stop();
  out.reached = front.moved;
  out.nodes = std::move(front.nodes);
  out.directions = std::move(front.directions);
  for (const Vector<MovingCorner> &ring : front.rings) {
    out.rest_starts.append(int(out.rest.size()));
    for (const MovingCorner &c : ring) {
      out.rest.append(FrontCorner{c.at, c.in, c.out});
    }
  }
  out.rest_starts.append(int(out.rest.size()));
  return make_faces(front.edges, out, why) && check(outline, out, why);
}

} // namespace ubertopo::shape
