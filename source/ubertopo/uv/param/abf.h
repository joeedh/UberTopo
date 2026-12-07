#pragma once

/* ABF++ (plan 2026-12-02-uv-generation §4.6, plan 2026-12-03-uv-phase3 W11):
 * an angle-space stage, then the LSCM-like reconstruction of lscm.h.
 *
 * The angle stage. The variables are the angles of the chart's operator
 * triangles (ChartSet::op, so the flip pass's triangles, P3), three per
 * triangle in corner order: scalar 3 t + k is the angle at corner k of the
 * chart's t-th operator triangle. They start at the true 3-D angles beta
 * (atan2(|e1 x e2|, e1 . e2) on the scaled positions, through detmath), which
 * are also the targets. The energy is
 *   E = sum 1/2 w (alpha - beta)^2,  w = class weight / max(beta, abf_min_angle)^2,
 * one AbfAngleKind row per angle (ABF's relative angle error, Sheffer and de
 * Sturler 2001; the 1/2 doesn't change the minimizer). The class weight comes
 * from the AbfAngles policy (classes.h): 1 for good triangles, kThinWeight for
 * needles and caps; a near-degenerate triangle's angles are its own stand-in
 * (StandIn::AngleTerms), at stand_in_weight times the chart's mean class
 * weight, so the diagonal the elimination inverts stays positive. The weight
 * is clamped, never the target (plan §15 item 21): an exact chart satisfies
 * every constraint at beta whatever the weights, so ABF++ stays exact on
 * planar and developable charts with thin triangles.
 *
 * The constraints (AbfConstraints, a litestl solve::ConstraintSet):
 *  - per triangle: alpha_0 + alpha_1 + alpha_2 - pi = 0;
 *  - per interior UV vertex v (not on a boundary loop, and its triangles one
 *    closed fan): the angles at v sum to 2 pi; and the wheel (sine-law)
 *    condition in log form,
 *      sum over v's triangles (v, a, b), wound with the chart, of
 *      log sin(angle at a) - log sin(angle at b) = 0,
 *    which says the edge lengths around v close up. The log form (as in
 *    linear ABF, Zayer et al. 2007) instead of ABF++'s product form makes
 *    the Jacobian cot(alpha), and with the weight 1/alpha^2 the reduced
 *    matrix's entries are of order 1 even for small angles.
 * A vertex with a fan that isn't one closed cycle (a bow-tie inside the
 * chart) gets no vertex constraints, as a boundary vertex.
 *
 * The step (ABF++, Sheffer et al. 2005): Newton under the solver core's SQP
 * (litestl solve/, StrategyKind::Newton with a constraint set), with the
 * constraints' curvature dropped as ABF++ does, so the Lagrangian's Hessian
 * is the energy's diagonal Lambda. With the triangle rows J1 and the vertex
 * rows J2, the multipliers solve
 *   (J Lambda^-1 J^T) lambda = C - J Lambda^-1 g,
 * and the step is p = -Lambda^-1 (g + J^T lambda). J1 Lambda^-1 J1^T is
 * diagonal, so the triangle multipliers are eliminated in closed form, which
 * leaves the reduced matrix
 *   S = J2 Lambda^-1 J2^T - J2 Lambda^-1 J1^T (J1 Lambda^-1 J1^T)^-1 J1 Lambda^-1 J2^T,
 * of size 2 x interior vertices, with the vertex graph's pattern (2 x 2
 * blocks). S is a sum of per-triangle 6 x 6 blocks, assembled serially in
 * triangle order. It is scaled symmetrically to a unit diagonal (Jacobi
 * equilibration: S's diagonal spans many orders of magnitude when thin
 * triangles meet interior vertices, and LDLT's pivot test is relative to the
 * largest diagonal entry), then factored by `linear` (linear.h). When the
 * factorization reports a near-zero pivot (Singular), or a negative one
 * (Indefinite: S is positive semi-definite, so a negative pivot is rounding),
 * the scaled S is regularized by `regularize` times its largest diagonal,
 * times 2^10 per retry, at most `regularize_retries` times; a regularized
 * solve is followed by two steps of iterative refinement against the
 * unregularized matrix. Retries are counted in ChartReport::regularizations.
 *
 * A guard (AbfAngleKind's max_step) keeps every angle in (0, pi) along a
 * step, so sines stay positive and log sin finite. The angle stage converges
 * by the solver core's tests, with the absolute floor `residual_abs` on
 * max(stationarity, |C|_inf): an exact chart starts at rounding noise, which
 * the relative tests can't reduce further (documentation/solve.md). A start
 * that is exact (every angle its target, and |C|_inf within that floor: a
 * planar or developable chart) is taken as converged without calling the
 * solver, because the SQP would factor the reduced matrix once only to
 * confirm it; on a chart of 10^6 triangles that costs as much as the
 * reconstruction.
 *
 * Two rules end a run that is chasing a minimum on the guard's boundary (an
 * angle of 0; see the debugging guide), both NotConverged (W11b, the owner's
 * decisions of 2026-12-04):
 *  - Guard-bound. A step is an accepted Newton step: an iteration whose line
 *    search accepted a trial, so the angles moved. A step is guarded (cut
 *    short by the angle guard) when the guard capped its first trial, that
 *    is, when the line search's first_step_of_max_step (0.8) times the
 *    guard's step limit along the SQP step is below the full step 1; the
 *    search may backtrack further from there. Iterations without an accepted
 *    step count neither way. A run is guard-bound when it took at least one
 *    step and every step was guarded. A guard-bound run that ends its budget
 *    still decreasing is not converged (AbfStop::GuardBound); before W11b
 *    "still decreasing" made it converged. A run that converged by the solver
 *    core's own tests stays converged, guarded steps or not, and a run that
 *    failed otherwise (stalled, a failed factorization) and is guard-bound
 *    reports GuardBound as its reason.
 *  - Collapse. At the start of every Newton iteration, before its step and
 *    the reduced factorization, the constraint set checks the angles. A
 *    watched triangle has collapsed when its angles would make a
 *    near-degenerate frame: s0 s1 s2 <= kNearDegenerate max(s)^2 for their
 *    sines, the class test of classes.h (2A <= kNearDegenerate L1^2) on the
 *    shape the angles make, the same test abf_frame refuses. For a needle it
 *    fires when the smallest angle's sine is about 2^-20. Watched triangles
 *    are those that aren't NearDegenerate and whose start angles pass the
 *    test, so a run never stops at its start. On a collapse the set returns
 *    a failed status, which ends the solver core (FactorizationFailed) at the
 *    current angles; the guard keeps them in (0, pi), so they are finite and
 *    the reconstruction runs as usual (AbfStop::Collapsed). The check comes
 *    before the solver's convergence tests at that iterate, so a collapse
 *    wins over them.
 * litestl's solver has no per-iteration hook, so both rules are counted and
 * checked inside AbfConstraints::step, which the SQP calls once per
 * iteration: the angles differ from the previous call's exactly when the
 * previous iteration accepted a step.
 *
 * The reconstruction: lscm_chart (lscm.h) with each operator triangle's frame
 * built from its angles by the law of sines (corner 1 at (sin a2, 0),
 * corner 2 at sin a1 (cos a0, sin a0)), scaled so its area is the 3-D
 * triangle's, so each conformal term keeps LSCM's area weighting. The pins,
 * anchors, reflection detection and soft pins are LSCM's: ABF++'s pins enter
 * only here (§4.6). A near-degenerate triangle keeps its 3-D frame (the Linear
 * recipe's stand-in, its own LSCM term). So does a triangle whose solved
 * angles would make a near-degenerate frame (or left (0, pi)): its
 * conformal coefficients would grow as 1 / sqrt(its angles' sines), and the
 * reconstruction's LDLT would report the system singular. That happens only
 * where the angle stage didn't converge (an angle driven toward 0), which
 * acceptance rejects as NotConverged; the 3-D frame keeps the layout
 * finite, so the chart can still be measured and drawn.
 *
 * Determinism (P1): the angles come from detmath; the constraint set works
 * serially in triangle and vertex order; the solver core and the linear
 * solver (linear.h) are bit-identical for any thread count. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

struct AbfOptions {
  /** The angle stage's policy (classes.h): class weights, the near-degenerate
   * stand-in, and abf_min_angle, the clamp of the weight 1/alpha^2. */
  Policy policy = default_policy(RecipeKind::AbfAngles);
  defaults::Budget budget = defaults::kAbfNewton;
  double pivot_rel = defaults::kPivotRel;
  LinearOptions linear = newton_linear_options(); /* the reduced matrix's; recon keeps its own */
  double regularize = defaults::kRegularize;
  int32_t regularize_retries = defaults::kRegularizeRetries;
  /** The absolute convergence floor on max(stationarity, |C|_inf) (see the
   * header comment). */
  double residual_abs = defaults::kAbfResidualAbs;
  /** End the angle stage when an angle collapses (see the header comment).
   * Off only in tests, to reach the regularization and the guard-bound rule
   * on charts where a collapse would end the run first. */
  bool stop_on_collapse = true;
  /** The reconstruction: LSCM's options (its policy is the Linear recipe's). */
  LscmOptions recon;
};

