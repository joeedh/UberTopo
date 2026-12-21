/* any_within (plan 2026-12-20-occupancy-at-point, "Near a face").
 *
 * The tree gives the blocks whose exact box meets the cube; each triangle is
 * then tested against the cube by separating axes: the cube's three, the
 * triangle's normal and the nine cross products of its edges with the cube's
 * axes.
 *
 * Any vector is a valid separating axis, also one rounded on the way, so only
 * the projections need care: along axis a, the triangle is separated if all
 * its corners project beyond the cube's radius by more than a margin that
 * bounds the rounding of the corners' differences from p, of the dot products
 * and of the radius. Axes that round to almost nothing project to almost
 * nothing and so separate nothing: the test then says Near. */

#include <cmath>

#include "ubertopo/topo/query/face_query.h"

namespace ubertopo::topo {

const char *near_status_name(NearStatus s)
{
  switch (s) {
    case NearStatus::Clear: return "Clear";
    case NearStatus::Near: return "Near";
    case NearStatus::Incomplete: return "Incomplete";
    case NearStatus::Stale: return "Stale";
    case NearStatus::OutOfRange: return "OutOfRange";
  }
  return "?";
}

namespace near_detail {

/** Does the triangle with corners @p v (relative to the cube's centre) meet the
 * closed cube of half-width @p e about 0? False only if an axis separates them
 * with room to spare. @p mag bounds the magnitudes of the exact differences. */
static bool tri_meets_cube(const double v[3][3], double e, double mag)
{
  /* the relative rounding of one difference, a dot product of three terms and
   * a sum of three, with room: 2^-48 is 32 units in the last place */
  constexpr double rel = 0x1p-48;
  const auto separates = [&](const double a[3]) {
    const double a1 = std::abs(a[0]) + std::abs(a[1]) + std::abs(a[2]);
    const double r = e * a1;
    const double margin = rel * a1 * (mag + e);
    double lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < 3; i++) {
      const double d = a[0] * v[i][0] + a[1] * v[i][1] + a[2] * v[i][2];
      lo = std::min(lo, d);
      hi = std::max(hi, d);
    }
    return lo > r + margin || hi < -r - margin;
  };
  for (int i = 0; i < 3; i++) {
    const double a[3] = {double(i == 0), double(i == 1), double(i == 2)};
    if (separates(a)) {
      return false;
    }
  }
  double edge[3][3];
  for (int i = 0; i < 3; i++) {
    for (int c = 0; c < 3; c++) {
      edge[i][c] = v[(i + 1) % 3][c] - v[i][c];
    }
  }
  const auto cross = [](const double x[3], const double y[3], double out[3]) {
    out[0] = x[1] * y[2] - x[2] * y[1];
    out[1] = x[2] * y[0] - x[0] * y[2];
    out[2] = x[0] * y[1] - x[1] * y[0];
  };
  double n[3];
  cross(edge[0], edge[1], n);
  if (separates(n)) {
    return false;
  }
  for (int i = 0; i < 3; i++) {
    for (int ax = 0; ax < 3; ax++) {
      const double u[3] = {double(ax == 0), double(ax == 1), double(ax == 2)};
      double a[3];
      cross(edge[i], u, a);
      if (separates(a)) {
        return false;
      }
    }
  }
  return true;
}

} // namespace near_detail

template <geom::CoordType C> NearStatus FaceQuery<C>::any_within(const Point &p, double eps) const
{
  using T = geom::CoordTraits<C>;
  if (stale_) {
    return NearStatus::Stale;
  }
  if (!T::ext_ok(p) || !std::isfinite(eps) || eps < 0) {
    return NearStatus::OutOfRange;
  }
  const double pd[3] = {T::to_double(p[0]), T::to_double(p[1]), T::to_double(p[2])};
  /* the cube, grown by a unit in the last place each way so that it holds the
   * exact one */
  spatial::Box cube;
  for (int i = 0; i < 3; i++) {
    cube.lo[i] = std::nextafter(pd[i] - eps, -INFINITY);
    cube.hi[i] = std::nextafter(pd[i] + eps, INFINITY);
    if (!std::isfinite(cube.lo[i]) || !std::isfinite(cube.hi[i])) {
      return NearStatus::OutOfRange;
    }
  }
  bool near = false, incomplete = false;
  bvh_.treelets().for_each_leaf(cube, [&](const Block *first, uint32_t count) {
    for (const Block *bp = first; bp < first + count && !near; bp++) {
      const Block &b = *bp;
      if (!b.box().overlaps(cube)) {
        continue;
      }
      if (b.bad()) {
        incomplete = true;
        continue;
      }
      double c[4][3];
      double mag = 0;
      for (int j = 0; j < b.count + 2; j++) {
        const Point q = FaceBvh<C>::point(b, j);
        for (int i = 0; i < 3; i++) {
          c[j][i] = T::to_double(q[i]) - pd[i];
          mag = std::max(mag, std::abs(c[j][i]));
        }
      }
      for (int t = 0; t < b.count && !near; t++) {
        /* the corners as visit_block pairs them */
        const int k0 = t == 0 ? 0 : 2, k1 = 1, k2 = t == 0 ? 2 : 3;
        const double v[3][3] = {{c[k0][0], c[k0][1], c[k0][2]},
                                {c[k1][0], c[k1][1], c[k1][2]},
                                {c[k2][0], c[k2][1], c[k2][2]}};
        near = near_detail::tri_meets_cube(v, eps, mag);
      }
    }
  });
  if (near) {
    return NearStatus::Near;
  }
  return incomplete ? NearStatus::Incomplete : NearStatus::Clear;
}

template NearStatus FaceQuery<double>::any_within(const geom::Point<double> &, double) const;
template NearStatus FaceQuery<float>::any_within(const geom::Point<float> &, double) const;
template NearStatus FaceQuery<geom::Lattice>::any_within(const geom::Point<geom::Lattice> &, double) const;

} // namespace ubertopo::topo
