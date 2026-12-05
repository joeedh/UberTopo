#pragma once

/* Tutte+SD (plan 2026-12-02-uv-generation §4.6, §15 item 9; W12): Tutte's
 * embedding onto a circle (tutte.h), then the symmetric Dirichlet energy
 * minimized by Newton under the flip guard (SLIM-like; Rabinovich et al.
 * 2017, with Smith et al.'s analytic projected Hessian, nonlinear.h).
 *
 * - **The start** is Tutte's layout (mean-value weights by default; Tutte
 *   ignores pins), in the chart's orientation. Tutte is flip-free in exact
 *   arithmetic (Floater), and symmetric Dirichlet is infinite at zero area,
 *   so the guard keeps every triangle valid that starts valid.
 * - **The energy:** sum_t w_t A_t Psi_SD(F_t) over the operator triangles
 *   (good 1, thin kThinWeight), edge springs at kSpringWeight for
 *   near-degenerate triangles, and for any triangle Tutte's layout already
 *   flipped or collapsed in double (its energy would be infinite, or would
 *   hold it mirrored; the guard can't repair it, and acceptance rejects the
 *   chart if it stays flipped).
 * - **Pins** are soft terms (NlSoftPinKind, kSoftPinWeight), kept back by the
 *   guard: a pin that would need a flip (or a scale the energy won't take)
 *   stays unmet and is reported (PinsUnmet, beyond kPinUnmetRel of the
 *   chart's UV diameter). The pins that count are pins.h's: with two or more
 *   distinct ones (Pinned) the hard pins and the soft pins that count become
 *   terms, and Tutte's layout is first moved onto them by the least-squares
 *   orientation-keeping similarity. Tutte+SD never mirrors: it keeps Tutte's
 *   orientation, so pins that demand a reflection are left unmet (§15 item
 *   9). With one distinct pin (Translate) or none (Anchors) the layout is
 *   solved unpinned, with the gauge of nonlinear.h's add_gauge on the
 *   anchors (one fixed, the other on its line: SD's Hessian has translation
 *   and rotation null modes), then placed as LSCM's (place_unpinned) and
 *   moved onto its one pin.
 * - **Strategies:** Newton under kSdNewton, escalating to L-BFGS (kLbfgs)
 *   and gradient descent (kGradientDescent), each line search capped by the
 *   guard's max_step. Convergence as arap.h, with the absolute energy floor
 *   kNlEnergyFloor. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/param/tutte.h"

namespace ubertopo::uv {

struct TutteSdOptions {
  Policy policy = default_policy(RecipeKind::Nonlinear);
  TutteOptions tutte; /* the start */
  defaults::Budget newton = defaults::kSdNewton;
  defaults::Budget lbfgs = defaults::kLbfgs;
  defaults::Budget gradient_descent = defaults::kGradientDescent;
  double soft_pin_weight = defaults::kSoftPinWeight;
  double energy_floor = defaults::kNlEnergyFloor; /* per unit of weighted area */
  double pivot_rel = defaults::kPivotRel;
};

/** What tutte_sd_chart did, beyond the ChartReport. */
struct TutteSdTrail {
  uint32_t start_flips = 0;    /* guard rows Tutte's layout violates (not near-degenerate) */
  uint32_t start_springs = 0;  /* operator triangles given springs for it */
  int32_t strategy = -1;       /* the strategy that ended the solve (0 Newton, 1 L-BFGS, 2 gradient descent) */
  int32_t iterations = 0;      /* the SD solve's, all strategies */
  double energy_first = 0.0, energy = 0.0;
};

/** Solves chart @p c by Tutte+SD (see the header comment), as lscm_chart. */
bool tutte_sd_chart(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls,
                    std::span<const TriClass> judge_cls, const TutteSdOptions &opt, litestl::util::Vector<double2> &uv,
                    ChartReport &rep, const char *&reason, TutteSdTrail *trail = nullptr);

/** The uvlab method "tutte-sd". */
class TutteSdMethod final : public Method {
public:
  TutteSdOptions opt;

  const char *name() const override
  {
    return "tutte-sd";
  }
  const char *description() const override
  {
    return "Tutte, then symmetric Dirichlet by Newton under the flip guard (W12)";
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
