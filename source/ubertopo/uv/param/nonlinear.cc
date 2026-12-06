/* The nonlinear recipes' term kinds (nonlinear.h). */

#include "ubertopo/uv/param/nonlinear.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::double2;

SignedSvd2 signed_svd2(double a, double b, double c, double d)
{
  SignedSvd2 s;
  const double ar = 0.5 * (a + d), ai = 0.5 * (c - b);
  const double br = 0.5 * (a - d), bi = 0.5 * (b + c);
  const double na = std::sqrt(ar * ar + ai * ai);
  const double nb = std::sqrt(br * br + bi * bi);
  s.s1 = na + nb;
  s.s2 = na - nb;
  if (na > 0.0) {
    s.ca = ar / na;
    s.sa = ai / na;
  }
  if (nb > 0.0) {
    s.cb = br / nb;
    s.sb = bi / nb;
  }
  return s;
}

const char *iso_energy_name(IsoEnergy e)
{
  return e == IsoEnergy::Arap ? "arap" : "symmetric-dirichlet";
}

bool jacobian_coef(const TriFrame &f, JacobianCoef &out)
{
  if (!(f.x1 > 0.0) || !(f.y2 > 0.0)) {
    return false;
  }
  const double ix = 1.0 / f.x1, iy = 1.0 / f.y2;
  out.g1 = ix;
  out.h0 = (f.x2 * ix - 1.0) * iy;
  out.h1 = -f.x2 * ix * iy;
  out.h2 = iy;
  out.area = 0.5 * f.x1 * f.y2;
  return std::isfinite(out.h0) && std::isfinite(out.h1) && std::isfinite(out.h2);
}

IsoDerivs iso_derivs(IsoEnergy e, double scale, double s1, double s2)
{
  IsoDerivs r;
  if (e == IsoEnergy::Arap) {
    const double d1 = s1 - scale, d2 = s2 - scale;
    r.psi = d1 * d1 + d2 * d2;
    r.p1 = 2.0 * d1;
    r.p2 = 2.0 * d2;
    r.p11 = 2.0;
    r.p22 = 2.0;
    r.flip = 2.0;
    /* (p1 + p2) / (s1 + s2); s1 + s2 = 2 |alpha| >= 0, and at 0 the twist
     * eigenvalue is -infinity, which projection clamps to 0 */
    const double sum = s1 + s2;
    r.twist = sum > 0.0 ? 2.0 - 4.0 * scale / sum : 0.0;
    return r;
  }
  /* symmetric Dirichlet */
  const double i1 = 1.0 / s1, i2 = 1.0 / s2;
  const double q1 = s1 - i1, q2 = s2 - i2;
  r.psi = q1 * q1 + q2 * q2;
  const double i1_3 = i1 * i1 * i1, i2_3 = i2 * i2 * i2;
  r.p1 = 2.0 * (s1 - i1_3);
  r.p2 = 2.0 * (s2 - i2_3);
  r.p11 = 2.0 + 6.0 * (i1 * i1_3);
  r.p22 = 2.0 + 6.0 * (i2 * i2_3);
  /* (p1 - p2) / (s1 - s2) = 2 + 2 (s1^2 + s1 s2 + s2^2) / (s1 s2)^3 and
   * (p1 + p2) / (s1 + s2) = 2 - 2 (s1^2 - s1 s2 + s2^2) / (s1 s2)^3, by
   * dividing s1^3 -+ s2^3 by s1 -+ s2: no 0/0 at s1 = s2 */
  const double p = s1 * s2;
  const double p3 = p * p * p;
  const double sq = s1 * s1 + s2 * s2;
  r.flip = 2.0 + 2.0 * (sq + p) / p3;
  r.twist = 2.0 - 2.0 * (sq - p) / p3;
  return r;
}

