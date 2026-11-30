#pragma once

/* A surfaced face's interior points for T(f) (plan P4c §5.4, D2).
 *
 * The surface's own samples (a heightfield's grid points) inside the face's
 * xy box are rounded to C. One is kept if
 *  - its cell, the square of side h centred on it, touches no segment of the
 *    face's projected refined skeleton; and
 *  - it lies inside the skeleton.
 * The first rule keeps triangles near the boundary from being needles and
 * every kept point at least h/2 from the boundary in x or y, so the second
 * can be decided by floating arithmetic without a wrong answer.
 *
 * Cost: O(samples + segments x cells crossed), not O(samples x segments):
 *  - each segment is rasterised onto the sample grid row by row, marking the
 *    cells it touches (conservatively: each cell grown by a relative 2^-20);
 *  - a scanline over each row's crossings by the segments (half-open in y,
 *    exact) decides inside by parity, for the unmarked samples only.
 * Exact comparisons decide which segments cross a row. Then the computed
 * crossing abscissa is within a few ulps of the true one, and the true one
 * is more than h/2 from every unmarked sample. So the parity is exact.
 *
 * The result depends only on the face's points and loops and the surface:
 * it is canonical (independent of loop heads and order), and the same under
 * an exact power-of-two scaling of coordinates, so a double build and a
 * Lattice build of one model select the same samples. Only faces projected
 * along z get samples. */

#include <algorithm>
#include <cmath>
#include <vector>

#include "litestl/util/vector.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/curve_geom.h"

namespace ubertopo::topo {

/** The kept samples of @p ev for the loops @p v (projected along z), in
 * sample order (row by row), as C points; each also passes round_C. */
template <geom::CoordType C>
void select_face_samples(const geom::PolyView<C> &v,
                         const curves::SurfaceEval &ev,
                         litestl::util::Vector<geom::Point<C>> &out)
{
  using litestl::util::Vector;
  if (v.loop_count() == 0) {
    return;
  }
  /* the loops in double (exact: C points convert exactly) */
  struct P2 {
    double x, y;
  };
  std::vector<P2> lp;
  std::vector<std::pair<uint32_t, uint32_t>> segs;
  double xlo = INFINITY, xhi = -INFINITY, ylo = INFINITY, yhi = -INFINITY;
  for (uint32_t l = 0; l < v.loop_count(); l++) {
    const auto L = v.loop(l);
    const uint32_t b = uint32_t(lp.size());
    for (size_t i = 0; i < L.size(); i++) {
      const auto d = geom::to_double3<C>(L[i]);
      lp.push_back({d[0], d[1]});
      xlo = std::min(xlo, d[0]);
      xhi = std::max(xhi, d[0]);
      ylo = std::min(ylo, d[1]);
      yhi = std::max(yhi, d[1]);
    }
    for (uint32_t i = 0; i < uint32_t(L.size()); i++) {
      segs.push_back({b + i, b + (i + 1) % uint32_t(L.size())});
    }
  }
  Vector<curves::SurfaceSample> raw;
  const double h = ev.interior_samples({{xlo, xhi}, {ylo, yhi}}, raw);
  if (!(h > 0) || raw.size() == 0) {
    return;
  }
  /* the grid: columns i0..i1, rows j0..j1, every (i, j) present */
  const uint32_t i0 = raw[0].i, j0 = raw[0].j, i1 = raw[raw.size() - 1].i, j1 = raw[raw.size() - 1].j;
  const uint32_t nc = i1 - i0 + 1, nr = j1 - j0 + 1;
  if (uint64_t(nc) * nr != uint64_t(raw.size())) {
    return; /* not a full rectangle: the kind's contract is broken */
  }
  /* rounded samples, and the rows' and columns' coordinates */
  Vector<geom::Point<C>> sp;
  Vector<uint8_t> ok;
  std::vector<double> xs(nc), ys(nr);
  for (int s = 0; s < raw.size(); s++) {
    geom::Point<C> p;
    const bool r = round_point<C>(litestl::math::double3(raw[s].p[0], raw[s].p[1], raw[s].p[2]), p);
    sp.append(p);
    ok.append(r ? 1 : 0);
    if (r) {
      const auto d = geom::to_double3<C>(p);
      xs[raw[s].i - i0] = d[0];
      ys[raw[s].j - j0] = d[1];
    }
  }
  /* rounding must keep the rows and columns distinct and in order */
  for (uint32_t i = 1; i < nc; i++) {
    if (!(xs[i] > xs[i - 1])) {
      return;
    }
  }
  for (uint32_t j = 1; j < nr; j++) {
    if (!(ys[j] > ys[j - 1])) {
      return;
    }
  }
  const double hh = 0.5 * h * (1 + 0x1p-20); /* the cell's half side, grown */
  /* mark the cells each segment touches, row slab by row slab */
  std::vector<uint8_t> marked(size_t(nc) * nr, 0);
  auto first_at_least = [](const std::vector<double> &a, double x) {
    return uint32_t(std::lower_bound(a.begin(), a.end(), x) - a.begin());
  };
  for (const auto &[ia, ib] : segs) {
    const P2 a = lp[ia], b = lp[ib];
    const double sy0 = std::min(a.y, b.y), sy1 = std::max(a.y, b.y);
    for (uint32_t j = first_at_least(ys, sy0 - hh); j < nr && ys[j] - hh <= sy1; j++) {
      /* the segment's x range within the slab [ys[j] - hh, ys[j] + hh] */
      double x0, x1;
      if (a.y == b.y) {
        x0 = std::min(a.x, b.x);
        x1 = std::max(a.x, b.x);
      }
      else {
        const double c0 = std::max(sy0, ys[j] - hh), c1 = std::min(sy1, ys[j] + hh);
        const double t0 = (c0 - a.y) / (b.y - a.y), t1 = (c1 - a.y) / (b.y - a.y);
        const double xa = a.x + t0 * (b.x - a.x), xb = a.x + t1 * (b.x - a.x);
        x0 = std::min(xa, xb);
        x1 = std::max(xa, xb);
      }
      const double pad = hh * 0x1p-20 + 0x1p-50 * std::max(std::fabs(x0), std::fabs(x1));
      for (uint32_t i = first_at_least(xs, x0 - pad - hh); i < nc && xs[i] - hh <= x1 + pad; i++) {
        marked[size_t(j) * nc + i] = 1;
      }
    }
  }
  /* inside by parity along each row */
  std::vector<double> cross;
  for (uint32_t j = 0; j < nr; j++) {
    const double y = ys[j];
    cross.clear();
    for (const auto &[ia, ib] : segs) {
      const P2 a = lp[ia], b = lp[ib];
      if ((a.y <= y && y < b.y) || (b.y <= y && y < a.y)) {
        cross.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
      }
    }
    std::sort(cross.begin(), cross.end());
    for (uint32_t i = 0; i < nc; i++) {
      const size_t s = size_t(j) * nc + i;
      if (marked[s] || !ok[int(s)]) {
        continue;
      }
      const size_t left = size_t(std::lower_bound(cross.begin(), cross.end(), xs[i]) - cross.begin());
      if (left % 2 == 1) {
        out.append(sp[int(s)]);
      }
    }
  }
}

} // namespace ubertopo::topo
