#pragma once

/* face_surface_gap(k, f) (plan P4c §5.5): a bound on the vertical distance
 * between T(f) and the surface of a face whose pcurves are implicit (a
 * heightfield: (u, v) = (x, y), S = (x, y, H)).
 *
 * Over each triangle, with corners c_i, p = sum w_i c_i (barycentric) and L
 * the linear interpolant of H at the corners,
 *   |T - H| <= |T - L| + |L - H| <= max_i g_i + 1/2 M l^2 / 3,
 * where
 *  - g_i bounds the corner's own vertical gap |z_i - H(x_i, y_i)|: computed,
 *    plus H's eval_error, rounded up. It covers vertices, flattening points
 *    and interior samples alike;
 *  - M bounds the second derivative along any unit direction,
 *    max(|H_uu|, |H_vv|) + |H_uv| (as 2 |cos sin| <= 1), over the
 *    triangle's xy box (deriv_bound);
 *  - Taylor's theorem about p along each p -> c_i, with the weights summing
 *    to 1 and the first-order terms cancelling, gives
 *    |L - H|(p) <= 1/2 M sum w_i |c_i - p|^2 = 1/2 M (R^2 - |p - o|^2),
 *    o and R the circumcentre and circumradius. Over the triangle that is at
 *    most R^2 when it is acute and (l/2)^2 otherwise, l its longest side in
 *    xy; both are at most l^2 / 3 (the equilateral triangle). It needs H only
 *    C1 with bounded second derivatives, which a heightfield is.
 * The result is the largest triangle bound, rounded up. Queries can widen a
 * hit test by it. It isn't validated: a coarse face is valid, just less
 * accurate. */

#include <algorithm>
#include <cmath>

#include "ubertopo/curves/poly.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::topo {

/** The bound for face @p f; -1 if f has no surface with implicit pcurves,
 * or no T(f). */
template <geom::CoordType C> double face_surface_gap(const Complex<C> &k, FaceRef f, Skeleton<C> &sk)
{
  const litestl::attr::PoolRef sr = k.faces.template get<".f.surface">()[f.i];
  const curves::SurfaceKindOps *ops = sr.none() ? nullptr : curves::surface_kind_of(k.geom, sr);
  if (!ops || !ops->implicit_pcurves()) {
    return -1;
  }
  const auto ev = curves::surface(k.geom, sr);
  FaceTess<C> tess;
  if (!ev || tess.build(k, f, sk) != TessStatus::Ok || tess.triangles().empty()) {
    return -1;
  }
  const FacePoints<C> &fp = tess.points();
  /* each corner's own gap */
  litestl::util::Vector<double> g;
  for (const geom::Point<C> &p : fp.pts) {
    const auto d = geom::to_double3<C>(p);
    curves::Vec<3> s;
    ev->eval(d[0], d[1], 0, &s);
    g.append(curves::up(std::fabs(d[2] - s[2]) * (1 + 2 * curves::kUnit) + ev->eval_error()));
  }
  double worst = 0;
  for (const geom::Triangle &t : tess.triangles()) {
    double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY, gc = 0, l2 = 0;
    for (int i = 0; i < 3; i++) {
      const auto a = geom::to_double3<C>(fp.pts[t[i]]), b = geom::to_double3<C>(fp.pts[t[(i + 1) % 3]]);
      x0 = std::min(x0, a[0]);
      x1 = std::max(x1, a[0]);
      y0 = std::min(y0, a[1]);
      y1 = std::max(y1, a[1]);
      gc = std::max(gc, g[int(t[i])]);
      const double dx = a[0] - b[0], dy = a[1] - b[1];
      l2 = std::max(l2, dx * dx + dy * dy);
    }
    const curves::ParamBox box{{x0, x1}, {y0, y1}};
    const double M = curves::up(std::max(ev->deriv_bound(box, 2, 0), ev->deriv_bound(box, 0, 2)) + ev->deriv_bound(box, 1, 1));
    const double r2 = curves::up(curves::up(l2 * (1 + 4 * curves::kUnit)) / 3);
    const double bound = curves::up(gc + curves::up(0.5 * M * r2));
    worst = std::max(worst, bound);
  }
  return worst;
}

} // namespace ubertopo::topo