namespace {

/* (a, b, c, d) of the map with complex parts alpha and beta */
void from_complex(double ar, double ai, double br, double bi, double out[4])
{
  out[0] = ar + br;
  out[1] = bi - ai;
  out[2] = bi + ai;
  out[3] = ar - br;
}

/* G^T q: the 6-vector d(q . vec F) / d xs (xs = u0 v0 u1 v1 u2 v2) */
void pull_back(const JacobianCoef &k, const double q[4], double out[6])
{
  /* a = g1 (u1 - u0), b = h . u, c = g1 (v1 - v0), d = h . v */
  out[0] = -k.g1 * q[0] + k.h0 * q[1];
  out[1] = -k.g1 * q[2] + k.h0 * q[3];
  out[2] = k.g1 * q[0] + k.h1 * q[1];
  out[3] = k.g1 * q[2] + k.h1 * q[3];
  out[4] = k.h2 * q[1];
  out[5] = k.h2 * q[3];
}

void jacobian_of(const JacobianCoef &k, const double *xs, double F[4])
{
  F[0] = k.g1 * (xs[2] - xs[0]);
  F[1] = k.h0 * xs[0] + k.h1 * xs[2] + k.h2 * xs[4];
  F[2] = k.g1 * (xs[3] - xs[1]);
  F[3] = k.h0 * xs[1] + k.h1 * xs[3] + k.h2 * xs[5];
}

} // namespace

/* ---- IsoKind ---- */

bool IsoKind::add(int32_t i0, int32_t i1, int32_t i2, const TriFrame &f, double w)
{
  JacobianCoef k;
  if (!jacobian_coef(f, k)) {
    return false;
  }
  const int32_t blocks[3] = {i0, i1, i2};
  append_row(blocks, w);
  coef_.append(k);
  return true;
}

void IsoKind::jacobian(int32_t row, const double *xs, double F[4]) const
{
  jacobian_of(coef_[row], xs, F);
}

double IsoKind::row_energy(int32_t row, const double *xs) const
{
  const JacobianCoef &k = coef_[row];
  double F[4];
  jacobian_of(k, xs, F);
  const SignedSvd2 s = signed_svd2(F[0], F[1], F[2], F[3]);
  return k.area * iso_derivs(e_, scale_, s.s1, s.s2).psi;
}

double IsoKind::row_gradient(int32_t row, const double *xs, double *g) const
{
  const JacobianCoef &k = coef_[row];
  double F[4];
  jacobian_of(k, xs, F);
  const SignedSvd2 s = signed_svd2(F[0], F[1], F[2], F[3]);
  const IsoDerivs d = iso_derivs(e_, scale_, s.s1, s.s2);
  /* dPsi/dF = U diag(p1, p2) V^T: alpha (p1 + p2)/2 e^iA, beta (p1 - p2)/2 e^iB */
  const double ha = 0.5 * (d.p1 + d.p2), hb = 0.5 * (d.p1 - d.p2);
  double dF[4];
  from_complex(ha * s.ca, ha * s.sa, hb * s.cb, hb * s.sb, dF);
  pull_back(k, dF, g);
  for (int i = 0; i < 6; i++) {
    g[i] *= k.area;
  }
  return k.area * d.psi;
}

void IsoKind::row_hessian(int32_t row, const double *xs, bool project, double *h) const
{
  const JacobianCoef &k = coef_[row];
  double F[4];
  jacobian_of(k, xs, F);
  const SignedSvd2 s = signed_svd2(F[0], F[1], F[2], F[3]);
  const IsoDerivs d = iso_derivs(e_, scale_, s.s1, s.s2);
  /* the four eigenmatrices (Frobenius-unit) and their eigenvalues */
  constexpr double kHalfSqrt2 = 0.70710678118654752440;
  double q[4][4];
  from_complex(0.5 * s.ca, 0.5 * s.sa, 0.5 * s.cb, 0.5 * s.sb, q[0]);   /* U diag(1, 0) V^T */
  from_complex(0.5 * s.ca, 0.5 * s.sa, -0.5 * s.cb, -0.5 * s.sb, q[1]); /* U diag(0, 1) V^T */
  from_complex(-kHalfSqrt2 * s.sa, kHalfSqrt2 * s.ca, 0.0, 0.0, q[2]);  /* twist: i e^iA */
  from_complex(0.0, 0.0, -kHalfSqrt2 * s.sb, kHalfSqrt2 * s.cb, q[3]);  /* flip: i e^iB */
  double lam[4] = {d.p11, d.p22, d.twist, d.flip};
  for (int i = 0; i < 36; i++) {
    h[i] = 0.0;
  }
  for (int m = 0; m < 4; m++) {
    double l = lam[m];
    if (project && !(l > 0.0)) {
      continue;
    }
    l *= k.area;
    double p[6];
    pull_back(k, q[m], p);
    for (int a = 0; a < 6; a++) {
      for (int b = 0; b < 6; b++) {
        h[a * 6 + b] += l * p[a] * p[b];
      }
    }
  }
}

