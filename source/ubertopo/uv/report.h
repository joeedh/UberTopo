#pragma once

/* The parameterization report (plan 2026-12-02-uv-generation §4.8; W13 at
 * the owner's narrowed scope, plan 2026-12-03-uv-phase3 W13): per chart, its
 * class, its status, each attempt of the fallback chain (uv/param/chain.h)
 * and the step it ended on.
 *
 * An attempt names its step, the method, the method's status for the chart,
 * acceptance's code, the codes the stage set (ParamCode bits) and its reason.
 * At steps 4 and 5 a chart is laid out face by face; its attempt then counts
 * the pieces (faces) the step ran on and how many it accepted, and its
 * reason is the first rejected face's.
 *
 * Strategy trails, iterations and energies stay out of the report: they are
 * in each step's MethodOutput, which ChainDebug keeps when asked. */

#include <array>
#include <cstdint>

#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

/** The steps of §4.6's chain, numbered as the plan numbers them. */
enum class ChainStep : uint8_t {
  None = 0,       /* no step ran (a chart never reached the chain) */
  Requested = 1,  /* the requested method */
  Lscm = 2,       /* LSCM */
  TutteSd = 3,    /* Tutte+SD */
  Faces = 4,      /* one face per chart: planar faces projected isometrically, others by Tutte+SD */
  Projection = 5, /* each face in T(f)'s own projection (chain.h: why not one triangle per chart) */
};
inline constexpr int kChainSteps = 6; /* None and the five steps */
const char *chain_step_name(ChainStep s);

struct ChainAttempt {
  ChainStep step = ChainStep::None;
  const char *method = nullptr; /* Method::name() */
  MethodStatus status = MethodStatus::Failed;
  AcceptCode accept = AcceptCode::NotSolved;
  uint32_t codes = 0;           /* param_code_bit()s the stage set */
  const char *reason = nullptr; /* null when accepted */
  uint32_t pieces = 0, pieces_ok = 0; /* steps 4 and 5: faces run, faces accepted */
  uint8_t within_budget = 1;          /* the stage stayed within its iteration and evaluation budgets */
};

inline constexpr int kMaxAttempts = 5;

struct ChainChartReport {
  ChartClass cls = ChartClass::Disk;
  MethodStatus status = MethodStatus::Failed; /* Ok once a step accepted every piece */
  ChainStep step = ChainStep::None;           /* the step it ended on (the highest any face needed) */
  uint8_t attempts = 0;
  /* step 1 rejected it only for the distortion bound or a self-overlap:
   * §4.6 sends such a chart to feedback (W14); without
   * ChainOptions::feedback the chain goes on to steps 2-3 */
  uint8_t wants_feedback = 0;
  /* W14: with ChainOptions::feedback set for the chart, a wants_feedback
   * chart stops after step 1 and is left for feedback (seam_pipeline.h): no
   * layout (its corners are (0, 0), not counted as zeroed), step None, not
   * counted as failed */
  uint8_t to_feedback = 0;
  /* the step whose layout feedback splits: 1, or 2-3 for a chart that steps
   * 2-3 rejected only for the bound or a self-overlap after step 1 rejected
   * it for another reason (W14's reading of §4.6: feedback before step 4) */
  uint8_t feedback_step = 0;
  uint32_t pinned_faces_projected = 0; /* faces with pins laid out by a projection (pins ignored) */
  std::array<ChainAttempt, kMaxAttempts> attempt;

  const ChainAttempt *last() const
  {
    return attempts ? &attempt[attempts - 1] : nullptr;
  }
};

struct ParamReport {
  litestl::util::Vector<ChainChartReport> chart; /* one per seam chart */
  std::array<uint32_t, kChainSteps> ended_at{};  /* charts per final step */
  uint32_t failed = 0;    /* charts not accepted even at step 5 (their UVs are still finite) */
  uint32_t to_feedback = 0; /* charts left for feedback (ChainChartReport::to_feedback) */
  uint32_t zeroed = 0;    /* faces whose UVs the last resort set to (0, 0) */
  uint32_t leak_reruns = 0; /* charts re-run alone after a truncated overlap test (chain.h) */
};

/** One line per chart: status, final step, and each attempt's step, method,
 * status and reason. */
void format_report(const ParamReport &r, litestl::util::string &out);

} // namespace ubertopo::uv
