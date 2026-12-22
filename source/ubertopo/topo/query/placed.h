#pragma once

/* Placed triangles (plan 2026-12-22-clearance-overlap-thickness, "Placement,
 * frames and types" and stage 0): a surface set's T(f) mapped into another
 * frame, in double, with a bound on the rounding of every placed point.
 *
 *  - PlaceMap maps tile-local metres of one complex into the work frame:
 *    unchanged (Own), into the common frame (Common: y = S x + s), or into
 *    another complex's tile-local frame (Local: y = inverse(L) (S x + s - l)).
 *  - place_eps (PlaceMap::eps) bounds the distance from a computed point to
 *    the exact one. For Local it is derived from the residual of the
 *    computed inverse: with rho >= |I - L Inv|, |inverse(L)| <= |Inv| / (1 -
 *    rho), so the error grows with L's condition number. A map whose rho
 *    isn't below 1/2 is refused.
 *  - Placed triangles can degenerate or flip. None is dropped: distance and
 *    tri_meet don't need orientation, and a degenerate one counts as its
 *    segments. A mirroring map (determinant < 0) is rewound, so a solid's
 *    winding stays 1 inside.
 *  - PlacedTree: the placed triangles under a BoxTree, one triangle per box. */

#include <cmath>
#include <cstdint>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/spatial/tree.h"
#include "ubertopo/topo/query/shape.h"

namespace ubertopo::topo {

class PlaceMap {
public:
  enum class Mode : uint8_t { Own, Common, Local };

  /** Tile-local metres unchanged. */
  static PlaceMap own()
  {
    return PlaceMap();
  }
  /** Into the common frame by @p s. */
  static PlaceMap common(const Placement &s)
  {
    PlaceMap m;
    m.mode_ = Mode::Common;
    m.s_ = s;
    m.mirror_ = det3(s.m) < 0;
    m.stretch_ = placement_scale(s).hi;
    return m;
  }
  /** Into the tile-local frame of the complex placed by @p l. False if l's
   * inverse can't be certified (rho isn't below 1/2). */
  static bool local(const Placement &s, const Placement &l, PlaceMap &out);

  Mode mode() const
  {
    return mode_;
  }
  /** The map reverses orientation. */
  bool mirror() const
  {
    return mirror_;
  }
  litestl::math::double3 apply(const litestl::math::double3 &x) const
  {
    if (mode_ == Mode::Own) {
      return x;
    }
    const litestl::math::double3 z = s_.apply(x);
    if (mode_ == Mode::Common) {
      return z;
    }
    const double w[3] = {z[0] - l_[0], z[1] - l_[1], z[2] - l_[2]};
    litestl::math::double3 y;
    for (int r = 0; r < 3; r++) {
      y[r] = inv_[r][0] * w[0] + inv_[r][1] * w[1] + inv_[r][2] * w[2];
    }
    return y;
  }
  /** The largest |w|inf of a point x with |x|inf <= @p xmax, where w = S x +
   * s - l is what Local multiplies by the inverse (rounded up). */
  double w_bound(double xmax) const
  {
    return (norm_s_ * xmax + norm_t_) * (1 + 0x1p-50);
  }
  /** A Euclidean bound on |computed - exact| for every placed point x with
   * |x|inf <= @p xmax: place_eps. 0 for Own. */
  double eps(double xmax) const;
  /** A bound on how much the map stretches a length (its largest singular
   * value): a surface gap of the placed set, in its own metres, times this is
   * one in the work frame. 1 for Own. */
  double stretch() const
  {
    return stretch_;
  }

