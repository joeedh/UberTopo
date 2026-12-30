/* Moving the sides with make_skeleton(), then the exact corners, short sides, and the order of rings and pieces. */

#include "ubertopo/shape/skeleton/move_outline.h"

#include "ubertopo/shape/skeleton/skeleton.h"
#include "ubertopo/shape/units.h"

#include <algorithm>
#include <climits>

namespace ubertopo::shape {

namespace {

/* The line of a side after the move. */
struct Line {
  PlaneVector at, along;
};

/* A corner of the result, between the lines of two sides of the old outline. */
struct Joint {
  PlaneVector at;
  int before = 0, side = 0;
};

struct Ring {
  Vector<MovedCorner> corners;
  /* the hole that it was, or INT_MAX if it is new */
  int hole = INT_MAX;
};

} // namespace

/* How far a corner may move when a short side beside it is left out. */
constexpr double kMostShift = 0.05;
/* The calculation joins what is within a fraction of a millimetre, so an exact corner lies close to its corner. */
constexpr double kMostError = 0.01;

/* The outline around its first corner. If it moves outwards, all rings run the other way, so that what the sides move
 * into is on their left. @p side_of gets the old side of each new one. */
static Outline front_of(const Outline &outline, bool outwards, Vector<int> &side_of)
{
  Outline out;
  const OutlinePoint origin = outline.points[0];
  for (int ring = 0; ring < outline.rings(); ring++) {
    const int first = outline.starts[ring], size = outline.ring_size(ring);
    out.starts.append(first);
    for (int i = 0; i < size; i++) {
      const OutlinePoint &p = outline.points[outwards ? first + size - 1 - i : first + i];
      out.points.append(OutlinePoint(p[0] - origin[0], p[1] - origin[1], 0));
      side_of.append(outwards ? first + (2 * size - 2 - i) % size : first + i);
    }
  }
  out.starts.append(outline.size());
  return out;
}

static Vector<Line> moved_lines(const Outline &outline, double distance)
{
  Vector<Line> lines;
  const OutlinePoint origin = outline.points[0];
  for (int ring = 0; ring < outline.rings(); ring++) {
    for (int i = outline.starts[ring]; i < outline.starts[ring + 1]; i++) {
      const OutlinePoint &a = outline.points[i];
      const OutlinePoint &b = outline.points[i + 1 < outline.starts[ring + 1] ? i + 1 : outline.starts[ring]];
      const PlaneVector step{b[0] - a[0], b[1] - a[1]}, along = step * (1 / length(step));
      lines.append(Line{PlaneVector{a[0] - origin[0], a[1] - origin[1]} + left_of(along) * distance, along});
    }
  }
  return lines;
}

/* Where two lines meet. False if they are nearly parallel. On a line along an axis, all corners get the same bits. */
static bool meet(const Line &a, const Line &b, PlaneVector &out)
{
  const double turn = cross(a.along, b.along);
  if (std::fabs(turn) < 1e-6) {
    return false;
  }
  out = a.at + a.along * (cross(b.at - a.at, b.along) / turn);
  for (const Line *line : {&a, &b}) {
    out.x = line->along.x == 0 ? line->at.x : out.x;
    out.y = line->along.y == 0 ? line->at.y : out.y;
  }
  return true;
}

/* Leaves out the shortest side whose neighbours can meet instead. False if there is none. */
static bool leave_out_side(Vector<Joint> &ring, const Vector<Line> &lines)
{
  const int size = int(ring.size());
  if (size <= 3) {
    return false;
  }
  double least = kLeastLength - kNearly;
  int found = -1;
  PlaneVector at;
  for (int i = 0; i < size; i++) {
    const Joint &a = ring[i], &b = ring[(i + 1) % size];
    const Line &before = lines[a.before], &after = lines[b.side];
    PlaneVector p;
    if (length(b.at - a.at) >= least || !meet(before, after, p) || length(p - a.at) > kMostShift ||
        length(p - b.at) > kMostShift || dot(p - ring[(i + size - 1) % size].at, before.along) <= 0 ||
        dot(ring[(i + 2) % size].at - p, after.along) <= 0)
    {
      continue;
    }
    least = length(b.at - a.at);
    found = i;
    at = p;
  }
  if (found < 0) {
    return false;
  }
  Joint &next = ring[(found + 1) % size];
  next.at = at;
  next.before = ring[found].before;
  ring.remove_at(found);
  return true;
}

/* The rings of what is left, the way round that the old outline has. */
static Vector<Vector<Joint>> joints_of(const Skeleton &s, const Vector<int> &side_of, const Vector<Line> &lines,
                                       bool outwards)
{
  Vector<Vector<Joint>> rings;
  for (int r = 0; r + 1 < int(s.rest_starts.size()); r++) {
    const int first = s.rest_starts[r], size = s.rest_starts[r + 1] - first;
    Vector<Joint> ring;
    for (int i = 0; i < size; i++) {
      const FrontCorner &c = s.rest[outwards ? first + size - 1 - i : first + i];
      Joint j{c.at, side_of[outwards ? c.out : c.in], side_of[outwards ? c.in : c.out]};
      PlaneVector exact;
      if (meet(lines[j.before], lines[j.side], exact) && length(exact - j.at) <= kMostError) {
        j.at = exact;
      }
      ring.append(j);
    }
    while (leave_out_side(ring, lines)) {
    }
    rings.append(std::move(ring));
  }
  return rings;
}

/* The number of each corner's piece among all that are left of its side. */
static Vector<Ring> number_pieces(const Vector<Vector<Joint>> &rings, const Vector<Line> &lines, const Outline &outline)
{
  Vector<Ring> out;
  for (const Vector<Joint> &ring : rings) {
    Ring made;
    for (const Joint &j : ring) {
      const auto along = [&](const Joint &c) { return dot(c.at - lines[j.side].at, lines[j.side].along); };
      MovedCorner corner{OutlinePoint(j.at.x + outline.points[0][0], j.at.y + outline.points[0][1], 0), j.side, 0};
      for (const Vector<Joint> &other : rings) {
        for (const Joint &c : other) {
          corner.piece += &c != &j && c.side == j.side && along(c) < along(j);
        }
      }
      made.corners.append(corner);
      int from = 0;
      while (outline.starts[from + 1] <= j.side) {
        from++;
      }
      made.hole = from > 0 ? std::min(made.hole, from) : made.hole;
    }
    out.append(std::move(made));
  }
  return out;
}

static bool comes_before(const MovedCorner &a, const MovedCorner &b)
{
  return a.side != b.side ? a.side < b.side : a.piece < b.piece;
}

static bool is_outer(const Vector<Joint> &ring)
{
  double area = 0;
  for (int i = 1; i + 1 < int(ring.size()); i++) {
    area += cross(ring[i].at - ring[0].at, ring[i + 1].at - ring[0].at);
  }
  return area > 0;
}

MovedOutline move_outline(const Outline &outline, double distance)
{
  const bool outwards = distance < 0;
  MovedOutline out;
  Vector<int> side_of;
  const Outline front = front_of(outline, outwards, side_of);
  Skeleton s;
  out.fault = MovedOutline::NoResult;
  for (const double tolerance : kSkeletonTolerances) {
    const char *why = nullptr;
    if (make_skeleton(front, SkeletonOptions{tolerance, std::fabs(distance)}, s, why)) {
      out.fault = MovedOutline::None;
      break;
    }
  }
  if (out.fault != MovedOutline::None) {
    return out;
  }
  if (!outwards && s.fell_apart >= 0) {
    out.fault = MovedOutline::FallsApart;
    out.distance = s.fell_apart;
    return out;
  }
  if (s.rest.size() == 0) {
    out.fault = MovedOutline::NothingLeft;
    out.distance = s.reached;
    return out;
  }

  const Vector<Line> lines = moved_lines(outline, distance);
  const Vector<Vector<Joint>> joints = joints_of(s, side_of, lines, outwards);
  Vector<Ring> rings = number_pieces(joints, lines, outline);
  int outer = 0;
  for (int i = 0; i < int(rings.size()); i++) {
    if (is_outer(joints[i])) {
      rings[i].hole = 0;
      outer++;
    }
    Vector<MovedCorner> &corners = rings[i].corners;
    std::rotate(corners.begin(), std::min_element(corners.begin(), corners.end(), comes_before), corners.end());
  }
  if (outer != 1) {
    /* exactly where the last part vanishes, it is still there, without an area */
    const bool gone = outer == 0 && !outwards;
    out.fault = gone ? MovedOutline::NothingLeft : MovedOutline::NoResult;
    out.distance = gone ? s.reached : 0;
    return out;
  }
  std::sort(rings.begin(), rings.end(), [](const Ring &a, const Ring &b) {
    return a.hole != b.hole ? a.hole < b.hole : comes_before(a.corners[0], b.corners[0]);
  });
  for (const Ring &ring : rings) {
    out.starts.append(int(out.corners.size()));
    for (const MovedCorner &c : ring.corners) {
      out.corners.append(c);
    }
  }
  out.starts.append(int(out.corners.size()));
  return out;
}

} // namespace ubertopo::shape
