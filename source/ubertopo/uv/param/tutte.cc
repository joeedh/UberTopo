/* Tutte's embedding (tutte.h). */

#include "ubertopo/uv/param/tutte.h"

#include <algorithm>
#include <cmath>

#include "litestl/math/detmath.h"
#include "litestl/solve/ldlt.h"
#include "ubertopo/uv/param/accept.h"
#include "ubertopo/uv/param/lscm.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;
namespace detmath = litestl::math::detmath;
using topo::NONE;

const char *tutte_weights_name(TutteWeights w)
{
  return w == TutteWeights::MeanValue ? "mean-value" : "uniform";
}

namespace {

constexpr double kPi = 3.141592653589793;

double dist3(const double3 &a, const double3 &b)
{
  const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}

double loop_length(const ChartSet &cs, uint32_t l)
{
  const std::span<const uint32_t> lp = cs.loop(l);
  double len = 0.0;
  for (size_t i = 0; i < lp.size(); i++) {
    len += dist3(cs.uv_pos[int(lp[i])], cs.uv_pos[int(lp[(i + 1) % lp.size()])]);
  }
  return len;
}

ident::PersistentId loop_min_id(const ChartSet &cs, uint32_t l)
{
  const std::span<const uint32_t> lp = cs.loop(l);
  ident::PersistentId m = cs.uv_id[int(lp[0])];
  for (const uint32_t u : lp) {
    m = std::min(m, cs.uv_id[int(u)]);
  }
  return m;
}

/* a directed weight: w_ij, row i, column j (chart-local vertex numbers) */
struct Wt {
  int32_t i, j;
  double w;
};

/* a nonsymmetric CSR matrix, rows by reduced index */
struct Csr {
  int32_t n = 0;
  util::Vector<int32_t> ptr, col;
  util::Vector<double> val;