  static double det3(const double m[3][4])
  {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  }

private:
  Mode mode_ = Mode::Own;
  bool mirror_ = false;
  Placement s_;
  double inv_[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
  double l_[3] = {0, 0, 0};
  /* |S|inf (largest row sum), |s - l|inf bound, |Inv|inf, the inverse's
   * certified norm bound K and residual rho */
  double norm_s_ = 0, norm_t_ = 0, norm_inv_ = 0, k_ = 0, rho_ = 0;
  double stretch_ = 1;
};

inline double row_norm(const double m[3][4], int cols)
{
  double n = 0;
  for (int r = 0; r < 3; r++) {
    double s = 0;
    for (int c = 0; c < cols; c++) {
      s += std::fabs(m[r][c]);
    }
    n = std::max(n, s);
  }
  return n;
}

inline bool PlaceMap::local(const Placement &s, const Placement &l, PlaceMap &out)
{
  constexpr double u = 0x1p-53;
  PlaceMap m;
  m.mode_ = Mode::Local;
  m.s_ = s;
  const double d = det3(l.m);
  if (!std::isfinite(d) || d == 0) {
    return false;
  }
  m.mirror_ = (det3(s.m) < 0) != (d < 0);
  /* the adjugate over the determinant */
  const auto &a = l.m;
  m.inv_[0][0] = (a[1][1] * a[2][2] - a[1][2] * a[2][1]) / d;
  m.inv_[0][1] = (a[0][2] * a[2][1] - a[0][1] * a[2][2]) / d;
  m.inv_[0][2] = (a[0][1] * a[1][2] - a[0][2] * a[1][1]) / d;
  m.inv_[1][0] = (a[1][2] * a[2][0] - a[1][0] * a[2][2]) / d;
  m.inv_[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) / d;
  m.inv_[1][2] = (a[0][2] * a[1][0] - a[0][0] * a[1][2]) / d;
  m.inv_[2][0] = (a[1][0] * a[2][1] - a[1][1] * a[2][0]) / d;
  m.inv_[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) / d;
  m.inv_[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) / d;
  for (int r = 0; r < 3; r++) {
    m.l_[r] = a[r][3];
  }
  /* rho: the computed residual I - L Inv, plus the rounding of computing it */
  double inv34[3][4] = {};
  double res = 0;
  for (int r = 0; r < 3; r++) {
    double row = 0;
    for (int c = 0; c < 3; c++) {
      inv34[r][c] = m.inv_[r][c];
      const double p = a[r][0] * m.inv_[0][c] + a[r][1] * m.inv_[1][c] + a[r][2] * m.inv_[2][c];
      row += std::fabs((r == c ? 1.0 : 0.0) - p);
    }
    res = std::max(res, row);
  }
  m.norm_inv_ = row_norm(inv34, 3);
  const double norm_l = row_norm(l.m, 3);
  m.rho_ = ((res + 8 * u * norm_l * m.norm_inv_) * (1 + 8 * u)) + 4 * u;
  if (!(m.rho_ < 0.5) || !std::isfinite(m.norm_inv_)) {
    return false;
  }
  m.k_ = m.norm_inv_ / (1 - m.rho_) * (1 + 4 * u);
  m.norm_s_ = row_norm(s.m, 3);
  double t = 0;
  for (int r = 0; r < 3; r++) {
    t = std::max(t, std::fabs(s.m[r][3]) + std::fabs(a[r][3]));
  }
  m.norm_t_ = t;
  /* sigma_max(S) / sigma_min(L), else |Inv|2 <= sqrt(3) K */
  const PlacementScale ls = placement_scale(l);
  const double inv2 = ls.lo > 0 ? 1 / ls.lo * (1 + 2 * u) : 1.7321 * m.k_;
  m.stretch_ = placement_scale(s).hi * inv2 * (1 + 2 * u);
  out = m;
  return true;
}

inline double PlaceMap::eps(double xmax) const
{
  constexpr double u = 0x1p-53;
  if (mode_ == Mode::Own) {
    return 0;
  }
  /* z = S x + s: four roundings per coordinate */
  const double ns = row_norm(s_.m, 3), nt = std::max({std::fabs(s_.m[0][3]), std::fabs(s_.m[1][3]),
                                                      std::fabs(s_.m[2][3])});
  const double e1 = 5 * u * (ns * xmax + nt);
  if (mode_ == Mode::Common) {
    return 1.7321 * e1 * (1 + 8 * u);
  }
  /* w = z - l (one rounding), then y = Inv w: gamma_3 |Inv| W, the inverse's
   * own error K rho W, and the error of w through the exact inverse */
  const double w = w_bound(xmax);
  const double e = 4 * u * norm_inv_ * w + k_ * rho_ * w + k_ * (e1 + u * w);
  return 1.7321 * e * (1 + 8 * u);
}

/** One placed triangle of a surface set: corners in the work frame, wound
 * as the face's front (rewound under a mirror), its face side and its index
 * in T(f). */
struct PlacedTri {
  litestl::math::double3 p[3];
  uint32_t side = 0; /* 2 f + s */
  uint32_t tri = 0;

  uint32_t face() const
  {
    return side / 2;
  }
  spatial::Box box() const
  {
    spatial::Box b;
    for (int i = 0; i < 3; i++) {
      const double x[3] = {p[i][0], p[i][1], p[i][2]};
      b.add(x);
    }
    return b;
  }
};

/** A surface set's triangles placed by a PlaceMap, under a box tree. */
struct PlacedTree {
  litestl::util::Vector<PlacedTri> tris;
  spatial::BoxTree tree; /* over tris, one per leaf position: order() maps */
  double eps = 0;        /* place_eps of every corner */
  double stretch = 1;    /* PlaceMap::stretch */
  bool mirror = false;
  spatial::Box bounds;
};

/** Places @p set's triangles by @p map and builds the tree. */
template <geom::CoordType C> void placed_triangles(const SurfaceSet<C> &set, const PlaceMap &map, PlacedTree &out)
{
  const Complex<C> &k = *set.k;
  out.tris.clear();
  out.mirror = map.mirror();
  out.bounds = spatial::Box();
  double xmax = 0;
  for (const uint32_t side : set.sides) {
    const TessFace<C> e = set.tess->face(side / 2);
    for (uint32_t t = 0; t < uint32_t(e.tris.size()); t++) {
      PlacedTri pt;
      pt.side = side;
      pt.tri = t;
      for (int c = 0; c < 3; c++) {
        const litestl::math::double3 x = to_metres<C>(k, e.pts[e.tris[t][c]]);
        xmax = std::max({xmax, std::fabs(x[0]), std::fabs(x[1]), std::fabs(x[2])});
        pt.p[c] = map.apply(x);
      }
      if (out.mirror) {
        std::swap(pt.p[1], pt.p[2]);
      }
      out.tris.append(pt);
    }
  }
  out.eps = map.eps(xmax);
  out.stretch = map.stretch();
  litestl::util::Vector<spatial::Box> boxes;
  boxes.reserve_exact(out.tris.size());
  for (const PlacedTri &t : out.tris) {
    boxes.append(t.box());
    out.bounds.add(boxes.last());
  }
  if (!boxes.isEmpty()) {
    out.tree.build(std::span<const spatial::Box>(boxes.data(), boxes.size()));
  }
}

} // namespace ubertopo::topo
