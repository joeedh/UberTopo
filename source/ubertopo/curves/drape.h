#pragma once

/* drape3: a segment of the frame's xy lifted onto a heightfield (plan P4c
 * §3.2). P4c has the segment form only; a curved 2D base (cesaro2, offset2)
 * is P4d's (plan §12, W2c).
 *
 * The curve. With a = (ax, ay), b = (bx, by) and t in [0, 1],
 *   C(t) = (p(t), H(p(t))),  p(t) = a + t (b - a),
 * exactly. Along the segment, H on one cell is a polynomial of degree 6 in
 * t, so C^(k) = (d, d . grad H) for k = 1 and (0, 0, sum_{i+j=k} C(k,i)
 * dx^i dy^j H_{u^i v^j}) for k >= 2, which is 0 past k = 6.
 *
 * Grid-line crossings. C is C1 where the segment crosses an interior grid
 * line, and its second derivative jumps there. A crossing's exact parameter
 * t_c is rational and rarely a double, so each is reported as the largest
 * double t~ at or below it (found by bisection with an exact sign test),
 * with continuity 1. No double lies strictly between t_c and t~, so:
 *  - at every double t that is not a reported crossing, eval uses the cell
 *    holding the exact point p(t);
 *  - at t~, Side picks the cell: Below the one before the crossing, Above
 *    the one after. The certified curve is C*, which breaks at t~ instead of
 *    t_c: each cell's polynomial continued to t~. C* differs from C only
 *    between t~ and t_c, by at most S2 g^2 in value and 2 S2 g |b - a| in
 *    the first derivative (S2 the second-derivative bound, g the distance
 *    from p(t~) to the crossing point), and eval_error and
 *    deriv_eval_error(1) include both. The second derivative's error is
 *    measured against C*'s one-sided values, so it has no jump term.
 * A piece between reported crossings is then one cell's polynomial, whose
 * Hermite data at both ends are its own: what approximate and flatten need.
 * A segment along a grid line has no crossings with that line: every
 * derivative along the line is the same from both sides.
 *
 * The segment's ends must lie in the heightfield's closed domain, decided
 * exactly. */

#include <cstdint>

#include "ubertopo/curves/curve.h"

namespace ubertopo::curves {

class Drape3 {
public:
  static constexpr bool has_refs = true;

  attr::PoolRef field; /* a heightfield */
  double ax = 0, ay = 0, bx = 0, by = 0;

  /** Validates against the store and canonicalises (-0.0 -> +0.0): field is
   * a live heightfield, the ends are finite, distinct and inside its closed
   * domain. nullptr on success, else a reason. */
  static const char *make(const attr::PoolStore &s, attr::PoolRef field, double ax, double ay, double bx, double by,
                          Drape3 &out);

  void hash_into(hash::Hasher128 &h) const;
  bool equal(const Drape3 &b) const;
  void write(io::ByteWriter &w) const;
  static bool read(io::ByteReader &r, Drape3 &v, const attr::PoolReadLimits &);
  template <typename F> void for_each_ref(F &&f) const
  {
    f(field);
  }
  template <typename F> void remap_refs(F &&f)
  {
    field = f(field);
  }
};

using Drape3Pool = attr::InternPool<Drape3>;

const KindOps &drape3_kind();

} // namespace ubertopo::curves
