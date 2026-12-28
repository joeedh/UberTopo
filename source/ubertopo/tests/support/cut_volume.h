#pragma once

/* Another way to what a closed body has below a height than that of shape/scatter/plant_size.h: its faces are cut there,
 * and what is left of each makes tetrahedra with a point in the plane of the cut, in which the lid has no volume. */

#include <array>
#include <vector>

namespace ubertopo::test {

using Spot = std::array<double, 3>;
/** Corners in metres, counter-clockwise from the outside. */
using Polygon = std::vector<Spot>;
using Polygons = std::vector<Polygon>;

/** What each polygon has below @p z. */
inline Polygons parts_below(const Polygons &faces, double z)
{
  Polygons out;
  for (const Polygon &face : faces) {
    Polygon kept;
    for (size_t i = 0; i < face.size(); i++) {
      const Spot &p = face[i], &q = face[(i + 1) % face.size()];
      const double from = p[2] - z, to = q[2] - z;
      if (from <= 0) {
        kept.push_back(p);
      }
      if ((from < 0 && to > 0) || (from > 0 && to < 0)) {
        const double t = from / (from - to);
        kept.push_back({p[0] + t * (q[0] - p[0]), p[1] + t * (q[1] - p[1]), z});
      }
    }
    if (kept.size() > 2) {
      out.push_back(std::move(kept));
    }
  }
  return out;
}

/** The volume between the polygons and a point, less than 0 if they are seen from the inside. */
inline double volume_from(const Polygons &faces, const Spot &point)
{
  double six = 0;
  for (const Polygon &face : faces) {
    const auto side = [&](size_t i, int c) { return face[i][size_t(c)] - point[size_t(c)]; };
    for (size_t i = 2; i < face.size(); i++) {
      six += side(0, 0) * (side(i - 1, 1) * side(i, 2) - side(i - 1, 2) * side(i, 1)) +
             side(0, 1) * (side(i - 1, 2) * side(i, 0) - side(i - 1, 0) * side(i, 2)) +
             side(0, 2) * (side(i - 1, 0) * side(i, 1) - side(i - 1, 1) * side(i, 0));
    }
  }
  return six / 6;
}

inline double volume_below(const Polygons &faces, double z)
{
  return volume_from(parts_below(faces, z), {0, 0, z});
}

} // namespace ubertopo::test
