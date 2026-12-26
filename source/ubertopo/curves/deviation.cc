#include "ubertopo/curves/deviation.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace ubertopo::curves {

namespace {

constexpr int kMaxSubranges = 1 << 12; /* per edge (plan P4b §4.2) */

/* A subrange of lambda, and the strip of u between two neighbouring surface
 * breaks that it lies in (all of u where the breaks need no mapping). */
struct Subrange {
  double a, b;
  double ulo = -INFINITY, uhi = INFINITY;
};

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
  util::Vector<SpecialParam> sp;
  if (edge.carrier) {
    edge.carrier->special_params(lo, hi, sp);
  }
  pc.eval->special_params(lo, hi, sp);
  /* A slanted segment2 crosses the surface's breaks at rounded lambdas. Each
   * strip between two breaks is therefore proved by itself: its samples are
   * taken on its own side of its breaks, and its box ends at them. A strip
   * can be a single rounded lambda (breaks a few ulps apart, or at an end). */
  std::vector<Subrange> strips;
  bool mapped = false;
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
      const double umin = std::min(u0, u1), umax = std::max(u0, u1);
      /* wider than the padding of components(): every break that a box could
       * reach past the segment's ends limits its first or last strip */
      const double w = up(gamma_n(16) * (std::fabs(u0) + std::fabs(u1))) + pc.pe;
      ev.special_u(umin - w, umax + w, su);
      double below = -INFINITY, above = INFINITY;
      std::vector<double> inside;
      for (const SpecialParam &x : su) {
        if (x.t <= umin) {
          below = std::max(below, x.t);
        }
        else if (x.t >= umax) {
          above = std::min(above, x.t);
        }
        else {
          inside.push_back(x.t);
        }
      }
      std::sort(inside.begin(), inside.end());
      inside.erase(std::unique(inside.begin(), inside.end()), inside.end());
      mapped = !inside.empty();
      const bool rising = u0 < u1;
      if (!rising) {
        std::reverse(inside.begin(), inside.end());
      }
      double t0 = lo, x0 = rising ? below : above;
      for (size_t i = 0; i <= inside.size(); i++) {
        const bool last = i == inside.size();
        const double x1 = last ? (rising ? above : below) : inside[i];
        const double t1 = last ? hi : (x1 - u0) / (u1 - u0);
        const double a = std::max(lo, t0), b = std::min(hi, t1);
        if (a <= b) {
          strips.push_back({a, b, rising ? x0 : x1, rising ? x1 : x0});
        }
        t0 = t1;
        x0 = x1;
      }
    }
  }
  if (strips.empty()) {
    strips.push_back({lo, hi});
  }
  std::vector<Subrange> todo;
  for (const Subrange &s : strips) {
    std::vector<double> cuts = {s.a, s.b};
    for (const SpecialParam &x : sp) {
      if (x.t > s.a && x.t < s.b) {
        cuts.push_back(x.t);
      }
    }
    std::sort(cuts.begin(), cuts.end());
    if (!mapped || s.a < s.b) {
      cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    }
    for (size_t i = 0; i + 1 < cuts.size(); i++) {
      todo.push_back({cuts[i], cuts[i + 1], s.ulo, s.uhi});
    }
  }

  const double cerr = edge.error(), se0 = ev.eval_error();
  double chord = 0; /* bounds |edge'| of a straight edge */
  for (int i = 0; i < 3 && !edge.carrier; i++) {
    chord = up(chord + std::fabs(edge.p1[i] - edge.p0[i]));
  }
  auto dev = [&](double lam, Side side, const Subrange &r) {
    Vec<2> q;
    pc.eval->eval(lam, 0, &q, side);
    Side su = pc.u_side(side);
    /* A u that rounds onto or past a break is put on it and evaluated on the
     * strip's side. The exact u is in the strip, so this moves it closer. */
    if (q[0] >= r.uhi) {
      q[0] = r.uhi;
      su = Side::Below;
    }
    else if (q[0] <= r.ulo) {
      q[0] = r.ulo;
      su = Side::Above;
    }
    Vec<3> s;
    ev.eval_piece(q[0], q[1], 0, &s, piece, su);
    const Vec<3> x = edge.point(lam, side);
    const double dx = x[0] - s[0], dy = x[1] - s[1], dz = x[2] - s[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
  };
  int n = int(todo.size());
  double worst = 0;
  while (!todo.empty()) {
    const Subrange r = todo.back();
    const double a = r.a, b = r.b;
    todo.pop_back();
    const double da = dev(a, Side::Above, r), db = dev(b, Side::Below, r);
    if (!std::isfinite(da) || !std::isfinite(db)) {
      return INFINITY;
    }
    PcurveComponents cp = pc.components(a, b);
    cp.box.u.lo = std::max(cp.box.u.lo, r.ulo);
    cp.box.u.hi = std::min(cp.box.u.hi, r.uhi);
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
    const double c1 = !mapped ? 0.0 : edge.carrier ? edge.carrier->deriv_bound(a, b, 1) : chord;
    const double M2 = up(up(c2 + sg2) * (1 + gamma_n(8)));
    double err = cerr + se0 + weighted(up(Ms + Mt), pc.pe);
    if (mapped) {
      /* a cut at a mapped surface break misses it by a few ulps of lambda,
       * along which both the edge and S(pcurve) move */
      err += up(8 * kUnit * (c1 + Ms * cp.U1 + Mt * cp.V1));
    }
    err = up(err * (1 + gamma_n(4)));
    const double ends = std::max(da, db);
    if (!within_tol(ends - err, tol)) {
      return INFINITY; /* definite: an end is off by more than the tolerance */
    }
    const double h = b - a;
    const double hw = mapped ? h + 8 * kUnit : h; /* the exact breaks can lie outside [a, b] */
    const double bound = up(ends + err + up(hw * hw * 0.125) * M2);
    if (within_tol(bound, tol)) {
      worst = std::max(worst, bound);
      continue;
    }
    if (n >= kMaxSubranges || !(a < b) || !(a + 0.5 * h > a && a + 0.5 * h < b)) {
      return INFINITY; /* inconclusive within the cap */
    }
    const double mid = a + 0.5 * h;
    todo.push_back({a, mid, r.ulo, r.uhi});
    todo.push_back({mid, b, r.ulo, r.uhi});
    n++;
  }
  return worst;
}

} // namespace ubertopo::curves