/* ---- ArapLocalKind ---- */

bool ArapLocalKind::add(int32_t i0, int32_t i1, int32_t i2, const TriFrame &f, double w)
{
  JacobianCoef k;
  if (!jacobian_coef(f, k)) {
    return false;
  }
  const int32_t blocks[3] = {i0, i1, i2};
  append_row(blocks, w);
  coef_.append(k);
  rot_.append(double2(1.0, 0.0));
  return true;
}

void ArapLocalKind::row_residual(int32_t row, const double *xs, double *r, double *J) const
{
  const JacobianCoef &k = coef_[row];
  const double sa = std::sqrt(2.0 * k.area);
  double F[4];
  jacobian_of(k, xs, F);
  const double c = scale_ * rot_[row][0], s = scale_ * rot_[row][1];
  r[0] = sa * (F[0] - c);
  r[1] = sa * (F[1] + s);
  r[2] = sa * (F[2] - s);
  r[3] = sa * (F[3] - c);
  if (J) {
    for (int m = 0; m < 4; m++) {
      double q[4] = {0.0, 0.0, 0.0, 0.0};
      q[m] = sa;
      pull_back(k, q, J + m * 6);
    }
  }
}

void ArapLocalKind::row_local_step(int32_t row, const double *xs)
{
  double F[4];
  jacobian_of(coef_[row], xs, F);
  const double ar = 0.5 * (F[0] + F[3]), ai = 0.5 * (F[2] - F[1]);
  const double n = std::sqrt(ar * ar + ai * ai);
  if (n > 0.0 && std::isfinite(n)) {
    rot_[row] = double2(ar / n, ai / n);
  }
}

/* ---- springs ---- */

void EdgeSpringKind::add(int32_t i0, int32_t i1, double rest, double w)
{
  const int32_t blocks[2] = {i0, i1};
  append_row(blocks, w);
  rest_.append(rest);
}

double EdgeSpringKind::row_energy(int32_t row, const double *xs) const
{
  const double dx = xs[2] - xs[0], dy = xs[3] - xs[1];
  const double e = std::sqrt(dx * dx + dy * dy) - rest_[row];
  return 0.5 * e * e;
}

double EdgeSpringKind::row_gradient(int32_t row, const double *xs, double *g) const
{
  const double dx = xs[2] - xs[0], dy = xs[3] - xs[1];
  const double l = std::sqrt(dx * dx + dy * dy);
  const double e = l - rest_[row];
  /* at l = 0 the direction is undefined: no gradient (a critical point) */
  const double k = l > 0.0 ? e / l : 0.0;
  g[0] = -k * dx;
  g[1] = -k * dy;
  g[2] = k * dx;
  g[3] = k * dy;
  return 0.5 * e * e;
}

void EdgeSpringKind::row_hessian(int32_t row, const double *xs, bool project, double *h) const
{
  const double dx = xs[2] - xs[0], dy = xs[3] - xs[1];
  const double l = std::sqrt(dx * dx + dy * dy);
  double H[3]; /* the 2 x 2 block: xx, xy, yy */
  if (l > 0.0) {
    const double nx = dx / l, ny = dy / l;
    double t = 1.0 - rest_[row] / l; /* across the edge */
    if (project) {
      t = std::max(t, 0.0);
    }
    H[0] = nx * nx + t * (1.0 - nx * nx);
    H[1] = nx * ny - t * nx * ny;
    H[2] = ny * ny + t * (1.0 - ny * ny);
  }
  else {
    H[0] = 1.0;
    H[1] = 0.0;
    H[2] = 1.0;
  }
  const double blk[2][2] = {{H[0], H[1]}, {H[1], H[2]}};
  for (int a = 0; a < 4; a++) {
    for (int b = 0; b < 4; b++) {
      const double sgn = (a < 2) == (b < 2) ? 1.0 : -1.0;
      h[a * 4 + b] = sgn * blk[a & 1][b & 1];
    }
  }
}

