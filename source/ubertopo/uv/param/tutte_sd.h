#pragma once

/* Tutte+SD (plan 2026-12-02-uv-generation §4.6, §15 item 9; W12): a valid
 * start, LSCM's layout or Tutte's embedding onto a circle (tutte.h), then
 * the symmetric Dirichlet energy minimized by Newton under the flip guard
 * (SLIM-like; Rabinovich et al. 2017, with Smith et al.'s analytic projected
 * Hessian, nonlinear.h).
 *
 * - **The start** (owner, 2026-12-05) is LSCM's layout (lscm.h) when it is
 *   valid: no guard row flipped or of zero area in double, near-degenerate
 *   rows included, and a boundary that neither crosses nor touches itself
 *   (overlap.h's test, as acceptance runs it, on the start's float2 values; a
 *   truncated test counts as overlapping). Otherwise, and when LSCM fails or
 *   mirrors the chart, the start is Tutte's layout (mean-value weights by
 *   default). Tutte's is globally bijective in exact arithmetic (Floater);
 *   LSCM's without flips is only locally injective, hence the overlap test.
 *   LSCM's is far closer to SD's minimizer on most charts: on Z1's grid at
 *   10^5 faces Newton takes 1 iteration from it, and 21 from Tutte's circle.
 *   LSCM's layout is computed with the pins ignored (LscmOptions::ignore_pins,
 *   as ARAP's prefit), so both starts reach the pins the same way (below).
 *   Either way the start is in the chart's orientation, and symmetric
 *   Dirichlet is infinite at zero area, so the guard keeps every triangle
 *   valid that starts valid.
 *
 *   A chart whose solve from LSCM's start doesn't converge (ChartReport::
 *   converged) is solved again from Tutte's, and keeps that result. Two kinds
 *   of chart need it on the default sweep. A start already at the minimum up
 *   to the input's rounding (S3, the developable cone, in float) has a
 *   gradient so small that the relative test (kGradRel of the first
 *   gradient) lies below rounding noise, and the solve stalls there. And on
 *   an extreme chart (T2 with one seam) Newton from LSCM's start stalls far
 *   above the minimum it reaches from Tutte's. ChartReport::start is the
 *   start of the kept result.
 * - **The energy:** sum_t w_t A_t Psi_SD(F_t) over the operator triangles
 *   (good 1, thin kThinWeight), edge springs at kSpringWeight for
 *   near-degenerate triangles, and for any triangle Tutte's layout already
 *   flipped or collapsed in double (its energy would be infinite, or would
 *   hold it mirrored; the guard can't repair it, and acceptance rejects the
 *   chart if it stays flipped). An LSCM start has no such triangle.
 * - **Pins** are soft terms (NlSoftPinKind, kSoftPinWeight), kept back by the
 *   guard: a pin that would need a flip (or a scale the energy won't take)
 *   stays unmet and is reported (PinsUnmet, beyond kPinUnmetRel of the
 *   chart's UV diameter). The pins that count are pins.h's: with two or more
 *   distinct ones (Pinned) the hard pins and the soft pins that count become
 *   terms, and the start is first moved onto them by the least-squares
 *   orientation-keeping similarity. Tutte+SD never mirrors: it keeps the
 *   chart's orientation, so pins that demand a reflection are left unmet
 *   (§15 item 9). With one distinct pin (Translate) or none (Anchors) the
 *   layout is solved unpinned, with the gauge of nonlinear.h's add_gauge on the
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
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/method.h"
#include "ubertopo/uv/param/tutte.h"

namespace ubertopo::uv {

/** LSCM's options for Tutte+SD's start: pins ignored (see the header comment). */
inline LscmOptions sd_lscm_options()
{
  LscmOptions o;
  o.ignore_pins = true;
  return o;
}

struct TutteSdOptions {
  Policy policy = default_policy(RecipeKind::Nonlinear);
  /** Start from LSCM's layout when it is valid. Off: always Tutte's, as W12
   * built the stage. */
  bool lscm_start = true;
  LscmOptions lscm = sd_lscm_options(); /* the LSCM start */
  TutteOptions tutte;                   /* the start when LSCM's isn't valid */
  defaults::Budget newton = defaults::kSdNewton;
  defaults::Budget lbfgs = defaults::kLbfgs;
  defaults::Budget gradient_descent = defaults::kGradientDescent;
  double soft_pin_weight = defaults::kSoftPinWeight;
  double energy_floor = defaults::kNlEnergyFloor; /* per unit of weighted area */
  double pivot_rel = defaults::kPivotRel;
  LinearOptions linear = newton_linear_options(); /* the SD solve's; lscm and tutte keep their own */
};

/** What became of the LSCM start (TutteSdTrail::lscm). */
enum class SdLscmStart : uint8_t {
  Off,      /* TutteSdOptions::lscm_start is off */
  Used,     /* valid, and the start */
  Failed,   /* lscm_chart failed (no anchors, a failed factorization) */
  /* LSCM mirrored the chart: pins that demand a reflection, honoured only when
   * TutteSdOptions::lscm doesn't ignore pins (not the default, sd_lscm_options;
   * test_uv_expect_tutte_sd --lscm-pins honour) */
  Mirrored,
  Flips,    /* a guard row flipped or of zero area */
  Overlaps, /* the boundary crosses or touches itself, or the test was truncated */
  Unconverged, /* used, but the solve from it didn't converge; solved again from Tutte's */
};
const char *sd_lscm_start_name(SdLscmStart s);

/** What tutte_sd_chart did, beyond the ChartReport. */
struct TutteSdTrail {
  StartKind start = StartKind::None; /* as ChartReport::start */
  SdLscmStart lscm = SdLscmStart::Off;
  uint32_t lscm_flips = 0;     /* guard rows LSCM's layout flips, near-degenerate ones included */
  uint32_t lscm_overlaps = 0;  /* LSCM's layout's boundary crossings and touches */
  int32_t lscm_iterations = 0; /* Unconverged: the iterations of the solve from LSCM's start */
  /* the rest describe the solve whose result was kept */
  uint32_t start_flips = 0;    /* guard rows the start violates (not near-degenerate) */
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
    return "LSCM's layout (Tutte's if LSCM's isn't valid), then symmetric Dirichlet by Newton under the flip guard "
           "(W12)";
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
