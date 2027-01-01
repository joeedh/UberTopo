#pragma once

/* Signed volumes under faces (plan 2026-11-24-bvh W4a, §4.2; DEC-020).
 *
 * The code in this file does not tessellate faces and returns no triangles. The volume under a
 * planar face is summed over the fans of its loops. A fan's triangles cover
 * points outside a concave loop and inside a hole, with signs that cancel in
 * a sum and in nothing else. They must not be used to ask where a face is, so
 * they don't leave this file: face_tess.h has the triangles of a face.
 *
 * Fans need no triangulation and work for loops that aren't simple, and most
 * faces are planar with straight edges. */

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "litestl/math/wideint.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/face_tess.h"

namespace ubertopo::topo {

/** Signed volume under triangles: a filtered floating sum.
 *
 * A face has a subtotal, in its front winding, and a shell adds its sides'
 * subtotals. The error bound of sign() holds for any summation order in which
 * no term passes through more than @p terms additions, and a sum of subtotals
 * is one (plan 2026-11-24-incremental-regions §4.2). */
template <geom::CoordType C> struct SignedVolume {
  double approx = 0.0, abs_sum = 0.0, perm_sum = 0.0;
  uint64_t terms = 0;

  void add(const geom::Point<C> &a, const geom::Point<C> &b, const geom::Point<C> &c)
  {
    const auto A = geom::to_double3<C>(a), B = geom::to_double3<C>(b), Cc = geom::to_double3<C>(c);
    const double x = B[1] * Cc[2] - B[2] * Cc[1], y = B[2] * Cc[0] - B[0] * Cc[2], z = B[0] * Cc[1] - B[1] * Cc[0];
    const double d = A[0] * x + A[1] * y + A[2] * z;
    approx += d;
    abs_sum += std::fabs(d);
    perm_sum += std::fabs(A[0]) * (std::fabs(B[1] * Cc[2]) + std::fabs(B[2] * Cc[1])) +
                std::fabs(A[1]) * (std::fabs(B[2] * Cc[0]) + std::fabs(B[0] * Cc[2])) +
                std::fabs(A[2]) * (std::fabs(B[0] * Cc[1]) + std::fabs(B[1] * Cc[0]));
    terms++;
  }
  /** Adds a subtotal, negated if @p sign < 0. */
  void add(const SignedVolume &o, int sign)
  {
    approx += sign > 0 ? o.approx : -o.approx;
    abs_sum += o.abs_sum;
    perm_sum += o.perm_sum;
    terms += o.terms;
  }
  /** +1 / -1, or 0 if the sign can't be certified (or the volume is 0). */
  int sign() const
  {
    const double u = std::ldexp(1.0, -53);
    const double bound = 4.0 * u * perm_sum + 2.0 * double(terms) * u * abs_sum + 1e-300;
    return approx > bound ? 1 : (approx < -bound ? -1 : 0);
  }
  /** Magnitude, for ordering nested shells. */
  bool smaller_than(const SignedVolume &o) const
  {
    return std::fabs(approx) < std::fabs(o.approx);
  }
};

/** Exact signed volume (Lattice), times 6. */
template <geom::CoordType C>
  requires geom::ExactCoord<C>
struct SignedVolume<C> {
  litestl::math::Int128 exact = litestl::math::Int128::from(0);

  void add(const geom::Point<C> &a, const geom::Point<C> &b, const geom::Point<C> &c)
  {
    /* a . (b x c): |b x c| <= 2^53, products <= 2^79, sum < 2^81 */
    const int64_t bx = b[0].raw, by = b[1].raw, bz = b[2].raw, cx = c[0].raw, cy = c[1].raw, cz = c[2].raw;
    const int64_t x = by * cz - bz * cy, y = bz * cx - bx * cz, z = bx * cy - by * cx;
    exact = exact + (litestl::math::mul_wide(a[0].raw, x) + litestl::math::mul_wide(a[1].raw, y) +
                     litestl::math::mul_wide(a[2].raw, z));
  }
  void add(const SignedVolume &o, int sign)
  {
    exact = sign > 0 ? exact + o.exact : exact - o.exact;
  }
  int sign() const
  {
    return exact.sign();
  }
  bool smaller_than(const SignedVolume &o) const
  {
    const litestl::math::Int128 a = exact.sign() < 0 ? -exact : exact, b = o.exact.sign() < 0 ? -o.exact : o.exact;
    return a < b;
  }
};

/** A box in doubles. */
struct BBox {
  double lo[3] = {INFINITY, INFINITY, INFINITY}, hi[3] = {-INFINITY, -INFINITY, -INFINITY};
  void add(const litestl::math::double3 &p)
  {
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], p[i]);
      hi[i] = std::max(hi[i], p[i]);
    }
  }
  void add(const BBox &o)
  {
    for (int i = 0; i < 3; i++) {
      lo[i] = std::min(lo[i], o.lo[i]);
      hi[i] = std::max(hi[i], o.hi[i]);
    }
  }
  bool contains(const BBox &o) const
  {
    for (int i = 0; i < 3; i++) {
      if (o.lo[i] < lo[i] || o.hi[i] > hi[i]) {
        return false;
      }
    }
    return true;
  }
};

namespace detail {
template <geom::CoordType C> void add_loop_fans(const geom::PolyView<C> &v, SignedVolume<C> &vol)
{
  for (uint32_t l = 0; l < v.loop_count(); l++) {
    const auto lp = v.loop(l);
    for (size_t i = 1; i + 1 < lp.size(); i++) {
      vol.add(lp[0], lp[i], lp[i + 1]);
    }
  }
}
} // namespace detail

/** Adds the signed volume under face @p f (its refined skeleton, front
 * winding) to @p vol and its points to @p box. False, adding no volume, if a
 * projected face doesn't triangulate. @p tess is scratch.
 *
 * A planar face with straight edges is summed over loop fans. Any other face
 * is summed over T(f): its points need not be coplanar, so a fan would bound
 * another surface than T(f), and one that depends on the loop heads. (A
 * planar face with curved edges that has no T(f) falls back to fans.) */
template <geom::CoordType C>
bool add_face_volume(
    const Complex<C> &k, FaceRef f, Skeleton<C> &sk, FaceTess<C> &tess, SignedVolume<C> &vol, BBox &box)
{
  const bool planar = k.face_proj_axis(f) < 0;
  bool fans = planar && tess.gather(k, f, sk);
  for (const uint32_t id : tess.points().ids) {
    fans = fans && sk.is_vertex(id);
  }
  bool ok = true;
  if (!fans) {
    ok = tess.build(k, f, sk) == TessStatus::Ok;
    for (const geom::Triangle &t : tess.triangles()) {
      vol.add(tess.corner(t, 0), tess.corner(t, 1), tess.corner(t, 2));
    }
    fans = !ok && planar;
  }
  if (fans) {
    detail::add_loop_fans<C>(tess.points().view(), vol);
    ok = true;
  }
  for (const geom::Point<C> &p : tess.points().pts) {
    box.add(geom::to_double3<C>(p));
  }
  return ok;
}

} // namespace ubertopo::topo