void EdgeSpringLocalKind::add(int32_t i0, int32_t i1, double rest, double w)
{
  const int32_t blocks[2] = {i0, i1};
  append_row(blocks, w);
  rest_.append(rest);
  dir_.append(double2(1.0, 0.0));
}

void EdgeSpringLocalKind::row_residual(int32_t row, const double *xs, double *r, double *J) const
{
  const double L = rest_[row];
  r[0] = (xs[2] - xs[0]) - L * dir_[row][0];
  r[1] = (xs[3] - xs[1]) - L * dir_[row][1];
  if (J) {
    const double j[8] = {-1.0, 0.0, 1.0, 0.0, 0.0, -1.0, 0.0, 1.0};
    for (int i = 0; i < 8; i++) {
      J[i] = j[i];
    }
  }
}

void EdgeSpringLocalKind::row_local_step(int32_t row, const double *xs)
{
  const double dx = xs[2] - xs[0], dy = xs[3] - xs[1];
  const double l = std::sqrt(dx * dx + dy * dy);
  if (l > 0.0 && std::isfinite(l)) {
    dir_[row] = double2(dx / l, dy / l);
  }
}

/* ---- soft pins ---- */

void NlSoftPinKind::add(int32_t block, const double2 &target, double w)
{
  append_row(&block, w);
  target_.append(target);
}

void NlSoftPinKind::row_residual(int32_t row, const double *xs, double *r, double *J) const
{
  r[0] = xs[0] - target_[row][0];
  r[1] = xs[1] - target_[row][1];
  if (J) {
    J[0] = 1.0;
    J[1] = 0.0;
    J[2] = 0.0;
    J[3] = 1.0;
  }
}

/* ---- shared by the nonlinear stages ---- */

litestl::solve::SolveOptions nl_solve_options(std::span<const litestl::solve::StrategySpec> strategies,
                                              litestl::solve::LinearSolver &linear, double energy_floor_abs)
{
  namespace solve = litestl::solve;
  solve::SolveOptions so;
  for (const solve::StrategySpec &s : strategies) {
    so.strategies.append(s);
  }
  so.convergence.energy_floor_rel = defaults::kEnergyFloorRel;
  so.convergence.grad_rel = defaults::kGradRel;
  so.convergence.energy_rel = defaults::kEnergyRel;
  so.convergence.grad_stall_rel = defaults::kGradStallRel;
  so.convergence.local_global_energy_rel = defaults::kArapEnergyRel;
  so.convergence.stall_iterations = defaults::kStallIterations;
  so.convergence.energy_floor_abs = energy_floor_abs;
  so.line_search.armijo = defaults::kArmijo;
  so.line_search.backtrack = defaults::kBacktrack;
  so.line_search.max_backtracks = defaults::kMaxBacktracks;
  so.line_search.first_step_of_max_step = defaults::kFirstStepOfMaxStep;
  so.lbfgs_history = defaults::kLbfgsHistory;
  so.linear_solver = &linear;
  return so;
}

void add_solve_totals(const litestl::solve::SolveReport &r, const litestl::solve::SolveOptions &opt,
                      ChartReport &rep)
{
  for (const auto &s : opt.strategies) {
    rep.budget_iterations += s.budget.iterations;
    rep.budget_evaluations += s.budget.evaluations;
  }
  for (const auto &s : r.strategies) {
    rep.iterations += s.iterations;
    rep.evaluations += s.evaluations;
  }
}

