#pragma once

/* LSCM, the linear conformal stage (plan 2026-12-02-uv-generation §4.6,
 * W10b), and the placement of an unpinned layout that Tutte shares.
 *
 * The energy: one LscmKind row per operator triangle (ChartSet::op, so the
 * flip pass's triangles, P3), a linear residual of two components over the
 * triangle's three UV vertices. With the triangle's isometric frame
 * (frame.h: corners (0, 0), (x1, 0), (x2, y2)) and its UVs (u_i, v_i):
 *   r1 = s (y2 (u1 - u0) + x2 (v1 - v0) - x1 (v2 - v0))
 *   r2 = s (x1 (u2 - u0) - x2 (u1 - u0) + y2 (v1 - v0))
 * r1 and r2 are 2A s times the Cauchy-Riemann defects (u_x - v_y, u_y + v_x),
 * so they vanish exactly on a similarity of the frame, and the energy
 * 1/2 w |r|^2 with s = 1 / sqrt(2A) is the triangle's area times the squared
 * defect (Lévy et al. 2002). The policy (classes.h, the Linear recipe) sets w:
 *  - good triangles 1, needles and caps kThinWeight;
 *  - a near-degenerate triangle keeps its own term as the stand-in, at
 *    kSpringWeight times the chart's mean term weight (the mean of w over its
 *    other triangles, 1 if it has none), with s = 1 / L1 instead of
 *    1 / sqrt(2A): the term still vanishes on an exact map, but its
 *    coefficients are a good triangle's size, and finite at zero area (W10b's
 *    choice; the plan only says "its own term").
 * Every coefficient is fixed, so the solver core's Direct strategy solves it
 * in one factorization (litestl solve/, kDirect).
 *
 * Pins (pins.h): Pinned charts fix their hard pins at their targets and add
 * soft pins as SoftPinKind terms; a chart whose hard pins demand a reflection
 * is solved with v negated (targets and result), and reported mirrored. An
 * unpinned chart fixes its two anchors at (0, 0) and (d, 0), d their 3-D
 * distance, then is placed (place_unpinned); a Translate chart is placed and
 * then moved so its one pin lands on its target exactly.
 *
 * Units: the solve runs in the chart's scaled frame (ChartSet::uv_pos, mean
 * edge length near 1), with pin targets scaled by the same power of two; the
 * result is scaled back exactly, to world UV units. A hard pin's stored
 * float2 is therefore its target, bit for bit.
 *
 * Determinism (P1): the solver core is bit-identical for any thread count;
 * the kinds' rows follow the chart's operator triangles in order; the anchors
 * and pin choices break ties by persistent ID (pins.h). */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/linear.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

using litestl::math::double2;

struct LscmOptions {
  Policy policy = default_policy(RecipeKind::Linear);
  /** Rotate an unpinned chart to its principal axes (§4.6, optional). */
  bool principal_axes = false;
  defaults::Budget budget = defaults::kDirect; /* per solve */
  double pivot_rel = defaults::kPivotRel;
  LinearOptions linear;
  double soft_pin_weight = defaults::kSoftPinWeight;
  /** Solve every chart as unpinned (anchors, then placed), whatever its pins
   * (W12: ARAP fits the pins' similarity to this layout). */
  bool ignore_pins = false;
};

/** Twice the 3-D area of chart @p c's judge triangles (from their frames, in
 * the scaled frame) and of the layout @p uv (chart-local, the same units),
 * summed in triangle order: |A_uv| per triangle, so folds don't cancel. */
void chart_areas(const ChartSet &cs, uint32_t c, std::span<const double2> uv, double &twice_a3d, double &twice_auv);

/** Places an unpinned layout @p uv of chart @p c (chart-local, scaled
 * frame): scaled about the origin so its UV area (sum |A_uv|) equals its
 * 3-D area, rotated to its principal axes if asked (the major axis along u;
 * the second moments of its UV vertices), and centred on the midpoint of its
 * box. Leaves @p uv as it is if either area is zero. */
void place_unpinned(const ChartSet &cs, uint32_t c, std::span<double2> uv, bool principal_axes);

/** The mean policy weight of chart @p c's operator triangles that aren't
 * near-degenerate (1 if there are none): the scale of the stand-ins. */
double mean_term_weight(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const Policy &policy);

/** Solves chart @p c by LSCM (see the header comment). @p op_cls holds the
 * classes of cs.op (classify_tris). On success @p uv gets one UV per UV
 * vertex of the chart, in its order, in world UV units, and @p rep the
 * solves' totals, codes, mirroring and convergence; false, with @p reason
 * set, if the chart can't be solved (no anchors, a failed factorization).
 * @p frames, if not empty, replaces the operator triangles' frames: one per
 * operator triangle of the chart, in its order (frames[t - op_begin]), in
 * the scaled frame. ABF++'s reconstruction (abf.h) passes the frames of its
 * angles; the classes (and so the weights) stay @p op_cls's. */
bool lscm_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, const LscmOptions &opt,
                litestl::util::Vector<double2> &uv, ChartReport &rep, const char *&reason,
                std::span<const TriFrame> frames = {});

/** The uvlab method "lscm": every seam chart by lscm_chart, refusing those
 * that aren't disks (NotDisk), then acceptance (accept.h). */
class LscmMethod final : public Method {
public:
  LscmOptions opt;

  const char *name() const override
  {
    return "lscm";
  }
  const char *description() const override
  {
    return "LSCM with the pin rules and anchors (W10b)";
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
