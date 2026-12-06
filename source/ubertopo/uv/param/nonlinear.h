#pragma once

/* The term kinds of the nonlinear recipes, ARAP and Tutte+SD (plan
 * 2026-12-02-uv-generation §4.6, W12), for litestl's solver core
 * (solve/terms.h). arap.h and tutte_sd.h build their problems from them.
 *
 * - **IsoKind**, one row per operator triangle: an isotropic distortion
 *   energy A Psi(sigma1, sigma2) of the triangle's Jacobian F (the affine map
 *   from its isometric frame, frame.h, to its UVs), A its 3-D area and sigma
 *   F's signed singular values (sigma2 < 0 on a flipped triangle):
 *   - Arap: Psi = (sigma1 - s)^2 + (sigma2 - s)^2, the distance from F to the
 *     nearest rotation scaled by s (ARAP's target scale; 1 unless the pins
 *     fix another, arap.h). Signed sigma2 makes the nearest map a rotation,
 *     never a reflection: the energy keeps the frame's orientation (plan §15
 *     item 4: rotations are fitted in the chart's orientation);
 *   - SymmetricDirichlet: Psi = (sigma1 - 1/sigma1)^2 + (sigma2 - 1/sigma2)^2,
 *     which is sigma1^2 + sigma2^2 + sigma1^-2 + sigma2^-2 - 4 written so that
 *     it is accurate near the isometry, where it is 0. Infinite at zero area:
 *     a barrier that the flip guard keeps the line search from crossing.
 *   Its Hessian is the analytic one of Smith, de Goes and Kim ("Analytic
 *   Eigensystems for Isotropic Distortion Energies", 2019): with F = U diag
 *   (sigma) V^T, the four eigenmatrices are U diag(1, 0) V^T and U diag(0, 1)
 *   V^T (eigenvalues Psi_11 and Psi_22; both energies have Psi_12 = 0), the
 *   twist U [0 -1; 1 0] V^T / sqrt 2 ((Psi_1 + Psi_2) / (sigma1 + sigma2))
 *   and the flip U [0 1; 1 0] V^T / sqrt 2 ((Psi_1 - Psi_2) / (sigma1 -
 *   sigma2)), each in a closed form without the division (below). Projection
 *   to PSD clamps the eigenvalues at 0, with no eigen-solver.
 *   The signed SVD is computed as complex numbers: F z = alpha z + beta
 *   conj(z), sigma1 = |alpha| + |beta|, sigma2 = |alpha| - |beta|, and the
 *   eigenmatrices are alpha or beta directions (signed_svd2). Only + - * /
 *   and sqrt, so the bits are the same everywhere (P1).
 * - **ArapLocalKind**, the same ARAP energy for the local/global strategy: a
 *   residual sqrt(2A) (F - s R) with R a per-row rotation that the local step
 *   refits (the rotation of F's conformal part, alpha / |alpha|). With R
 *   fixed the residual is linear in the UVs, so the global matrix is
 *   constant and factored once. At the fitted R its energy equals IsoKind's
 *   Arap energy.
 * - **EdgeSpringKind** and **EdgeSpringLocalKind**: the near-degenerate
 *   stand-in of the nonlinear recipes (§4.6, defaults.h kSpringWeight), a
 *   spring 1/2 (|q1 - q0| - L)^2 per edge, L the edge's 3-D length. The
 *   Newton form has the projected Hessian n n^T + max(0, 1 - L/l) (I -
 *   n n^T); the local/global form is the residual (q1 - q0) - L n with the
 *   direction n refitted by the local step (ARAP's one-dimensional case).
 * - **NlSoftPinKind**: 1/2 w |q - target|^2, as LSCM's soft pins.
 *
 * Weights: a row's weight is its class's policy weight (classes.h, the
 * Nonlinear recipe: good 1, thin kThinWeight); near-degenerate triangles get
 * no IsoKind or ArapLocalKind row, only springs at kSpringWeight. Every
 * triangle, near-degenerate or not, keeps a flip-guard row (guard.h). */

#include <array>
#include <cmath>
#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/solve/problem.h"
#include "litestl/solve/strategy.h"
#include "litestl/solve/terms.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/frame.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

/** The signed SVD of the 2 x 2 map F = [a b; c d] (rows: u, v), as complex
 * numbers: F z = alpha z + beta conj(z) with alpha = ((a + d) + i (c - b)) /
 * 2 and beta = ((a - d) + i (b + c)) / 2. sigma1 = |alpha| + |beta| >=
 * |sigma2|, sigma2 = |alpha| - |beta| (negative when det F < 0). (ca, sa) is
 * alpha's direction and (cb, sb) beta's; a zero alpha or beta gets the
 * direction (1, 0). F = U diag(sigma1, sigma2) V^T with U the rotation by
 * (A + B) / 2 and V by (B - A) / 2, A and B the two directions' angles. */
