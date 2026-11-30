#pragma once

/* A coedge's pcurve as geometry (plan P4c §5.3, D4).
 *
 * Every reader that evaluates a pcurve goes through coedge_pcurve. It
 * returns an evaluator, not a ref, because an implicit pcurve is not a pool
 * entry:
 *  - on a face whose surface kind stores pcurves (road3, slope3): the
 *    coedge's .c.pcurve entry, a graph2 on a curved edge and a segment2 on a
 *    straight one (plan P4b §4.1);
 *  - on a kind with implicit pcurves (heightfield, whose (u, v) is the
 *    frame's xy): the edge's own xy projection, with .c.pcurve NONE. For a
 *    curved edge that is the carrier's (x, y) over the edge's range; for a
 *    straight edge, the chord's (x, y) from vs[0] to vs[1], held as a
 *    segment2 that no store owns.
 * The pcurve shares the edge's parameter, so S(pcurve(lambda)) and the edge's
 * point at lambda agree in x and y bit for bit on an implicit kind: the same
 * evaluation gives both.
 *
 * Code that only copies or compares .c.pcurve refs (the editor, the store's
 * plumbing) reads the column directly; the static test
 * check_pcurve_readers.cmake lists those files. */

#include <memory>

#include "litestl/util/memory.h"
#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/pcurve.h"
#include "ubertopo/curves/surface.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/curve_geom.h"

namespace ubertopo::topo {

/** Bounds on a pcurve's components over [a, b]: |u'|, |v'|, |u''|, |v''|,
 * and a box holding the exact pcurve and every point within its eval_error
 * of it. */
struct PcurveComponents {
  double U1 = 0, V1 = 0, U2 = 0, V2 = 0;
  curves::ParamBox box;
};

enum class PcurveRead : uint8_t {
  Ok,
  Kind,       /* missing, dead or of the wrong kind; or stored on an implicit kind */
  Carrier,    /* the curved edge has no usable carrier (validate_curves reports it) */
  Degenerate, /* an implicit chord of zero length in xy (a vertical edge) */
};

struct CoedgePcurve {
  litestl::util::UniquePtr<curves::Curve2> eval;
  const curves::Graph2 *graph = nullptr;     /* a stored graph2 */
  const curves::Segment2 *segment = nullptr; /* a stored segment2, or the implicit chord */
  bool implicit = false;
  double pe = 0; /* eval's eval_error */

  PcurveComponents components(double a, double b) const
  {
    PcurveComponents c;
    if (graph) {
      const curves::Fn1D &f = graph->f;
      const curves::Range rv = f.range(a, b, 0);
      c.U1 = 1;
      c.V1 = f.range(a, b, 1).abs_max();
      c.V2 = f.range(a, b, 2).abs_max();
      c.box = {{a - pe, b + pe}, {rv.lo - pe, rv.hi + pe}};
      return c;
    }
    if (segment) {
      const double *p = segment->p;
      const double du = p[2] - p[0], dv = p[3] - p[1];
      c.U1 = std::fabs(du);
      c.V1 = std::fabs(dv);
      const double ua = p[0] + a * du, ub = p[0] + b * du, va = p[1] + a * dv, vb = p[1] + b * dv;
      const double pu = curves::up(curves::gamma_n(3) * (std::fabs(p[0]) + std::fabs(p[2]))) + pe;
      const double pv = curves::up(curves::gamma_n(3) * (std::fabs(p[1]) + std::fabs(p[3]))) + pe;
      c.box = {{std::min(ua, ub) - pu, std::max(ua, ub) + pu}, {std::min(va, vb) - pv, std::max(va, vb) + pv}};
      return c;
    }
    /* an implicit curved pcurve: the carrier's own bounds (a norm bound
     * bounds each component) */
    c.U1 = c.V1 = eval->deriv_bound(a, b, 1);
    c.U2 = c.V2 = eval->deriv_bound(a, b, 2);
    const curves::Box<2> bx = curves::bounds(*eval, a, b);
    c.box = {{bx.lo[0] - pe, bx.hi[0] + pe}, {bx.lo[1] - pe, bx.hi[1] + pe}};
    return c;
  }

