#pragma once

/* ARAP, as rigid as possible (plan 2026-12-02-uv-generation §4.6, §15 items
 * 4 and 10; W12; Liu et al. 2008), on litestl's solver core.
 *
 * The energy is sum_t w_t A_t |F_t - s R_t|^2 over the chart's operator
 * triangles (nonlinear.h): F the triangle's Jacobian from its isometric
 * frame, R the nearest rotation, s the target scale, w the policy weight
 * (classes.h, the Nonlinear recipe). Near-degenerate triangles get edge
 * springs at kSpringWeight instead. Every triangle keeps a flip-guard row
 * (guard.h), used by the Newton stage.
 *
 * The stages:
 *  1. **The start** is LSCM's layout of the chart, with its pins (lscm.h),
 *     or Tutte's (tutte.h) if LSCM's flips a triangle that isn't
 *     near-degenerate (checked on the guard rows, in double) and Tutte's
 *     flips fewer. Tutte ignores pins, so a pinned chart's Tutte start is
 *     moved onto its pins by the least-squares similarity, and its hard pins
 *     are then set to their targets.
 *  2. **Local/global** under kArapLocalGlobal (ArapLocalKind: the local step
 *     fits each triangle's rotation, the global step solves the constant
 *     Laplacian-like system, factored once), converged at a relative
 *     decrease of kArapEnergyRel. That system is L ⊗ I₂, so it is factored
 *     as the scalar L, with u and v as two right-hand sides (linear.h's
 *     scalar mode; owner decision 3 of W9b).
 *  3. **The guarded Newton stage**, under kSdNewton (IsoKind's ARAP energy
 *     with its analytic projected Hessian and the flip guard's step limit).
 *     It runs when ArapOptions::newton_stage says: by default (IfNeeded) when
 *     local/global flipped a triangle that was valid at the start, or didn't
 *     converge. It starts from local/global's result when that flipped
 *     nothing new, and from the start otherwise, so a valid start stays
 *     valid.
 *
 * Pins and placement (pins.h; §4.6):
 *  - **Anchors** (no pin) and **Translate** (one): the start is LSCM's
 *    unpinned layout; the global step fixes the first anchor (and the Newton
 *    stage also keeps the second on its line, add_gauge, as its Hessian has
 *    a rotation null mode). The result is turned so the anchors lie along +u
 *    again, then placed as LSCM's (place_unpinned: UV area = 3-D area,
 *    centred), and a Translate chart moved onto its pin exactly.
 *  - **Pinned:** the hard pins are fixed at their targets, soft pins (only
 *    with fewer than two hard pins) are NlSoftPinKind terms. Before the
 *    solve the stage fits the similarity the pins define (§15 item 10): the
 *    least-squares orientation-keeping similarity from LSCM's unpinned
 *    layout (at 3-D scale) to the counted pins' targets, and its scale is
 *    ARAP's target scale s. Without it, pins at 1/8 scale (S5) pull against
 *    an energy that wants scale 1, and no map is exact.
 *  - **Mirrored** (pins that demand a reflection, decided by LSCM): the
 *    stage solves with v negated, as LSCM does, so its rotations are fitted
 *    in the chart's own orientation (§15 item 4), and negates v back.
 *
 * Convergence: the solver core's tests with defaults.h's values, plus an
 * absolute energy floor of kNlEnergyFloor per unit of weighted area, so an
 * exact start (LSCM on a developable chart) converges with no iteration.
 * ChartReport::converged is the last stage's "converged or still decreasing
 * when its budget ran out". Its budgets add up every solve the chart ran
 * (LSCM's, Tutte's, the prefit's, local/global's, Newton's). */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/param/tutte.h"

namespace ubertopo::uv {

/** When ARAP runs its guarded Newton stage (see the header comment). */
enum class ArapNewton : uint8_t {
  Off,      /* local/global only */
  IfNeeded, /* after local/global flips a triangle or doesn't converge */
  Always,   /* after every local/global solve */
};

struct ArapOptions {
  Policy policy = default_policy(RecipeKind::Nonlinear);
  LscmOptions lscm;   /* the start, and the prefit's unpinned layout */
  TutteOptions tutte; /* the start when LSCM's flips */
  defaults::Budget local_global = defaults::kArapLocalGlobal;
  defaults::Budget newton = defaults::kSdNewton;
  ArapNewton newton_stage = ArapNewton::IfNeeded;
  /** Rotate an unpinned chart to its principal axes (as LSCM's option). */
  bool principal_axes = false;
  double soft_pin_weight = defaults::kSoftPinWeight;
  double energy_floor = defaults::kNlEnergyFloor; /* per unit of weighted area */
  double pivot_rel = defaults::kPivotRel;
  /** Local/global's (in the scalar mode, linear.h); lscm and tutte keep
   * their own. */
  LinearOptions linear;
  /** The Newton stage's. */
  LinearOptions newton_linear = newton_linear_options();
};

/** What arap_chart did, beyond the ChartReport (for tests and uvlab). */
struct ArapTrail {
  bool tutte_start = false;   /* LSCM's start flipped, and Tutte's was used */
  uint32_t start_flips = 0;   /* invalid guard rows of the start, near-degenerate ones not counted */
  double scale = 1.0;         /* ARAP's target scale (the pins' similarity) */
  bool newton = false;        /* the guarded Newton stage ran */
  bool newton_from_start = false;
  uint32_t local_global_flips = 0; /* rows local/global flipped that were valid at the start */
  int32_t local_global_iterations = 0;
  int32_t newton_iterations = 0;
  bool local_global_scalar = false; /* local/global factored L, not L ⊗ I₂ (linear.h) */
  /* wall times, reported only: building and preparing the local/global
   * problem (its 2 x 2 pattern), and its solve */
  double local_global_prepare_seconds = 0.0;
  double local_global_seconds = 0.0;
};

/** Solves chart @p c by ARAP (see the header comment), as lscm_chart:
 * @p uv one UV per UV vertex of the chart, world UV units. @p op_cls and
 * @p judge_cls are the classes of cs.op and cs.judge. */
bool arap_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls, std::span<const TriClass> judge_cls,
                const ArapOptions &opt, litestl::util::Vector<double2> &uv, ChartReport &rep, const char *&reason,
                ArapTrail *trail = nullptr);

/** The uvlab method "arap": every seam chart by arap_chart, refusing those
 * that aren't disks (NotDisk), then acceptance (accept.h). */
class ArapMethod final : public Method {
public:
  ArapOptions opt;

  const char *name() const override
  {
    return "arap";
  }
  const char *description() const override
  {
    return "ARAP from LSCM (Tutte if LSCM flips), local/global then the guarded Newton stage (W12)";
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