  void multiply(const double *x, double *y) const
  {
    for (int32_t r = 0; r < n; r++) {
      double s = 0.0;
      for (int32_t k = ptr[r]; k < ptr[r + 1]; k++) {
        s += val[k] * x[col[k]];
      }
      y[r] = s;
    }
  }
};

double dot(const double *a, const double *b, int32_t n)
{
  double s = 0.0;
  for (int32_t i = 0; i < n; i++) {
    s += a[i] * b[i];
  }
  return s;
}

struct GmresResult {
  int32_t iterations = 0;
  bool converged = false;
  bool decreasing = false; /* the last restart lowered the residual */
  bool failed = false;     /* the preconditioner's solve failed */
};

/* Right-preconditioned restarted GMRES with modified Gram-Schmidt; x holds
 * the start and the result. It stops when the componentwise backward error
 * (Oettli and Prager), max_i |r_i| / ((|A| |x|)_i + |b_i|), is at most
 * tol_rel: a residual relative to |b| has a rounding floor of about
 * eps |A| |x| / |b|, which a chart with short edges (large mean-value
 * weights) puts above any fixed tolerance, and a normwise backward error is
 * dominated by those large rows and lets the small ones go unsolved. Within
 * a restart the Arnoldi estimate is driven to 2^-8 tol_rel |b|: on an
 * ill-conditioned chart it drifts from the true residual, and stopping on
 * it ends restarts early without progress (G6). */
GmresResult gmres(const Csr &a, const solve::Ldlt &m, const double *b, double *x, double tol_rel, int32_t max_iter,
                  int32_t restart)
{
  GmresResult res;
  const int32_t n = a.n;
  const double bnorm = std::sqrt(dot(b, b, n));
  util::Vector<double> r, w, z, t;
  r.resize(n);
  w.resize(n);
  z.resize(n);
  t.resize(n);
  auto residual = [&]() {
    a.multiply(x, r.data());
    for (int32_t i = 0; i < n; i++) {
      r[i] = b[i] - r[i];
    }
    return std::sqrt(dot(r.data(), r.data(), n));
  };
  if (!(bnorm > 0.0)) {
    for (int32_t i = 0; i < n; i++) {
      x[i] = 0.0;
    }
    res.converged = true;
    return res;
  }
  /* r must hold the current residual */
  auto omega = [&]() {
    double worst = 0.0;
    for (int32_t i = 0; i < n; i++) {
      double s = std::fabs(b[i]);
      for (int32_t k = a.ptr[i]; k < a.ptr[i + 1]; k++) {
        s += std::fabs(a.val[k] * x[a.col[k]]);
      }
      const double e = s > 0.0 ? std::fabs(r[i]) / s : (r[i] == 0.0 ? 0.0 : INFINITY);
      worst = e > worst || e != e ? e : worst;
    }
    return worst;
  };
  auto backward_ok = [&]() { return omega() <= tol_rel; };
  const double tol = tol_rel * bnorm;
  const int32_t m1 = std::max<int32_t>(1, restart);
  util::Vector<double> V;
  V.resize(size_t(m1 + 1) * size_t(n));
  util::Vector<double> H, cs, sn, g, y;
  H.resize((m1 + 1) * m1);
  cs.resize(m1);
  sn.resize(m1);
  g.resize(m1 + 1);
  y.resize(m1);
  double beta = residual();
  while (true) {
    if (!std::isfinite(beta)) {
      res.failed = true;
      return res;
    }
    if (beta <= tol || backward_ok()) {
      res.converged = true;
      return res;
    }
    if (res.iterations >= max_iter) {
      return res;
    }
    for (int32_t i = 0; i < n; i++) {
      V[i] = r[i] / beta;
    }
    for (int32_t i = 0; i <= m1; i++) {
      g[i] = 0.0;
    }
    g[0] = beta;
    int32_t k = 0;
    for (int32_t j = 0; j < m1 && res.iterations < max_iter; j++) {
      double *vj = V.data() + size_t(j) * n;
      if (m.solve(util::span<const double>(vj, size_t(n)), util::span<double>(z.data(), size_t(n))) !=
          solve::Status::Ok)
      {
        res.failed = true;
        return res;
      }
      a.multiply(z.data(), w.data());
      res.iterations++;
      for (int32_t i = 0; i <= j; i++) {
        const double *vi = V.data() + size_t(i) * n;
        const double h = dot(w.data(), vi, n);
        H[i * m1 + j] = h;
        for (int32_t q = 0; q < n; q++) {
          w[q] -= h * vi[q];
        }
      }
      const double hn = std::sqrt(dot(w.data(), w.data(), n));
      H[(j + 1) * m1 + j] = hn;
      for (int32_t i = 0; i < j; i++) {
        const double h0 = H[i * m1 + j], h1 = H[(i + 1) * m1 + j];
        H[i * m1 + j] = cs[i] * h0 + sn[i] * h1;
        H[(i + 1) * m1 + j] = -sn[i] * h0 + cs[i] * h1;
      }
      const double hjj = H[j * m1 + j], hj1 = H[(j + 1) * m1 + j];
      const double rho = std::sqrt(hjj * hjj + hj1 * hj1);
      if (rho > 0.0) {
        cs[j] = hjj / rho;
        sn[j] = hj1 / rho;
      }
      else {
        cs[j] = 1.0;
        sn[j] = 0.0;
      }
      H[j * m1 + j] = rho;
      H[(j + 1) * m1 + j] = 0.0;
      g[j + 1] = -sn[j] * g[j];
      g[j] = cs[j] * g[j];
      k = j + 1;
      if (hn > 0.0) {
        double *vn = V.data() + size_t(j + 1) * n;
        for (int32_t q = 0; q < n; q++) {
          vn[q] = w[q] / hn;
        }
      }
      if (std::fabs(g[j + 1]) <= 0x1p-8 * tol || !(hn > 0.0)) {
        break;
      }
    }
    /* y = H^-1 g, upper triangular */
    for (int32_t i = k - 1; i >= 0; i--) {
      double s = g[i];
      for (int32_t q = i + 1; q < k; q++) {
        s -= H[i * m1 + q] * y[q];
      }
      y[i] = H[i * m1 + i] != 0.0 ? s / H[i * m1 + i] : 0.0;
    }
    for (int32_t q = 0; q < n; q++) {
      double s = 0.0;
      for (int32_t i = 0; i < k; i++) {
        s += y[i] * V[size_t(i) * n + q];
      }
      t[q] = s;
    }
    if (m.solve(util::span<const double>(t.data(), size_t(n)), util::span<double>(z.data(), size_t(n))) !=
        solve::Status::Ok)
    {
      res.failed = true;
      return res;
    }
    for (int32_t q = 0; q < n; q++) {
      x[q] += z[q];
    }
    const double nb = residual();
    res.decreasing = nb < beta;
    if (!res.decreasing) {
      /* stagnation: no restart can help */
      res.converged = nb <= tol || backward_ok();
      return res;
    }
    beta = nb;
  }
}

/* tan(alpha / 2) at a corner with edges of lengths la and lb, |cross| and
 * dot; clamped to the angle range [eps, pi - eps] if asked */
double half_tan(double la, double lb, double cross, double dotp, bool clamp, double eps)
{
  if (!clamp) {
    const double den = la * lb + dotp;
    return den > 0.0 ? cross / den : 0.0;
  }
  double alpha = detmath::atan2(cross, dotp);
  alpha = std::min(std::max(alpha, eps), kPi - eps);
  double s, c;
  detmath::sincos(0.5 * alpha, &s, &c);
  return s / c;
}

} // namespace