/** Why the angle stage didn't converge (see the header comment). */
enum class AbfStop : uint8_t {
  None,       /* converged */
  Solver,     /* the solver core's verdict: stalled, failed, or out of budget and not decreasing */
  GuardBound, /* every step was cut short by the angle guard */
  Collapsed,  /* an angle collapsed below the near-degenerate threshold: stopped early */
};

/** The NotConverged reason acceptance gives for @p s (a string literal), or
 * null for None and Solver, which keep the code's own name. */
const char *abf_stop_reason(AbfStop s);

/** The angle stage's outcome on one chart. */
struct AbfAngles {
  /** One per operator triangle of the chart, three angles each (corner
   * order); the true 3-D angles (beta) and the solved ones (alpha). */
  litestl::util::Vector<double> beta, alpha;
  int32_t interior = 0; /* vertices with constraints */
  int32_t iterations = 0, evaluations = 0;
  int32_t factorizations = 0;
  int32_t regularizations = 0; /* retries with a regularized reduced matrix */
  int32_t steps = 0;           /* accepted Newton steps */
  int32_t guarded_steps = 0;   /* of those, the ones the angle guard cut short */
  /* converged by the solver's tests, or still decreasing when the budget ran
   * out without being guard-bound, and no angle collapsed */
  bool converged = false;
  AbfStop stop = AbfStop::None;
  double violation = 0.0; /* |C|_inf at the end */
};

