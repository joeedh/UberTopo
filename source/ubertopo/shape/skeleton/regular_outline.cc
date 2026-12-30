#include "ubertopo/shape/skeleton/regular_outline.h"

#include "ubertopo/shape/skeleton/plane.h"
#include "ubertopo/shape/units.h"

#include <algorithm>

namespace ubertopo::shape {

/* How far the end of a side may be beside a direction, and a side beside a line, to count as the same. */
constexpr double kSameDirection = 2.5 * kStep, kSameLine = 3 * kStep;
/* A corner that would move further stays. */
constexpr double kMostMove = 40 * kStep;

namespace {

struct Side {
  PlaneVector from, along;
  double length = 0;
  /* a direction, and whether the side is square to it */
  int direction = -1;
  bool square = false;
  int line = -1;
};

/* All points p with cross(d, p) == offset, where d is the direction or the one square to it. */
struct Line {
  int direction = 0;
  bool square = false;
  double offset = 0;
};

} // namespace

static Vector<Side> sides_of(const Outline &outline)
{
  Vector<Side> sides;
  for (int ring = 0; ring < outline.rings(); ring++) {
    const int first = outline.starts[ring], size = outline.ring_size(ring);
    for (int i = 0; i < size; i++) {
      const OutlinePoint &p = outline.points[first + i], &q = outline.points[first + (i + 1) % size];
      Side side;
      side.from = PlaneVector{p[0], p[1]};
      side.along = PlaneVector{q[0], q[1]} - side.from;
      side.length = length(side.along);
      side.along = side.along * (1 / side.length);
      sides.append(side);
    }
  }
  return sides;
}

Outline regular_outline(const Outline &outline)
{
  Vector<Side> sides = sides_of(outline);
  /* the longest sides come first, as rounding turns them the least */
  Vector<int> order;
  for (int i = 0; i < int(sides.size()); i++) {
    order.append(i);
  }
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return sides[a].length > sides[b].length; });

  Vector<PlaneVector> directions;
  Vector<Line> lines;
  const auto direction_of = [&](int direction, bool square) {
    return square ? left_of(directions[direction]) : directions[direction];
  };
  for (const int i : order) {
    Side &side = sides[i];
    const auto fits = [&](int direction, bool square) {
      return std::fabs(cross(side.along, direction_of(direction, square))) * side.length <= kSameDirection;
    };
    for (int k = 0; k < int(directions.size()) && side.direction < 0; k++) {
      if (fits(k, false) || fits(k, true)) {
        side.direction = k;
        side.square = !fits(k, false);
      }
    }
    if (side.direction < 0) {
      side.direction = int(directions.size());
      directions.append(side.along);
    }
    const PlaneVector middle = side.from + side.along * (side.length / 2);
    const double offset = cross(direction_of(side.direction, side.square), middle);
    for (int k = 0; k < int(lines.size()) && side.line < 0; k++) {
      const Line &line = lines[k];
      const bool parallel = line.direction == side.direction && line.square == side.square;
      if (parallel && std::fabs(line.offset - offset) <= kSameLine) {
        side.line = k;
      }
    }
    if (side.line < 0) {
      side.line = int(lines.size());
      lines.append(Line{side.direction, side.square, offset});
    }
  }

  Outline out = outline;
  for (int ring = 0; ring < outline.rings(); ring++) {
    const int first = outline.starts[ring], size = outline.ring_size(ring);
    for (int i = 0; i < size; i++) {
      const Line &before = lines[sides[first + (i + size - 1) % size].line], &after = lines[sides[first + i].line];
      const PlaneVector a = direction_of(before.direction, before.square);
      const PlaneVector b = direction_of(after.direction, after.square);
      const double turn = cross(a, b);
      if (std::fabs(turn) <= 1e-3) {
        continue;
      }
      const PlaneVector meet = (a * after.offset - b * before.offset) * (1 / turn);
      if (length(meet - sides[first + i].from) < kMostMove) {
        out.points[first + i] = OutlinePoint(meet.x, meet.y, 0);
      }
    }
  }
  return out;
}

} // namespace ubertopo::shape