  std::unique_ptr<curves::Segment2> chord; /* owns an implicit chord (stable address) */
};

namespace detail {

/** A 3D carrier's (x, y) as a pcurve: the same evaluation, z dropped. */
class XYOfCurve final : public curves::Curve2 {
public:
  explicit XYOfCurve(curves::Curve3 *c) : c_(c) {}
  curves::Interval domain() const override
  {
    return c_->domain();
  }
  curves::ParamKind param_kind() const override
  {
    return c_->param_kind();
  }
  void eval(double t, int n, curves::Vec<2> *out, curves::Side side) const override
  {
    curves::Vec<3> x[curves::kMaxEvalDeriv + 1];
    c_->eval(t, n, x, side);
    for (int k = 0; k <= n; k++) {
      out[k] = curves::Vec<2>(x[k][0], x[k][1]);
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
  void special_params(double t0, double t1, litestl::util::Vector<curves::SpecialParam> &out) const override
  {
    c_->special_params(t0, t1, out);
  }

private:
  litestl::util::UniquePtr<curves::Curve3> c_;
};

} // namespace detail

/** Coedge c's pcurve on a face whose surface kind is @p ops. */
template <geom::CoordType C>
PcurveRead coedge_pcurve(const Complex<C> &k, CoedgeRef c, const curves::SurfaceKindOps &ops, CoedgePcurve &out)
{
  const attr::PoolStore &st = k.geom;
  const EdgeRef e = k.edge_of(c);
  const attr::PoolRef pc = k.coedges.template get<".c.pcurve">()[c.i];
  const attr::PoolRef cr = k.edges.template get<".e.curve">()[e.i];
  const bool curved = !cr.none();
  out = CoedgePcurve();
  if (ops.implicit_pcurves()) {
    if (!pc.none()) {
      return PcurveRead::Kind;
    }
    out.implicit = true;
    if (curved) {
      const auto rg = k.edges.template get<".e.range">()[e.i];
      auto carrier = edge_carrier(st, cr, rg[0], rg[1]);
      if (!carrier) {
        return PcurveRead::Carrier;
      }
      out.eval = litestl::util::UniquePtr<curves::Curve2>(
          litestl::alloc::New<detail::XYOfCurve>("topo::XYOfCurve", carrier.release()));
    }
    else {
      const auto vs = k.edge_verts(e);
      const auto p0 = geom::to_double3<C>(k.pos(vs[0])), p1 = geom::to_double3<C>(k.pos(vs[1]));
      out.chord = std::make_unique<curves::Segment2>();
      if (curves::Segment2::make(p0[0], p0[1], p1[0], p1[1], *out.chord)) {
        return PcurveRead::Degenerate;
      }
      out.segment = out.chord.get();
      out.eval = out.chord->evaluator();
    }
    out.pe = out.eval->eval_error();
    return PcurveRead::Ok;
  }
  const curves::KindOps *want = curved ? &curves::graph2_kind() : &curves::segment2_kind();
  if (pc.none() || !st.live(pc) || curves::kind_of(pc) != want) {
    return PcurveRead::Kind;
  }
  out.eval = curves::curve2(st, pc);
  if (curved) {
    out.graph = st.try_get<curves::Graph2Pool>(pc);
  }
  else {
    out.segment = st.try_get<curves::Segment2Pool>(pc);
  }
  if (!out.eval || !(out.graph || out.segment)) {
    return PcurveRead::Kind;
  }
  out.pe = out.eval->eval_error();
  return PcurveRead::Ok;
}

/** True if coedge c stores a pcurve ref (for a face without a surface,
 * where every coedge must store none). */
template <geom::CoordType C> bool stores_pcurve(const Complex<C> &k, CoedgeRef c)
{
  return !k.coedges.template get<".c.pcurve">()[c.i].none();
}

} // namespace ubertopo::topo
