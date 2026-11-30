#pragma once

/* slope3: the cut and fill slopes on one side of a road (plan P4c §3.3, D5).
 *
 * S(s, t) = r(s) + t N(s) + Z(s, t) e_z, with r and N the reference cesaro2's
 * point and left normal (as road3), and
 *   Z = Z_h(s) + sigma g(s) (t - b_h(s)).
 * The hinge (b_h, Z_h) is the road's outer border's own pair of Fn1Ds, with
 * the same domain; sigma = +1 on the left of the reference (t grows away from
 * the road), -1 on the right; g is the cross slope, piecewise constant: > 0
 * rises away from the road (cut), < 0 falls (fill). The v domain at s is
 * [b_h, b_h + R] on the left and [b_h - R, b_h] on the right, R the reach.
 *
 * The hinge is exact. At t = b_h(s), computed by the same Fn1D eval as
 * road3's border, t - b_h is 0, so Z = Z_h(s) + (+-0): road3's border height.
 * The horizontal part is road3's and Offset2View's expression. So the hinge
 * curve alignment3(offset2(reference, b_h), Z_h) lies on the slope by
 * construction (structural_edge).
 *
 * Cut/fill switches are jumps in g. S jumps across them in s, except on the
 * hinge, where the jump term vanishes. special_u reports them with
 * continuity 0 (as road3 reports any provable jump), and su picks g's side,
 * so the error terms hold one-sided and include no g jump. Faces never span
 * a switch: the slope faces on either side meet only at the pinch vertex.
 *
 * S_t = N + sigma g e_z, so |S_t| >= 1: the parametrisation never
 * degenerates, even where the daylight distance is 0. */

#include <cstdint>

#include "ubertopo/curves/surface.h"

namespace ubertopo::curves {

class Slope3 {
public:
  static constexpr bool has_refs = true;
  /** The steepest |g| make() accepts: steeper than any embankment. */
  static constexpr double kMaxSlope = 4;

  attr::PoolRef reference; /* a cesaro2 */
  Fn1D hinge_b, hinge_z;   /* the road border's b and Z */
  Fn1D g;                  /* the cross slope, constant pieces, same domain */
  int32_t side = 1;        /* sigma: +1 left, -1 right */
  double reach = 0;        /* R > 0 */

  /** Validates against the store: a live cesaro2 reference; one common
   * domain inside the reference's; hinge_b and hinge_z without provable
   * jumps; g's pieces constant with |g| <= kMaxSlope; side +-1; R finite and
   * > 0; no fold over the reach (1 - t kappa > 0 at t = b_h and t = b_h +
   * sigma R, by offset_valid). */
  static const char *make(const attr::PoolStore &s, attr::PoolRef reference, const Fn1D &hinge_b, const Fn1D &hinge_z,
                          const Fn1D &g, int side, double reach, Slope3 &out);

  void hash_into(hash::Hasher128 &h) const;
  bool equal(const Slope3 &b) const;
  void write(io::ByteWriter &w) const;
  static bool read(io::ByteReader &r, Slope3 &v, const attr::PoolReadLimits &);
  template <typename F> void for_each_ref(F &&f) const
  {
    f(reference);
  }
  template <typename F> void remap_refs(F &&f)
  {
    reference = f(reference);
  }
};

using Slope3Pool = attr::InternPool<Slope3>;

const KindOps &slope3_kind();

namespace detail {

/** The evaluator's error terms (white-box test): xy, the horizontal part;
 * z, the height; e0..e2, the certified eval_error and deriv_eval_error. */
struct Slope3Terms {
  double xy = 0, z = 0;
  double e0 = 0, e1 = 0, e2 = 0;
};
/** False if r is not a valid slope3 entry. */
bool slope3_terms(const attr::PoolStore &s, attr::PoolRef r, Slope3Terms &out);

} // namespace detail

} // namespace ubertopo::curves
