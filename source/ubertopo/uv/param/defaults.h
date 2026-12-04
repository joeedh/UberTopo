#pragma once

/* Phase 2's numbers for phase 3 (plan 2026-12-02-uv-generation §4.5, §4.6,
 * §8.3; W8): the triangle-class thresholds, the per-class policy, the
 * acceptance bound and feedback, and the iteration and evaluation budgets of
 * each strategy.
 *
 * Every value is provisional until the owner reviews W8 (plan §15). Nothing
 * reads them yet: W9 to W16 do, as the defaults of their options, so tests
 * can still vary them (§4.6: the policy is part of the recipe). Budgets
 * count iterations and evaluations, never time (P1).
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
/** Near-degenerate triangles lose their distortion terms and get a spring on
 * each edge (rest length the 3-D length), weighted kSpringWeight times the
 * chart's mean distortion-term weight. They keep a flip-guard row. */
inline constexpr double kSpringWeight = 0x1p-10;
/** ABF++: target angles are clamped to [kAbfMinAngle, pi - 2 kAbfMinAngle]
 * radians, and mean-value weights at caps use the same clamp. */
inline constexpr double kAbfMinAngle = 0x1p-6;

/* ---- Acceptance (§4.6) and feedback (§4.4, D7) ---- */

/** The default distortion bound of `unwrap` (on unless the options turn it
 * off): a chart whose area-weighted p95 of log2(sigma1 / sigma2) is above
 * kBoundAngleP95, or whose p95 of |log2(sigma1 sigma2)| (normalized) is above
 * kBoundAreaP95, goes back to charting and is split. */
inline constexpr double kBoundAngleP95 = 1.0;
inline constexpr double kBoundAreaP95 = 2.0;
/** Feedback rounds per chart: at most ceil(log2(faces)), and never more than
 * this. Each round splits one failing piece in two. */
inline constexpr int kMaxFeedbackRounds = 12;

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

/* ---- Convergence ---- */

/** Newton, Gauss-Newton and L-BFGS: converged when the gradient's max norm is
 * at most kGradRel of the first iterate's, or the energy's relative decrease
 * over an iteration is at most kEnergyRel. */
inline constexpr double kGradRel = 0x1p-30;
inline constexpr double kEnergyRel = 0x1p-40;
/** ARAP local/global: converged when the energy's relative decrease over a
 * round is at most kArapEnergyRel. */
inline constexpr double kArapEnergyRel = 0x1p-20;
/** Preconditioned CG: relative residual, and its iteration cap as a
 * multiple of sqrt(n), at least kCgMinIterations. */
inline constexpr double kCgResidualRel = 0x1p-40;
inline constexpr int32_t kCgIterationsPerSqrtN = 20;
inline constexpr int32_t kCgMinIterations = 200;

/* ---- Line search (§4.5) ---- */
inline constexpr double kArmijo = 0x1p-13;       /* sufficient decrease, about 1.2e-4 */
inline constexpr double kBacktrack = 0.5;        /* step shrink per backtrack */
inline constexpr int32_t kMaxBacktracks = 30;
inline constexpr double kFirstStepOfMaxStep = 0.8; /* §4.5: the first step is 0.8 x min max_step */

/* ---- Linear solvers (§4.5, W9a) ---- */

/** LDLT: a pivot with |d| <= kPivotRel * max |diagonal| is near zero, and
 * the factorization reports the matrix singular (or, for ABF++'s reduced
 * matrix, regularizes and retries). */
inline constexpr double kPivotRel = 0x1p-40;
/** ABF++'s regularization: kRegularize * max |diagonal| added to the
 * diagonal, times 2^10 on each retry, at most kRegularizeRetries times. */
inline constexpr double kRegularize = 0x1p-30;
inline constexpr int32_t kRegularizeRetries = 3;

/* ---- Flips (§4.3, W10) ---- */

/** A planar face's Lawson flips are capped at kFlipsPerEdge times its
 * interior edge count. Lawson's algorithm terminates on a planar face in
 * O(n^2) flips, so the cap only guards against a bug; reaching it is
 * reported, and the face keeps the flips made so far. */
inline constexpr int32_t kFlipsPerEdge = 64;

} // namespace ubertopo::uv::defaults