struct SignedSvd2 {
  double s1 = 0.0, s2 = 0.0;
  double ca = 1.0, sa = 0.0;
  double cb = 1.0, sb = 0.0;
};
SignedSvd2 signed_svd2(double a, double b, double c, double d);

enum class IsoEnergy : uint8_t { Arap, SymmetricDirichlet };
const char *iso_energy_name(IsoEnergy e);

/** A triangle's Jacobian coefficients from its frame (x1, x2, y2): with
 * UVs (u0, u1, u2), F's first column is g . u = (u1 - u0) / x1 and its
 * second h . u, for g = (-1/x1, 1/x1, 0) and h = ((x2/x1 - 1)/y2,
 * -x2/(x1 y2), 1/y2); likewise for v. False (and nothing set) when x1 or
 * y2 isn't positive. */
struct JacobianCoef {
  double g1 = 0.0;              /* 1/x1: g = (-g1, g1, 0) */
  double h0 = 0.0, h1 = 0.0, h2 = 0.0;
  double area = 0.0;            /* x1 y2 / 2 */
};
bool jacobian_coef(const TriFrame &f, JacobianCoef &out);

/** Psi and its derivatives for the iso energies (see the header comment):
 * psi, its gradient (p1, p2) in sigma, the scaling eigenvalues (p11, p22),
 * and the twist and flip eigenvalues. Not projected. */
struct IsoDerivs {
  double psi = 0.0, p1 = 0.0, p2 = 0.0, p11 = 0.0, p22 = 0.0, twist = 0.0, flip = 0.0;
};
IsoDerivs iso_derivs(IsoEnergy e, double scale, double s1, double s2);

class IsoKind final : public litestl::solve::HessianKind<IsoKind, 3, 2> {
public:
  explicit IsoKind(IsoEnergy e, double scale = 1.0) : e_(e), scale_(scale) {}

  const char *name() const override
  {
    return e_ == IsoEnergy::Arap ? "arap" : "symmetric_dirichlet";
  }
  /** A row for the triangle (i0, i1, i2) with frame @p f; false (no row)
   * for a frame with no area. */
  bool add(int32_t i0, int32_t i1, int32_t i2, const TriFrame &f, double w);
  IsoEnergy energy_kind() const
  {
    return e_;
  }

  double row_energy(int32_t row, const double *xs) const;
  double row_gradient(int32_t row, const double *xs, double *g) const;
  void row_hessian(int32_t row, const double *xs, bool project, double *h) const;

  /** F = [a b; c d] of row @p row at @p xs. */
  void jacobian(int32_t row, const double *xs, double F[4]) const;

private:
  IsoEnergy e_;
  double scale_;
  litestl::util::Vector<JacobianCoef> coef_;
};

class ArapLocalKind final : public litestl::solve::ResidualKind<ArapLocalKind, 3, 2, 4> {
public:
  static constexpr bool kLinear = true;

  explicit ArapLocalKind(double scale = 1.0) : scale_(scale) {}

  const char *name() const override
  {
    return "arap_local";
  }
  bool add(int32_t i0, int32_t i1, int32_t i2, const TriFrame &f, double w);

  void row_residual(int32_t row, const double *xs, double *r, double *J) const;
  /** Refits the row's rotation to its Jacobian (kept if F's conformal part
   * is zero). */
  void row_local_step(int32_t row, const double *xs);

private:
  double scale_;
  litestl::util::Vector<JacobianCoef> coef_;
  litestl::util::Vector<litestl::math::double2> rot_; /* (cos, sin) */
};

class EdgeSpringKind final : public litestl::solve::HessianKind<EdgeSpringKind, 2, 2> {
public:
  const char *name() const override
  {
    return "edge_spring";
  }
  void add(int32_t i0, int32_t i1, double rest, double w);

  double row_energy(int32_t row, const double *xs) const;
  double row_gradient(int32_t row, const double *xs, double *g) const;
  void row_hessian(int32_t row, const double *xs, bool project, double *h) const;

private:
  litestl::util::Vector<double> rest_;
};

class EdgeSpringLocalKind final : public litestl::solve::ResidualKind<EdgeSpringLocalKind, 2, 2, 2> {
public:
  static constexpr bool kLinear = true;

  const char *name() const override
  {
    return "edge_spring_local";
  }
  void add(int32_t i0, int32_t i1, double rest, double w);

  void row_residual(int32_t row, const double *xs, double *r, double *J) const;
  void row_local_step(int32_t row, const double *xs);

private:
  litestl::util::Vector<double> rest_;
  litestl::util::Vector<litestl::math::double2> dir_;
};

class NlSoftPinKind final : public litestl::solve::ResidualKind<NlSoftPinKind, 1, 2, 2> {
public:
  static constexpr bool kLinear = true;

  const char *name() const override
  {
    return "soft_pin";
  }
  void add(int32_t block, const litestl::math::double2 &target, double w);
  void row_residual(int32_t row, const double *xs, double *r, double *J) const;

private:
  litestl::util::Vector<litestl::math::double2> target_;
};

