#include "ubertopo/curves/deviation.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace ubertopo::curves {

namespace {

constexpr int kMaxSubranges = 1 << 12; /* per edge (plan P4b §4.2) */

/* m * w where a zero weight adds nothing, even against an infinite bound
 * (deriv_bound is +inf on a box at a break; a zero pcurve error makes the
 * box a point, and inf * 0 would be NaN) */
double weighted(double m, double w)
{
  return w == 0 ? 0.0 : m * w;
}

} // namespace

PcurveComponents PcurveGeom::components(double a, double b) const
{
  PcurveComponents c;
  if (graph) {
    const Fn1D &f = graph->f;
    const Range rv = f.range(a, b, 0);
    c.U1 = 1;
    c.V1 = f.range(a, b, 1).abs_max();
    c.V2 = f.range(a, b, 2).abs_max();
    /* u = lambda exactly (Graph2Eval), so only v is padded: a subrange that
     * ends at a surface break in u (a reference break of slope3) then stays
     * on its side, where deriv_bound is finite */
    c.box = {{a, b}, {rv.lo - pe, rv.hi + pe}};
    return c;
  }
  if (segment) {
    const double *p = segment->p;
    const double du = p[2] - p[0], dv = p[3] - p[1];
    c.U1 = std::fabs(du);
    c.V1 = std::fabs(dv);
    const double ua = p[0] + a * du, ub = p[0] + b * du, va = p[1] + a * dv, vb = p[1] + b * dv;
    const double pu = up(gamma_n(3) * (std::fabs(p[0]) + std::fabs(p[2]))) + pe;
    const double pv = up(gamma_n(3) * (std::fabs(p[1]) + std::fabs(p[3]))) + pe;
    c.box = {{std::min(ua, ub) - pu, std::max(ua, ub) + pu}, {std::min(va, vb) - pv, std::max(va, vb) + pv}};
    return c;
  }
  /* an implicit curved pcurve: the carrier's own bounds (a norm bound
   * bounds each component) */
  c.U1 = c.V1 = eval->deriv_bound(a, b, 1);
  c.U2 = c.V2 = eval->deriv_bound(a, b, 2);
  const Box<2> bx = bounds(*eval, a, b);
  c.box = {{bx.lo[0] - pe, bx.hi[0] + pe}, {bx.lo[1] - pe, bx.hi[1] + pe}};
  return c;
}

Vec<3> DeviationEdge::point(double lam, Side side) const
{
  if (carrier) {
    Vec<3> x;
    carrier->eval(lam, 0, &x, side);
    return x;
  }
  return Vec<3>(p0[0] + lam * (p1[0] - p0[0]), p0[1] + lam * (p1[1] - p0[1]), p0[2] + lam * (p1[2] - p0[2]));
}

double DeviationEdge::error() const
{
  if (carrier) {
    return carrier->eval_error();
  }
  double m = 0;
  for (int i = 0; i < 3; i++) {
    m = std::max(m, std::fabs(p0[i]) + std::fabs(p1[i]));
  }
  return up(kSqrt3Up * gamma_n(4) * m);
}

