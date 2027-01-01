#pragma once

/* Phase 2's numbers for phase 3 (plan 2026-12-02-uv-generation §4.5, §4.6,
 * §8.3; W8): the triangle-class thresholds, the per-class policy, the
 * acceptance bound and feedback, and the iteration and evaluation budgets of
 * each strategy.
 *
 * The owner accepted W8's values (plan §15, 2026-12-03). The phase-3 stages
 * read them as the defaults of their options, so tests can still vary them
 * (§4.6: the policy is part of the recipe). Budgets count iterations and
 * evaluations, never time (P1).
 *
 * Wall-time targets are not here: benchmarks check them, not tests (§8.3),
 * and the plan lists them. */

#include <cstdint>

namespace ubertopo::uv::defaults {

/* ---- Triangle classes (§4.6) ----
 * From a triangle's 3-D edge lengths L1 >= L2 >= L3 and twice its area 2A,
 * all in double in the chart's scaled frame. The smallest angle is opposite
 * L3, between L1 and L2, so its sine is 2A / (L1 L2); the middle angle's is
 * 2A / (L1 L3). Both angles are below pi/2, so sines order them and no
 * atan2 is needed. Classes are tested in this order. */

/** Near-degenerate: 2A <= kNearDegenerate * L1^2, a height of at most 2^-20
 * of the longest edge. Below it a float2 UV can't hold the triangle's shape
 * (the planar baseline's stored G1 sliver is off by 0.024 in log2 sigma at
 * h = 1e-6, and has zero area at 1e-8), and its cotangent weights reach
 * 2^20. A triangle whose 2A rounds to 0 in double (a collapsed Lattice
 * triangle) is always near-degenerate. */
inline constexpr double kNearDegenerate = 0x1p-20;

/** Thin: the smallest angle's sine is at most kThinSin (about 0.9 degrees).
 * A thin triangle whose middle angle is thin too is a cap (two small angles,
 * one near pi); any other thin triangle is a needle (one small angle,
 * opposite a short edge). Every other triangle is good. */
inline constexpr double kThinSin = 0x1p-6;

/* ---- Policy per class (§4.6) ---- */

/** Needles and caps: their distortion terms' weight. */
inline constexpr double kThinWeight = 0x1p-4;
/** Near-degenerate triangles lose their full-weight distortion terms. What
 * stands in for them depends on the recipe (plan §4.6; owner review §15):
 *  - linear recipes (LSCM, Tutte, ABF++'s reconstruction): the triangle's own
 *    LSCM (or Tutte) term at kSpringWeight times the chart's mean term
 *    weight. A rest-length spring would make the stage nonlinear, and a
 *    zero-rest-length spring would pull an exact map off the isometry;
 *  - ABF++'s angle stage: the angle-error terms at kSpringWeight times the
 *    usual weight, with the true angles as targets, so the diagonal that
 *    ABF++'s elimination inverts stays positive;
 *  - nonlinear recipes (ARAP, Tutte+SD): a spring on each edge, rest length
 *    the 3-D length, at kSpringWeight.
 * Every near-degenerate triangle keeps a flip-guard row. */
inline constexpr double kSpringWeight = 0x1p-10;
/** ABF++: the angle-error weight of a corner, 1 / alpha^2 for its 3-D angle
 * alpha, uses max(alpha, kAbfMinAngle), so near-zero angles don't dominate.
 * The targets stay the true angles: clamping them would make ABF++ inexact on
 * planar charts with thin triangles (review finding 1; owner review §15).
 * Mean-value weights at caps use the same clamp. */
inline constexpr double kAbfMinAngle = 0x1p-6;

/* ---- Acceptance (§4.6) and feedback (§4.4, D7) ---- */

/** The default distortion bound of `unwrap` (on unless the options turn it
 * off): a chart whose area-weighted p95 of log2(sigma1 / sigma2) is above
 * kBoundAngleP95, or whose p95 of |log2(sigma1 sigma2)| (normalized) is above
 * kBoundAreaP95, goes back to charting and is split.
 *
 * The draft had 1.0 and 2.0. Measured on the local .blend meshes' main
 * layouts (W8 review), charts over 1.0 hold 92 % of the triangles of the
 * artists' own layouts and 90 % of Blender's Angle Based unwraps, so 1.0 would
 * split nearly every chart of a character. At 2.0 and 2.5 about 90 % of both
 * pass (tri-weighted quantiles), and every Cut entry of the table still
 * triggers. Owner review: plan §15. */
inline constexpr double kBoundAngleP95 = 2.0;
inline constexpr double kBoundAreaP95 = 2.5;
/** Feedback rounds per chart: at most ceil(log2(faces)), and never more than
 * this. A round is one level of splitting: every piece that still fails is
 * split in two, so after r rounds a chart has at most 2^r pieces. */
inline constexpr int kMaxFeedbackRounds = 12;

/* ---- Automatic charting (§4.4, W15; plan 2026-12-07-uv-w15-auto-charting) ----
 * Fixed before C4 was run and not tuned to move a chart count (scope limits,
 * 2026-12-06). A face joins a chart only if its normal is within
 * kChartMaxAngle of the chart's proxy normal and its cost is at most
 * kChartMaxCost; the cost is the normal term (1 at the angle limit) plus
 * kChartCompactWeight x (1 - 4 pi A / P^2) plus kChartBoundaryWeight x the
 * new boundary length over the face's perimeter. 75 degrees keeps faces
 * across a box's 90-degree edges apart; with both weights at 0.5 the
 * effective cone for a face joined by one edge is about 58-64 degrees, and a
 * planar region always stays one chart (its cost is below 1). */
inline constexpr double kChartMaxAngle = 1.3089969389957472; /* 75 degrees, radians */
inline constexpr double kChartMaxCost = 1.0;
inline constexpr double kChartCompactWeight = 0.5;
inline constexpr double kChartBoundaryWeight = 0.5;
inline constexpr int kChartLloydPasses = 2;

/* ---- Chart merging (W15b; plan 2026-12-07-uv-w15b-chart-merge) ----
 * Budgets of the merge pass, fixed before C4 was run. An attempt (one
 * candidate build) costs R + n work, R the complex's face, edge and coedge
 * capacities summed (the builds size arrays by capacity), n the union's
 * faces if it is solved. The pass makes at most kChartMergeAttemptsPerChart
 * times the number of charts it starts with attempts in all (one cap for the
 * whole pass, not a cap per chart), and stops before its work would pass
 * max(kChartMergeWorkPerRow x R, kChartMergeMinWork): about 64 full-mesh
 * passes on a large mesh, never binding on a small one. */
inline constexpr int kChartMergeAttemptsPerChart = 8;
inline constexpr double kChartMergeWorkPerRow = 64.0;
inline constexpr double kChartMergeMinWork = 0x1p26;
/** The merge pass's own distortion bound, stricter than unwrap's (kBound*):
 * a merged chart is kept only if its normalized area-weighted p95 of the
 * angle distortion log2(sigma1 / sigma2) and of |log2(sigma1 sigma2)| are
 * both at most these (about 1.4 : 1). kBound* decides when a chart is split;
 * merging up to it made C4's cylinder, sphere and torus two visibly
 * stretched charts each (owner, 2026-12-07). */
inline constexpr double kChartMergeAngleP95 = 0.5;
inline constexpr double kChartMergeAreaP95 = 0.5;
/** A chart lies flat without stretch if no triangle's angle or area
 * distortion (as above) is over this, about 1.4%. Two such charts merge only
 * if their union is one too (plan 2026-12-21-uv-merge-unstretched). 0.001 to
 * 0.1 gave the same charts on the shapes tried. */
inline constexpr double kChartFlat = 0.02;

/* ---- Strategy budgets (§4.5) ----
 * Per stage. An evaluation is one energy (and gradient) evaluation; each
 * backtracking step of the line search is one. */
struct Budget {
  int32_t iterations;
  int32_t evaluations;
};
inline constexpr Budget kDirect = {1, 1};             /* one factorization, one solve */
inline constexpr Budget kArapLocalGlobal = {50, 51};  /* ARAP: local/global rounds */
inline constexpr Budget kAbfNewton = {30, 120};       /* ABF++: Newton steps on the angles */
inline constexpr Budget kSdNewton = {100, 400};       /* Tutte+SD, ARAP's guarded stage */
inline constexpr Budget kLbfgs = {500, 1000};
inline constexpr Budget kGradientDescent = {1000, 2000};
/** A strategy escalates when its energy hasn't decreased for this many
 * iterations in a row (§4.5). */
inline constexpr int32_t kStallIterations = 3;
/** L-BFGS history. */
inline constexpr int32_t kLbfgsHistory = 8;

/* ---- Convergence ----
 * The checks run in this order after each iteration:
 *  1. a value that isn't finite escalates;
 *  2. converged if the energy is at most kEnergyFloorRel of the first
 *     iterate's (exact charts reach zero, where a relative decrease is 0/0);
 *  3. converged if the gradient's max norm is at most kGradRel of the first
 *     iterate's;
 *  4. converged if the energy decreased, by at most kEnergyRel of itself,
 *     and the gradient's max norm is at most kGradStallRel of the first's;
 *  5. an iteration whose energy didn't decrease (the line search found no
 *     step) is a stalled one, never a converged one; kStallIterations of them
 *     in a row escalate. */

/** Newton, Gauss-Newton and L-BFGS. */
inline constexpr double kEnergyFloorRel = 0x1p-80;
inline constexpr double kGradRel = 0x1p-30;
inline constexpr double kEnergyRel = 0x1p-40;
inline constexpr double kGradStallRel = 0x1p-15;
/** ARAP local/global: converged when the energy's relative decrease over a
 * round is at most kArapEnergyRel. */
inline constexpr double kArapEnergyRel = 0x1p-20;
/* No CG constants: CG is not the large-chart route (plan OI-UV-10). On LSCM
 * at 1e5 triangles (W8 review), Eigen's CG with IC(0) at a residual of 2^-20
 * still took 7156 iterations and was 4.6 % off the direct solution. */

/* ---- Line search (§4.5) ---- */
inline constexpr double kArmijo = 0x1p-13;       /* sufficient decrease, about 1.2e-4 */
inline constexpr double kBacktrack = 0.5;        /* step shrink per backtrack */
inline constexpr int32_t kMaxBacktracks = 30;
inline constexpr double kFirstStepOfMaxStep = 0.8; /* §4.5: the first step is 0.8 x min max_step */

/* ---- Linear solvers (§4.5, W9a) ---- */

/** LDLT: pivot k with |d_k| <= max(kPivotRel * |a_kk|, 2^-60 * max |diagonal|)
 * is near zero (litestl's per-column test; the floor is litestl's
 * LdltOptions::pivot_floor_rel), and the factorization reports the matrix
 * singular (or, for ABF++'s reduced matrix, regularizes and retries). */
inline constexpr double kPivotRel = 0x1p-40;
/** ABF++'s regularization: kRegularize * max |diagonal| added to the
 * diagonal, times 2^10 on each retry, at most kRegularizeRetries times. */
inline constexpr double kRegularize = 0x1p-30;
inline constexpr int32_t kRegularizeRetries = 3;
/** Ordering::Auto's threshold for the UV stages' supernodal LDLT: nested
 * dissection from this many entries in the upper triangle, AMD below (W9b
 * step 6; litestl's SupernodalOptions default). */
inline constexpr int64_t kAutoNdMinNnz = 4000000;
/** The threshold for a Newton stage (Tutte+SD's, ABF++'s, ARAP's Newton
 * stage), which factors one analyzed pattern many times: nested dissection
 * wins from about 4 factorizations at every size measured, down to 1.5e6
 * entries (charts of about 2e5 triangles; owner, 2026-12-07). */
inline constexpr int64_t kAutoNdMinNnzNewton = 1500000;

/* ---- Flips (§4.3, W10a) ---- */

/** A planar face's Lawson flips are capped at kFlipsPerEdge times its
 * interior edge count. Lawson's algorithm terminates, but its worst case is
 * O(n^2) flips for n corners, so a sheared n-gon can legitimately need more
 * than the cap. Reaching it is reported, the face keeps the flips made so far
 * (a valid triangulation), and its remaining non-Delaunay edges are counted.
 * W10a measured it: on the cases the worst face needs 1 flip per interior
 * edge, so the cap never binds there (built log, W10a). */
inline constexpr int32_t kFlipsPerEdge = 64;

/* ---- Pins (§4.6) ---- */

/** A soft pin is unmet (reported, PinsUnmet) when its UV is farther than
 * kPinUnmetRel times the chart's UV diameter from its target. Hard pins are
 * fixed variables, so their residual is 0. */
inline constexpr double kPinUnmetRel = 0x1p-10;
/** The weight of a soft pin's least-squares term, 1/2 w |u - target|^2, in
 * the chart's scaled frame (mean edge length near 1), relative to a good
 * triangle's term (W10b). The plan gives no number. On a developable chart
 * LSCM's energy is zero for every similarity of the isometry, so the soft
 * terms alone pick the similarity (their least-squares fit) and the weight
 * doesn't matter; elsewhere it trades pins against distortion. */
inline constexpr double kSoftPinWeight = 1.0;

/* ---- Tutte's linear solve (W10b) ----
 * Mean-value weights aren't symmetric (w_ij != w_ji), so Tutte's system
 * isn't an energy's and LDLT can't solve it directly. It is solved by
 * restarted GMRES, preconditioned on the right by the LDLT of the
 * symmetrized system (weights (w_ij + w_ji) / 2, an SPD Laplacian with the
 * boundary fixed). Uniform weights make the preconditioner equal to the
 * system, so GMRES reaches the solution in the first iterate. */

/** GMRES stops, per coordinate, when ||b - A x|| <= kTutteResidualRel ||b||
 * or the componentwise backward error, max_i |r_i| / ((|A| |x|)_i + |b_i|),
 * is at most kTutteResidualRel. The second is what a chart with short edges
 * can reach: on G6 (seed 2) the residual relative to |b| stalls at 4e-9 and
 * the backward error at 3e-12, about 10^4 eps. 2^-32 is 2^8 below float's
 * resolution, which the UVs are stored in. */
inline constexpr double kTutteResidualRel = 0x1p-32;
/** Inner iterations (one preconditioner solve and one product each) per
 * coordinate, over all restarts; and the Krylov basis kept between
 * restarts. */
inline constexpr Budget kTutteKrylov = {200, 200};
inline constexpr int32_t kTutteRestart = 16;

/* ---- ABF++'s angle stage (W11) ---- */

/** The angle stage converges when max(stationarity, |C|_inf), in radians,
 * is at most kAbfResidualAbs (the solver core's absolute floor,
 * ConvergenceOptions::grad_floor_abs), as well as by the relative tests
 * above. An exact chart starts at rounding noise: its constraints miss by a
 * few ulp of 2 pi, and the weights (up to 2^12 / kThinWeight) magnify that
 * in the stationarity to about 2^-38, which no iteration can reduce by
 * kGradRel. At 2^-32 the angles are consistent to far better than Exact's
 * 2^-14 needs (an angle error d changes sigma by about d cot(alpha), at
 * most 2^6 d on a good triangle). The plan gives no number (W11's choice). */
inline constexpr double kAbfResidualAbs = 0x1p-32;

/* ---- The nonlinear recipes, ARAP and Tutte+SD (W12) ---- */

/** The absolute energy floor of their solves, per unit of weighted 3-D area
 * (the sum of policy weight times area over the distortion rows, in the
 * chart's scaled frame): converged once E <= kNlEnergyFloor * that sum. Both
 * energies are 0 on an isometry (ARAP at its target scale), and an exact
 * start such as LSCM's layout of a developable chart has an energy of
 * rounding noise, which no iteration lowers by kEnergyFloorRel, so without a
 * floor it would stall (litestl solve.md, "Absolute floors"). 2^-72 per unit
 * area is a sigma error of about 2^-37 (ARAP: (sigma - 1)^2 per singular
 * value; symmetric Dirichlet: about 4 (sigma - 1)^2), 2^13 below the float2
 * the UVs are stored in. The plan gives no number (W12's choice). */
inline constexpr double kNlEnergyFloor = 0x1p-72;

/** The flip guard's margin (guard.h): a guard row stays valid while its det
 * is above kGuardMargin times its rest 2A (at the stage's target scale), so
 * an energy without a barrier (ARAP) can't drive det down to rounding noise,
 * where rounded positions flip it. A row starting at or below its margin
 * gets half its start det. det = 2^-20 2A is sigma1 sigma2 = 2^-20, far
 * outside any accepted layout, and 2^32 above the rounding of det for a
 * triangle that isn't near-degenerate. W12's choice; the plan gives none. */
inline constexpr double kGuardMargin = 0x1p-20;

} // namespace ubertopo::uv::defaults
