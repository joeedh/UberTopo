#pragma once

/* The certified deviation of an edge from a surface along a pcurve (plan
 * P4b §4.2, P4c §4, §5.6): the validator's PcurveDeviation test, as a
 * function the daylight fit can call on the edges it is about to write.
 *
 * deviation_bound(edge, pc, ev, piece, lo, hi, tol) bounds
 *   max over lambda in [lo, hi] of |edge(lambda) - S(pc(lambda))|.
 * It cuts [lo, hi] at the special parameters of the carrier, the pcurve and
 * (mapped through the pcurve) the surface, then bisects each subrange until
 * its second-order bound is within tol, as the validator does:
 *   bound = max(ends) + err + h^2 / 8 M2,
 * with M2 bounding |C''| + |(S o gamma)''| and err every evaluation error.
 * The result is the largest accepted subrange bound (at most tol, within the
 * relative slack of within()), or +inf if an end is off by more than tol,
 * a value isn't finite, or 4096 subranges don't settle it. The validator
 * passes when the result is finite; a fitter that writes the result into
 * .e.tol makes the validator's own run accept at the same subranges or
 * earlier, since its tolerance is then at least the result. */

#include <cmath>
#include <memory>

#include "litestl/util/memory.h"
#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/pcurve.h"
#include "ubertopo/curves/surface.h"

namespace ubertopo::curves {

/** > sqrt(3) */
inline constexpr double kSqrt3Up = 1.7320508075688774;
/** The distance's own rounding (as topo::on_carrier). */
inline constexpr double kDistanceSlack = 0x1p-49;

/** d within tol, allowing the distance's and the tolerance's own rounding. */
inline bool within_tol(double d, double tol)
{
  return std::isfinite(d) && d * (1 - kDistanceSlack) <= tol * (1 + kDistanceSlack);
}

/** Bounds on a pcurve's components over [a, b]: |u'|, |v'|, |u''|, |v''|,
 * and a box holding the exact pcurve and every point within its eval_error
 * of it. */
struct PcurveComponents {
  double U1 = 0, V1 = 0, U2 = 0, V2 = 0;
  ParamBox box;
};

/** A pcurve as geometry: an evaluator, and the stored entry it came from
 * (a graph2 or segment2) or an implicit form (topo::coedge_pcurve). */
struct PcurveGeom {
  util::UniquePtr<Curve2> eval;
  const Graph2 *graph = nullptr;     /* a stored graph2 */
  const Segment2 *segment = nullptr; /* a stored segment2, or an implicit chord */
  bool implicit = false;
  double pe = 0; /* eval's eval_error */

  PcurveComponents components(double a, double b) const;
  /** The side of u that the side of lambda maps to (a segment2 running
   * backwards in u flips it). */
  Side u_side(Side s) const
  {
    return segment && segment->p[2] < segment->p[0] ? (s == Side::Above ? Side::Below : Side::Above) : s;
  }

  std::unique_ptr<Segment2> chord; /* owns an implicit chord (stable address) */
};

/** A 3D carrier's (x, y) as a pcurve: the same evaluation, z dropped. */
class XYOfCurve final : public Curve2 {
public:
  explicit XYOfCurve(Curve3 *c) : c_(c) {}
  Interval domain() const override
  {
    return c_->domain();
  }
  ParamKind param_kind() const override
  {
    return c_->param_kind();
  }
  void eval(double t, int n, Vec<2> *out, Side side) const override
  {
    Vec<3> x[kMaxEvalDeriv + 1];
    c_->eval(t, n, x, side);
    for (int k = 0; k <= n; k++) {
      out[k] = Vec<2>(x[k][0], x[k][1]);
    }
  }
  double eval_error() const override
  {
    return c_->eval_error();
  }
  double deriv_eval_error(int k) const override
  {
    return c_->deriv_eval_error(k);
  }
  double deriv_bound(double t0, double t1, int k) const override
  {
    return c_->deriv_bound(t0, t1, k);
  }
  void special_params(double t0, double t1, util::Vector<SpecialParam> &out) const override
  {
    c_->special_params(t0, t1, out);
  }

private:
  util::UniquePtr<Curve3> c_;
};

/** The edge side of a deviation: a carrier over the edge's own parameter,
 * or (carrier null) the chord from p0 to p1 over [0, 1]. */
struct DeviationEdge {
  const Curve3 *carrier = nullptr;
  Vec<3> p0, p1;

  /** The point at lambda. */
  Vec<3> point(double lam, Side side) const;
  /** The error of point(). */
  double error() const;
};

/** The bound of the header comment; @p piece is the surface piece holding
 * the pcurve (deriv_bound_piece, eval_piece). */
double deviation_bound(const DeviationEdge &edge,
                       const PcurveGeom &pc,
                       const SurfaceEval &ev,
                       int piece,
                       double lo,
                       double hi,
                       double tol);

} // namespace ubertopo::curves