Similarity fit_keep_similarity(std::span<const double2> from, std::span<const double2> to)
{
  Similarity sim;
  const size_t n = std::min(from.size(), to.size());
  if (n == 0) {
    return sim;
  }
  double mzx = 0.0, mzy = 0.0, mwx = 0.0, mwy = 0.0;
  for (size_t i = 0; i < n; i++) {
    mzx += from[i][0];
    mzy += from[i][1];
    mwx += to[i][0];
    mwy += to[i][1];
  }
  const double k = 1.0 / double(n);
  mzx *= k;
  mzy *= k;
  mwx *= k;
  mwy *= k;
  if (n == 1) {
    sim.tx = to[0][0] - from[0][0];
    sim.ty = to[0][1] - from[0][1];
    sim.ok = true;
    return sim;
  }
  /* a = sum conj(z) w / sum |z|^2, centred */
  double nr = 0.0, ni = 0.0, den = 0.0;
  for (size_t i = 0; i < n; i++) {
    const double zx = from[i][0] - mzx, zy = from[i][1] - mzy;
    const double wx = to[i][0] - mwx, wy = to[i][1] - mwy;
    nr += zx * wx + zy * wy;
    ni += zx * wy - zy * wx;
    den += zx * zx + zy * zy;
  }
  if (!(den > 0.0) || !std::isfinite(den)) {
    return sim;
  }
  sim.ar = nr / den;
  sim.ai = ni / den;
  sim.scale = std::sqrt(sim.ar * sim.ar + sim.ai * sim.ai);
  sim.tx = mwx - (sim.ar * mzx - sim.ai * mzy);
  sim.ty = mwy - (sim.ai * mzx + sim.ar * mzy);
  sim.ok = std::isfinite(sim.ar) && std::isfinite(sim.ai) && std::isfinite(sim.tx) && std::isfinite(sim.ty);
  return sim;
}

bool add_gauge(litestl::solve::Problem &problem, int32_t a, int32_t b, const double *x)
{
  problem.fix_block(a);
  if (a == b) {
    return false;
  }
  const double dx = x[b * 2] - x[a * 2], dy = x[b * 2 + 1] - x[a * 2 + 1];
  if (!(dx != 0.0 || dy != 0.0)) {
    return false;
  }
  /* (b - a) x (dx, dy) = 0, solved for b's component along the smaller of
   * |dx| and |dy|: b.y = a.y + (dy/dx)(b.x - a.x), or b.x likewise */
  litestl::solve::LinearTerm t;
  if (std::fabs(dx) >= std::fabs(dy)) {
    const double k = dy / dx;
    t.scalar = b * 2;
    t.coef = k;
    problem.add_equality(b * 2 + 1, litestl::util::span<const litestl::solve::LinearTerm>(&t, 1),
                         x[a * 2 + 1] - k * x[a * 2]);
  }
  else {
    const double k = dx / dy;
    t.scalar = b * 2 + 1;
    t.coef = k;
    problem.add_equality(b * 2, litestl::util::span<const litestl::solve::LinearTerm>(&t, 1),
                         x[a * 2] - k * x[a * 2 + 1]);
  }
  return true;
}

void check_pins_unmet(const ChartSet &cs, std::span<const util::Vector<uint32_t> *const> lists, uint32_t u0,
                      std::span<const double2> uv, ChartReport &rep)
{
  bool any = false;
  for (const util::Vector<uint32_t> *l : lists) {
    any = any || l->size() > 0;
  }
  if (!any || uv.empty()) {
    return;
  }
  double2 lo = uv[0], hi = uv[0];
  for (const double2 &p : uv) {
    lo = double2(std::min(lo[0], p[0]), std::min(lo[1], p[1]));
    hi = double2(std::max(hi[0], p[0]), std::max(hi[1], p[1]));
  }
  const double dx = hi[0] - lo[0], dy = hi[1] - lo[1];
  const double tol = defaults::kPinUnmetRel * std::sqrt(dx * dx + dy * dy);
  for (const util::Vector<uint32_t> *l : lists) {
    for (const uint32_t s : *l) {
      const double2 &t = cs.uv_pin_target[int(s)], &p = uv[s - u0];
      const double ex = p[0] - t[0], ey = p[1] - t[1];
      if (!(std::sqrt(ex * ex + ey * ey) <= tol)) {
        if (!(rep.codes & param_code_bit(ParamCode::PinsUnmet)) && rep.unmet_pin == topo::NONE) {
          rep.unmet_pin = s;
        }
        rep.codes |= param_code_bit(ParamCode::PinsUnmet);
      }
    }
  }
}

} // namespace ubertopo::uv