/** The distortion terms of chart @p c's operator triangles under @p policy
 * (see the header comment), in triangle order, chart-local blocks:
 * @p tri.add(i0, i1, i2, frame, w) for triangles with a weight, and three
 * springs @p spring.add(i, j, rest, w) for each near-degenerate one (and for
 * any whose frame has no area). @p skip, if not empty, is per operator
 * triangle of the chart: a set entry gives the triangle springs instead of
 * its distortion term (Tutte+SD: triangles flipped at the start). Returns
 * the sum of weight times 3-D area over the distortion rows. */
template <typename TriK, typename SpringK>
double add_chart_terms(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const Policy &policy,
                       TriK &tri, SpringK &spring, std::span<const uint8_t> skip = {})
{
  const ChartView v = cs.chart(c);
  const uint32_t u0 = v.uv_begin;
  double wa = 0.0;
  for (uint32_t t = v.op_begin; t < v.op_end; t++) {
    const TriFrame &f = cs.op.frame[int(t)];
    const auto &tv = cs.op.verts[int(t)];
    const int32_t i0 = int32_t(tv[0] - u0), i1 = int32_t(tv[1] - u0), i2 = int32_t(tv[2] - u0);
    const ClassPolicy &p = policy.of(op_cls[t]);
    const bool skipped = !skip.empty() && skip[t - v.op_begin];
    if (p.weight > 0.0 && !skipped && tri.add(i0, i1, i2, f, p.weight)) {
      wa += p.weight * 0.5 * f.x1 * f.y2;
      continue;
    }
    const double sw = p.stand_in == StandIn::EdgeSprings ? p.stand_in_weight : defaults::kSpringWeight;
    const double l01 = f.x1;
    const double l02 = std::sqrt(f.x2 * f.x2 + f.y2 * f.y2);
    const double dx = f.x2 - f.x1;
    const double l12 = std::sqrt(dx * dx + f.y2 * f.y2);
    spring.add(i0, i1, l01, sw);
    spring.add(i1, i2, l12, sw);
    spring.add(i2, i0, l02, sw);
  }
  return wa;
}

/* ---- shared by the nonlinear stages ---- */

/** Solve options from defaults.h (convergence, line search, damping's
 * defaults), with @p strategies, the linear solver @p linear (not owned; it
 * must outlive the solve; linear.h), and the absolute energy floor
 * @p energy_floor_abs: a start exact apart from rounding (ARAP from an exact
 * LSCM layout) has an energy of rounding noise, which no iteration lowers by
 * the relative floor, so without it such a start would stall (solve.md,
 * "Absolute floors"). */
litestl::solve::SolveOptions nl_solve_options(std::span<const litestl::solve::StrategySpec> strategies,
                                              litestl::solve::LinearSolver &linear, double energy_floor_abs);

/** Adds @p r's strategy totals and @p opt's budgets to @p rep (iterations,
 * evaluations and their budgets; the first evaluation isn't counted, as in
 * LSCM). */
void add_solve_totals(const litestl::solve::SolveReport &r, const litestl::solve::SolveOptions &opt,
                      ChartReport &rep);

/** The least-squares orientation-keeping similarity w = a z + t (a complex)
 * taking @p from to @p to; with one point, the translation. `scale` is |a|.
 * Not ok without points, or when every @p from point coincides and there are
 * several. */
struct Similarity {
  double ar = 1.0, ai = 0.0, tx = 0.0, ty = 0.0;
  double scale = 1.0;
  bool ok = false;

  litestl::math::double2 apply(const litestl::math::double2 &z) const
  {
    return litestl::math::double2(ar * z[0] - ai * z[1] + tx, ai * z[0] + ar * z[1] + ty);
  }
};
Similarity fit_keep_similarity(std::span<const litestl::math::double2> from,
                               std::span<const litestl::math::double2> to);

/** The gauge of a problem with no pins: block @p a fixed, and block @p b
 * kept on the line through a along b - a at @p x (a linear equality on b's
 * smaller component), so neither translation nor rotation is a null mode of
 * the Hessian. False, with only @p a fixed, if a and b coincide at @p x. */
bool add_gauge(litestl::solve::Problem &problem, int32_t a, int32_t b, const double *x);

/** Pins of the @p lists (UV vertex indices, global) left farther than
 * kPinUnmetRel of the chart's UV diameter (its box diagonal) from their
 * targets in @p uv (the chart's UVs, world units, from @p u0): sets
 * PinsUnmet, and the first such pin as unmet_pin unless one is set. As
 * lscm.cc checks its soft pins. */
void check_pins_unmet(const ChartSet &cs, std::span<const litestl::util::Vector<uint32_t> *const> lists, uint32_t u0,
                      std::span<const litestl::math::double2> uv, ChartReport &rep);

} // namespace ubertopo::uv