uint32_t tutte_outer_loop(const ChartSet &cs, uint32_t c)
{
  const ChartView v = cs.chart(c);
  uint32_t best = NONE;
  double best_len = 0.0;
  for (uint32_t l = v.loop_begin; l < v.loop_end; l++) {
    if (cs.loop(l).size() == 0) {
      continue;
    }
    const double len = loop_length(cs, l);
    if (best == NONE || len > best_len || (len == best_len && loop_min_id(cs, l) < loop_min_id(cs, best))) {
      best = l;
      best_len = len;
    }
  }
  return best;
}

bool tutte_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const TutteOptions &opt,
                 util::Vector<double2> &uv, ChartReport &rep, const char *&reason)
{
  const ChartView v = cs.chart(c);
  const int32_t nuv = int32_t(v.uv_count());
  const uint32_t u0 = v.uv_begin;
  const uint32_t outer = tutte_outer_loop(cs, c);
  if (outer == NONE || cs.loop(outer).size() < 3) {
    reason = "the chart's boundary has fewer than three vertices";
    return false;
  }
  rep.budget_iterations += 2 * opt.budget.iterations;
  rep.budget_evaluations += 2 * opt.budget.evaluations;

  /* vertices: the chart's UV vertices, then one virtual vertex per hole */
  util::Vector<double3> pos;
  pos.resize(nuv);
  for (int32_t i = 0; i < nuv; i++) {
    pos[i] = cs.uv_pos[int(u0 + uint32_t(i))];
  }
  util::Vector<uint32_t> holes;
  for (uint32_t l = v.loop_begin; l < v.loop_end; l++) {
    if (l != outer && cs.loop(l).size() >= 1) {
      holes.append(l);
    }
  }
  for (const uint32_t l : holes) {
    double3 m(0.0, 0.0, 0.0);
    for (const uint32_t u : cs.loop(l)) {
      const double3 &p = cs.uv_pos[int(u)];
      m = double3(m[0] + p[0], m[1] + p[1], m[2] + p[2]);
    }
    const double k = 1.0 / double(cs.loop(l).size());
    pos.append(double3(m[0] * k, m[1] * k, m[2] * k));
  }
  const int32_t nv = pos.size();

  /* the triangles: the operator set, then the fans */
  struct Tri {
    int32_t v[3];
    TriFrame f;
    TriClass cls;
  };
  util::Vector<Tri> tris;
  for (uint32_t t = v.op_begin; t < v.op_end; t++) {
    const auto &tv = cs.op.verts[int(t)];
    tris.append(Tri{{int32_t(tv[0] - u0), int32_t(tv[1] - u0), int32_t(tv[2] - u0)}, cs.op.frame[int(t)], op_cls[t]});
  }
  for (int h = 0; h < holes.size(); h++) {
    const std::span<const uint32_t> lp = cs.loop(holes[h]);
    const int32_t vh = nuv + h;
    for (size_t i = 0; i < lp.size(); i++) {
      const int32_t a = int32_t(lp[i] - u0), b = int32_t(lp[(i + 1) % lp.size()] - u0);
      if (a == b) {
        continue;
      }
      Tri t{{vh, a, b}, tri_frame(pos[vh], pos[a], pos[b]), classify(pos[vh], pos[a], pos[b])};
      tris.append(t);
    }
  }

  /* the weights */
  double mean_w = 0.0;
  {
    uint32_t cnt = 0;
    for (const Tri &t : tris) {
      const ClassPolicy &p = opt.policy.of(t.cls);
      if (p.weight > 0.0) {
        mean_w += p.weight;
        cnt++;
      }
    }
    mean_w = cnt ? mean_w / double(cnt) : 1.0;
  }
  util::Vector<Wt> wts;
  for (const Tri &t : tris) {
    const ClassPolicy &p = opt.policy.of(t.cls);
    const double cw = p.weight > 0.0 ? p.weight :
                      (p.stand_in == StandIn::OwnTerm ? p.stand_in_weight * mean_w : 0.0);
    if (!(cw > 0.0)) {
      continue;
    }
    if (opt.weights == TutteWeights::Uniform) {
      for (int e = 0; e < 3; e++) {
        const int32_t a = t.v[e], b = t.v[(e + 1) % 3];
        wts.append(Wt{a, b, 0.5 * cw});
        wts.append(Wt{b, a, 0.5 * cw});
      }
      continue;
    }
    /* mean value: from the frame, corners (0,0), (x1,0), (x2,y2) */
    const TriFrame &f = t.f;
    const double l01 = f.x1, l02 = std::sqrt(f.x2 * f.x2 + f.y2 * f.y2);
    const double dx = f.x2 - f.x1, l12 = std::sqrt(dx * dx + f.y2 * f.y2);
    const double cross = std::fabs(f.x1 * f.y2);
    const bool clamp = t.cls == TriClass::Cap || t.cls == TriClass::NearDegenerate;
    const double eps = opt.policy.abf_min_angle;
    /* corner 0: to 1 (l01) and 2 (l02); corner 1: to 2 (l12) and 0 (l01);
     * corner 2: to 0 (l02) and 1 (l12) */
    const double t0 = half_tan(l01, l02, cross, f.x1 * f.x2, clamp, eps);
    const double t1 = half_tan(l12, l01, cross, -dx * f.x1, clamp, eps);
    const double t2 = half_tan(l02, l12, cross, f.x2 * dx + f.y2 * f.y2, clamp, eps);
    auto add = [&](int32_t i, int32_t j, double tn, double len) {
      if (len > 0.0 && tn > 0.0) {
        wts.append(Wt{i, j, cw * tn / len});
      }
    };
    add(t.v[0], t.v[1], t0, l01);
    add(t.v[0], t.v[2], t0, l02);
    add(t.v[1], t.v[2], t1, l12);
    add(t.v[1], t.v[0], t1, l01);
    add(t.v[2], t.v[0], t2, l02);
    add(t.v[2], t.v[1], t2, l12);
  }

  /* the boundary on the circle */
  const std::span<const uint32_t> lp = cs.loop(outer);
  const size_t m = lp.size();
  size_t start = 0;
  for (size_t i = 1; i < m; i++) {
    const ident::PersistentId &a = cs.uv_id[int(lp[i])], &b = cs.uv_id[int(lp[start])];
    if (a < b || (a == b && lp[i] < lp[start])) {
      start = i;
    }
  }
  util::Vector<double> arc;
  arc.resize(int(m) + 1);
  arc[0] = 0.0;
  for (size_t i = 0; i < m; i++) {
    const uint32_t a = lp[(start + i) % m], b = lp[(start + i + 1) % m];
    arc[int(i) + 1] = arc[int(i)] + dist3(cs.uv_pos[int(a)], cs.uv_pos[int(b)]);
  }
  const double L = arc[int(m)];
  if (!(L > 0.0) || !std::isfinite(L)) {
    reason = "the chart's outer boundary has zero length";
    return false;
  }
  const double R = L / (2.0 * kPi);
  util::Vector<double2> x;
  x.resize(nv);
  util::Vector<int32_t> red; /* vertex -> reduced index, -1 on the boundary */
  red.resize(nv);
  for (int32_t i = 0; i < nv; i++) {
    red[i] = 0;
    x[i] = double2(0.0, 0.0);
  }
  for (size_t i = 0; i < m; i++) {
    const int32_t vi = int32_t(lp[(start + i) % m] - u0);
    double s, co;
    detmath::sincos(2.0 * kPi * (arc[int(i)] / L), &s, &co);
    x[vi] = double2(R * co, R * s);
    red[vi] = -1;
  }
  int32_t nf = 0;
  for (int32_t i = 0; i < nv; i++) {
    if (red[i] == 0) {
      red[i] = nf++;
    }
  }

  util::Vector<double2> outx;
  outx.resize(nuv);
  if (nf == 0) {
    for (int32_t i = 0; i < nuv; i++) {
      outx[i] = x[i];
    }
  }
  else {
    /* merge the directed weights: sorted by (i, j), summed in that order */
    std::stable_sort(wts.data(), wts.data() + wts.size(),
                     [](const Wt &a, const Wt &b) { return a.i != b.i ? a.i < b.i : a.j < b.j; });
    util::Vector<Wt> w;
    for (const Wt &e : wts) {
      if (e.i == e.j) {
        continue;
      }
      if (w.size() && w.last().i == e.i && w.last().j == e.j) {
        w.last().w += e.w;
      }
      else {
        w.append(e);
      }
    }
    /* symmetric halves for the preconditioner: (i, j, w/2) and (j, i, w/2) */
    util::Vector<Wt> sw;
    for (const Wt &e : w) {
      sw.append(Wt{e.i, e.j, 0.5 * e.w});
      sw.append(Wt{e.j, e.i, 0.5 * e.w});
    }
    std::stable_sort(sw.data(), sw.data() + sw.size(),
                     [](const Wt &a, const Wt &b) { return a.i != b.i ? a.i < b.i : a.j < b.j; });
    util::Vector<Wt> sm;
    for (const Wt &e : sw) {
      if (sm.size() && sm.last().i == e.i && sm.last().j == e.j) {
        sm.last().w += e.w;
      }
      else {
        sm.append(e);
      }
    }

    /* A (nonsymmetric, full rows) and its right-hand sides */
    Csr A;
    A.n = nf;
    A.ptr.resize(nf + 1);
    util::Vector<double> bu, bv;
    bu.resize(nf);
    bv.resize(nf);
    {
      int k = 0;
      for (int32_t i = 0; i < nv; i++) {
        if (red[i] < 0) {
          while (k < w.size() && w[k].i == i) {
            k++;
          }
          continue;
        }
        const int32_t r = red[i];
        A.ptr[r] = A.col.size();
        double diag = 0.0, su = 0.0, svv = 0.0;
        const int d_at = A.col.size();
        A.col.append(r);
        A.val.append(0.0);
        while (k < w.size() && w[k].i == i) {
          const Wt &e = w[k++];
          diag += e.w;
          if (red[e.j] >= 0) {
            A.col.append(red[e.j]);
            A.val.append(-e.w);
          }
          else {
            su += e.w * x[e.j][0];
            svv += e.w * x[e.j][1];
          }
        }
        A.val[d_at] = diag;
        bu[r] = su;
        bv[r] = svv;
      }
      A.ptr[nf] = A.col.size();
    }
    /* M: the symmetrized system, upper storage, rows sorted */
    util::Vector<int32_t> mptr, mcol;
    util::Vector<double> mval;
    mptr.resize(nf + 1);
    {
      int k = 0;
      for (int32_t i = 0; i < nv; i++) {
        if (red[i] < 0) {
          while (k < sm.size() && sm[k].i == i) {
            k++;
          }
          continue;
        }
        const int32_t r = red[i];
        mptr[r] = mcol.size();
        const int d_at = mcol.size();
        mcol.append(r);
        mval.append(0.0);
        double diag = 0.0;
        /* the off-diagonal columns of row r, by reduced index */
        util::Vector<std::pair<int32_t, double>, 16> off;
        while (k < sm.size() && sm[k].i == i) {
          const Wt &e = sm[k++];
          diag += e.w;
          if (red[e.j] > r) {
            off.append({red[e.j], -e.w});
          }
        }
        std::sort(off.data(), off.data() + off.size());
        for (const auto &o : off) {
          mcol.append(o.first);
          mval.append(o.second);
        }
        mval[d_at] = diag;
      }
      mptr[nf] = mcol.size();
    }
    solve::CsrView mv;
    mv.n = nf;
    mv.row_ptr = mptr.data();
    mv.cols = mcol.data();
    mv.vals = mval.data();
    mv.storage = solve::Storage::Upper;
    solve::LdltOptions lo;
    lo.pivot_rel = opt.pivot_rel;
    solve::Ldlt ldlt(lo);
    if (ldlt.compute(mv) != solve::Status::Ok) {
      reason = "Tutte's preconditioner (the symmetrized Laplacian) failed to factor";
      return false;
    }
    /* the columns of A's rows needn't be sorted for the product; GMRES from
     * the preconditioner's solution */
    util::Vector<double> xu, xv;
    xu.resize(nf);
    xv.resize(nf);
    if (ldlt.solve(util::span<const double>(bu.data(), size_t(nf)), util::span<double>(xu.data(), size_t(nf))) !=
            solve::Status::Ok ||
        ldlt.solve(util::span<const double>(bv.data(), size_t(nf)), util::span<double>(xv.data(), size_t(nf))) !=
            solve::Status::Ok)
    {
      reason = "Tutte's preconditioner failed to solve";
      return false;
    }
    const GmresResult gu =
        gmres(A, ldlt, bu.data(), xu.data(), opt.residual_rel, opt.budget.iterations, opt.restart);
    const GmresResult gv =
        gmres(A, ldlt, bv.data(), xv.data(), opt.residual_rel, opt.budget.iterations, opt.restart);
    rep.iterations += gu.iterations + gv.iterations;
    rep.evaluations += gu.iterations + gv.iterations;
    if (gu.failed || gv.failed) {
      reason = "Tutte's GMRES failed (a value isn't finite)";
      return false;
    }
    auto ok = [&](const GmresResult &g) {
      return g.converged || (g.decreasing && g.iterations >= opt.budget.iterations);
    };
    rep.converged = ok(gu) && ok(gv);
    for (int32_t i = 0; i < nuv; i++) {
      outx[i] = red[i] < 0 ? x[i] : double2(xu[red[i]], xv[red[i]]);
    }
  }
  if (nf == 0) {
    rep.converged = 1;
  }

  place_unpinned(cs, c, std::span<double2>(outx.data(), size_t(nuv)), false);
  const double down = std::ldexp(1.0, -cs.info[int(c)].scale_log2);
  uv.resize(nuv);
  for (int32_t i = 0; i < nuv; i++) {
    uv[i] = double2(outx[i][0] * down, outx[i][1] * down);
  }
  rep.solved = 1;
  return true;
}

void TutteMethod::run(const MethodInput &in, MethodOutput &out) const
{
  const ChartSet &cs = *in.cs;
  util::Vector<TriClass> op_cls, judge_cls;
  classify_tris(cs, cs.op, op_cls);
  classify_tris(cs, cs.judge, judge_cls);
  const std::span<const TriClass> ops(op_cls.data(), op_cls.size());
  AcceptOptions aopt;
  run_single_stage(in, out, std::span<const TriClass>(judge_cls.data(), judge_cls.size()), aopt,
                   [&](uint32_t c, util::Vector<double2> &uv, ChartReport &rep, const char *&reason) {
                     return tutte_chart(cs, c, ops, opt, uv, rep, reason);
                   });
}

} // namespace ubertopo::uv