double deviation_bound(
    const DeviationEdge &edge, const PcurveGeom &pc, const SurfaceEval &ev, int piece, double lo, double hi, double tol)
{
  /* cuts: the carrier's, the pcurve's and the surface's special parameters */
  std::vector<double> cuts = {lo, hi};
  util::Vector<SpecialParam> sp;
  if (edge.carrier) {
    edge.carrier->special_params(lo, hi, sp);
  }
  pc.eval->special_params(lo, hi, sp);
  bool mapped = false; /* a surface break mapped through a slanted segment2 */
  {
    util::Vector<SpecialParam> su;
    if (pc.graph) {
      ev.special_u(lo, hi, su);
      for (const SpecialParam &x : su) {
        sp.append(x);
      }
    }
    else if (pc.segment && pc.segment->p[2] != pc.segment->p[0]) {
      const double u0 = pc.segment->p[0], u1 = pc.segment->p[2];
      ev.special_u(std::min(u0, u1), std::max(u0, u1), su);
      for (const SpecialParam &x : su) {
        sp.append({(x.t - u0) / (u1 - u0), x.continuity});
        mapped = true;
      }
    }
  }
  for (const SpecialParam &x : sp) {
    if (x.t > lo && x.t < hi) {
      cuts.push_back(x.t);
    }
  }
  std::sort(cuts.begin(), cuts.end());
  cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

  const double cerr = edge.error(), se0 = ev.eval_error();
  auto dev = [&](double lam, Side side) {
    Vec<2> q;
    pc.eval->eval(lam, 0, &q, side);
    Vec<3> s;
    ev.eval_piece(q[0], q[1], 0, &s, piece, pc.u_side(side));
    const Vec<3> x = edge.point(lam, side);
    const double dx = x[0] - s[0], dy = x[1] - s[1], dz = x[2] - s[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
  };
  std::vector<std::pair<double, double>> todo;
  for (size_t i = 0; i + 1 < cuts.size(); i++) {
    todo.push_back({cuts[i], cuts[i + 1]});
  }
  int n = int(todo.size());
  double worst = 0;
  while (!todo.empty()) {
    const auto [a, b] = todo.back();
    todo.pop_back();
    const double da = dev(a, Side::Above), db = dev(b, Side::Below);
    if (!std::isfinite(da) || !std::isfinite(db)) {
      return INFINITY;
    }
    const PcurveComponents cp = pc.components(a, b);
    const double Ms = ev.deriv_bound_piece(cp.box, 1, 0, piece), Mt = ev.deriv_bound_piece(cp.box, 0, 1, piece);
    const double Mss = ev.deriv_bound_piece(cp.box, 2, 0, piece), Mst = ev.deriv_bound_piece(cp.box, 1, 1, piece);
    const double Mtt = ev.deriv_bound_piece(cp.box, 0, 2, piece);
    /* (S o gamma)'' = S_ss u'^2 + 2 S_st u'v' + S_tt v'^2 + S_s u'' + S_t v'' */
    double sg2 = 0;
    auto acc = [&](double m, double w) {
      if (w != 0) {
        sg2 += m * w; /* an infinite m with a zero weight adds nothing */
      }
    };
    acc(Mss, cp.U1 * cp.U1);
    acc(2 * Mst, cp.U1 * cp.V1);
    acc(Mtt, cp.V1 * cp.V1);
    acc(Ms, cp.U2);
    acc(Mt, cp.V2);
    const double c2 = edge.carrier ? edge.carrier->deriv_bound(a, b, 2) : 0.0;
    const double M2 = up(up(c2 + sg2) * (1 + gamma_n(8)));
    double err = cerr + se0 + weighted(up(Ms + Mt), pc.pe);
    if (mapped) {
      /* a cut at a mapped surface break misses it by a few ulps of lambda */
      err += up(8 * kUnit * (Ms * cp.U1 + Mt * cp.V1));
    }
    err = up(err * (1 + gamma_n(4)));
    const double ends = std::max(da, db);
    if (!within_tol(ends - err, tol)) {
      return INFINITY; /* definite: an end is off by more than the tolerance */
    }
    const double h = b - a;
    const double bound = up(ends + err + up(h * h * 0.125) * M2);
    if (within_tol(bound, tol)) {
      worst = std::max(worst, bound);
      continue;
    }
    if (n >= kMaxSubranges || !(a < b) || !(a + 0.5 * h > a && a + 0.5 * h < b)) {
      return INFINITY; /* inconclusive within the cap */
    }
    const double mid = a + 0.5 * h;
    todo.push_back({a, mid});
    todo.push_back({mid, b});
    n++;
  }
  return worst;
}

} // namespace ubertopo::curves
