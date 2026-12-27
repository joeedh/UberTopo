#include "ubertopo/shape/profile/outline.h"

#include "ubertopo/geom/predicates.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::shape {

/* The projection that keeps (x, y), see geom/predicates.h. */
constexpr int kAlongZ = 2;

namespace {

/* The side that starts at corner `from`. */
struct Side {
  int from = 0, to = 0;
  double low[2], high[2];
};

} // namespace

static Vector<Side> sides_of(const Outline &outline)
{
  Vector<Side> sides;
  for (int ring = 0; ring < outline.rings(); ring++) {
    for (int i = outline.starts[ring]; i < outline.starts[ring + 1] - (outline.closed ? 0 : 1); i++) {
      Side s;
      s.from = i;
      s.to = i + 1 < outline.starts[ring + 1] ? i + 1 : outline.starts[ring];
      for (int c = 0; c < 2; c++) {
        const double a = outline.points[s.from][c], b = outline.points[s.to][c];
        s.low[c] = std::min(a, b);
        s.high[c] = std::max(a, b);
      }
      sides.append(s);
    }
  }
  return sides;
}

static double length(const OutlinePoint &a, const OutlinePoint &b)
{
  const double x = b[0] - a[0], y = b[1] - a[1];
  return std::sqrt(x * x + y * y);
}

/* Of a point to a side whose length isn't 0. */
static double distance(const OutlinePoint &p, const OutlinePoint &a, const OutlinePoint &b)
{
  const double x = b[0] - a[0], y = b[1] - a[1];
  const double along = ((p[0] - a[0]) * x + (p[1] - a[1]) * y) / (x * x + y * y);
  const double t = std::min(std::max(along, 0.0), 1.0);
  const double dx = p[0] - (a[0] + t * x), dy = p[1] - (a[1] + t * y);
  return std::sqrt(dx * dx + dy * dy);
}

/* Two sides that follow each other share a corner, so for them only an overlap is a fault. */
static bool cross(const Outline &outline, const Side &a, const Side &b)
{
  for (int c = 0; c < 2; c++) {
    if (a.high[c] < b.low[c] || b.high[c] < a.low[c]) {
      return false;
    }
  }
  const auto &p = outline.points;
  const geom::SegIsect how = geom::segments_intersect_proj<double>(p[a.from], p[a.to], p[b.from], p[b.to], kAlongZ);
  const bool neighbours = a.to == b.from || b.to == a.from;
  return neighbours ? how == geom::SegIsect::Overlap : how != geom::SegIsect::None;
}

/* Whether the first corner of @p ring is inside the ring @p other. The two don't meet. */
static bool is_inside(const Outline &outline, int ring, int other)
{
  const uint32_t ends[2] = {0, uint32_t(outline.ring_size(other))};
  const geom::PolyView<double> area{std::span(outline.points.data() + outline.starts[other], ends[1]), ends};
  return geom::point_in_poly_proj<double>(outline.points[outline.starts[ring]], area, kAlongZ) ==
         geom::PointClass::Inside;
}

OutlineFault check_outline(const Outline &outline, double least)
{
  for (int ring = 0; ring < outline.rings(); ring++) {
    if (outline.ring_size(ring) < (outline.closed ? 3 : 2)) {
      return {OutlineFault::FewCorners, ring};
    }
  }
  const Vector<Side> sides = sides_of(outline);
  for (const Side &s : sides) {
    const double d = length(outline.points[s.from], outline.points[s.to]);
    if (d < least) {
      return {OutlineFault::ShortSide, s.from, s.to, d};
    }
  }
  for (int i = 0; i < int(sides.size()); i++) {
    for (int j = i + 1; j < int(sides.size()); j++) {
      if (cross(outline, sides[i], sides[j])) {
        return {OutlineFault::Crossing, sides[i].from, sides[j].from};
      }
    }
  }
  for (int i = 0; i < outline.size(); i++) {
    const OutlinePoint &p = outline.points[i];
    for (const Side &s : sides) {
      if (i == s.from || i == s.to || p[0] < s.low[0] - least || p[0] > s.high[0] + least ||
          p[1] < s.low[1] - least || p[1] > s.high[1] + least)
      {
        continue;
      }
      const double d = distance(p, outline.points[s.from], outline.points[s.to]);
      if (d < least) {
        return {OutlineFault::Close, i, s.from, d};
      }
    }
  }
  for (int ring = 1; ring < outline.rings(); ring++) {
    if (!is_inside(outline, ring, 0)) {
      return {OutlineFault::HoleOutside, ring};
    }
    for (int other = 1; other < outline.rings(); other++) {
      if (other != ring && is_inside(outline, ring, other)) {
        return {OutlineFault::HoleInHole, ring, other};
      }
    }
  }
  return {};
}

bool runs_left(const Outline &outline, int ring)
{
  const std::span<const OutlinePoint> points(outline.points.data() + outline.starts[ring],
                                             size_t(outline.ring_size(ring)));
  return geom::loop_orientation_proj<double>(points, kAlongZ) > 0;
}

} // namespace ubertopo::shape