/** The true 3-D angles of chart @p c's operator triangles, three per triangle
 * in corner order, at the chart set's scaled positions. */
void abf_true_angles(const ChartSet &cs, uint32_t c, litestl::util::Vector<double> &beta);

/** Runs the angle stage on chart @p c (see the header comment). @p op_cls
 * holds the classes of cs.op. False only if the problem couldn't be set up
 * (an empty chart); a solve that doesn't converge returns true with
 * out.converged false and out.alpha its last finite iterate. */
bool abf_angles(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const AbfOptions &opt,
                AbfAngles &out);

/** The reconstruction frame of a triangle with angles @p a0, @p a1, @p a2 at
 * its corners and twice its 3-D area @p twice_area: the law-of-sines frame,
 * scaled to that area. False (and @p f untouched) if an angle isn't in
 * (0, pi), the frame would be near-degenerate (2A <= kNearDegenerate L1^2,
 * the class test of classes.h, on the frame's shape), or it isn't finite. */
bool abf_frame(double a0, double a1, double a2, double twice_area, TriFrame &f);

/** Solves chart @p c by ABF++ (see the header comment): the angle stage, then
 * the reconstruction. Fills @p uv and @p rep as lscm_chart does, adding the
 * angle stage's iterations, budget and regularizations; rep.converged is the
 * angle stage's and the reconstruction's together, and
 * rep.not_converged_reason the angle stage's abf_stop_reason. */
bool abf_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const AbfOptions &opt,
               litestl::util::Vector<double2> &uv, ChartReport &rep, const char *&reason);

/** The uvlab method "abf": every seam chart by abf_chart, refusing those that
 * aren't disks (NotDisk), then acceptance (accept.h). */
class AbfMethod final : public Method {
public:
  AbfOptions opt;

  const char *name() const override
  {
    return "abf";
  }
  const char *description() const override
  {
    return "ABF++ with the LSCM-like reconstruction (W11)";
  }
  MethodTraits traits() const override
  {
    MethodTraits t;
    t.charts = ChartMode::Seams;
    t.param = true;
    return t;
  }
  void run(const MethodInput &in, MethodOutput &out) const override;
};

} // namespace ubertopo::uv
