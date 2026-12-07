#pragma once

/* The method interface (plan 2026-12-02-uv-generation §4.6, §6.4, W6): what
 * the uvlab runner calls to turn a chart set into UVs, and what the
 * parameterizers of phase 3 (LSCM, ABF++, ARAP, Tutte+SD; W10b onward) plug
 * into. The two baselines of phase 1 are in baseline.h.
 *
 * A method reads:
 *  - the complex and the layout name (the input UVs, for methods that read
 *    them);
 *  - a ChartSet built from that layout in the chart mode the method asks for
 *    (MethodTraits::charts). Its UV vertices, judge and operator triangles,
 *    positions and pins (uv_pin, uv_pin_target) are the method's whole input
 *    geometry; positions are already in double (§4.1).
 * It writes one float2 per UV vertex (P2) and an outcome per chart:
 *  - Ok: every UV of the chart is finite;
 *  - Refused, with a reason: the method doesn't apply to the chart (a closed
 *    chart for a projection, input UVs that aren't set). Its UVs may be unset
 *    or partial; the metrics flag what isn't set;
 *  - Failed, with a reason: the method tried and produced no valid result.
 * The run's status is Failed if any chart failed, else Refused if any chart
 * was refused, else Ok. A run with no input at all (a reference layout with
 * no set UV) is Refused with `no_input` set, so a report can tell it from a
 * real refusal.
 *
 * run_method() wraps Method::run: it sizes the output (UVs unset, charts
 * Ok), times the call, enforces the contract (an Ok chart with a UV that
 * isn't finite becomes Failed, "non-finite output") and tallies the statuses.
 * The time is informational (P1): nothing on the output path reads it.
 *
 * Phase 3's single stages (LSCM, Tutte; W10b onward) set MethodTraits::param:
 * the runner builds their chart set with build_method_chart_set, which
 * excludes faces whose triangles are all near-degenerate (AllNearDegenerate,
 * §4.8) and puts the in-face Lawson flips (TessOverlay, P3) into the
 * operator set. They fill MethodOutput::report, one ChartReport per chart:
 * the codes the stage decided (§4.8), the solve's totals against its budget,
 * whether the chart was solved mirrored, and the acceptance verdict (§4.6,
 * accept.h). A chart that acceptance rejects is Failed with the verdict as
 * its reason, and keeps its finite UVs, so it can be measured and drawn.
 * The fallback chain (chain.h, W13) runs these stages per chart and keeps
 * its own report (uv/report.h); unwrap's options are W17's. */

#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"

namespace ubertopo::uv {

enum class MethodStatus : uint8_t { Ok, Refused, Failed };
const char *method_status_name(MethodStatus s);

/** One chart's outcome. @p reason is a string literal, null when Ok. */
struct ChartOutcome {
  MethodStatus status = MethodStatus::Ok;
  const char *reason = nullptr;
};

struct MethodTraits {
  ChartMode charts = ChartMode::Seams; /* the ChartSet the method reads */
  /* a phase-3 stage: its chart set excludes AllNearDegenerate faces and its
   * operator set carries the flip pass (build_method_chart_set) */
  bool param = false;
  /* The output places charts in one shared UV space (stored or packed UVs),
   * so overlaps between charts count. False for charts left in their own
   * frames, all near the origin (§5.2's between_charts). */
  bool packed = false;
};

/** Codes a single stage decides on a chart (§4.8), as bits of
 * ChartReport::codes. The codes the chart set carries (exclusions, forced
 * seams, pin conflicts and ignored pins) stay there. */
enum class ParamCode : uint8_t {
  NotDisk,      /* closed, with handles or not orientable: refused (only the pipeline cuts, §4.4) */
  PinsCoincide, /* hard pins at one UV point count as one; the others are left unmet (§4.6) */
  PinsUnmet,    /* a soft pin farther than kPinUnmetRel of the chart's UV diameter from its target */
};
inline constexpr uint32_t param_code_bit(ParamCode c)
{
  return 1u << uint32_t(c);
}
const char *param_code_name(ParamCode c);

/** Acceptance's verdict on a chart (§4.6, accept.h). */
enum class AcceptCode : uint8_t {
  Ok,
  NotSolved,    /* the stage produced no layout (refused or failed before acceptance) */
  NotFinite,    /* a stored UV isn't finite */
  NotConverged, /* the solve neither converged nor was still decreasing when its budget ran out */
  Flipped,      /* a triangle that isn't near-degenerate is flipped or has zero area, against the chart */
  ZeroArea,     /* the chart's UV area is zero */
  Overlaps,     /* the chart's boundary crosses or touches itself, or the overlap test was truncated */
  OverBound,    /* over the distortion bound (angle or area p95) */
};
const char *accept_code_name(AcceptCode c);

/** The layout a nonlinear stage started from (ARAP, Tutte+SD; W12): LSCM's,
 * or Tutte's when LSCM's wasn't valid. None for the other stages. */
enum class StartKind : uint8_t {
  None,
  Lscm,
  Tutte,
};
const char *start_kind_name(StartKind s);

/** What a phase-3 stage reports per chart (see the header comment). */
struct ChartReport {
  uint32_t codes = 0;                 /* param_code_bit()s */
  uint32_t unmet_pin = topo::NONE;    /* the first UV vertex left unmet (PinsCoincide, PinsUnmet) */
  int32_t iterations = 0;             /* the solves' iterations (the Krylov iterations for Tutte) */
  int32_t evaluations = 0;
  int32_t budget_iterations = 0;      /* what the solves were allowed */
  int32_t budget_evaluations = 0;
  uint32_t flipped = 0;               /* triangles flipped or zero in UV, near-degenerate ones not counted */
  uint32_t near_degenerate_flipped = 0;
  uint8_t solved = 0;                 /* a layout was computed */
  uint8_t converged = 0;              /* converged, or still decreasing when the budget ran out */
  uint8_t mirrored = 0;               /* solved with one UV axis negated (pins demand a reflection) */
  AcceptCode accept = AcceptCode::NotSolved;
  int32_t regularizations = 0;        /* ABF++: retries with a regularized reduced matrix (abf.h) */
  StartKind start = StartKind::None;  /* ARAP and Tutte+SD: the layout the solve started from */
  /* A string literal: why the stage didn't converge, acceptance's reason for a
   * NotConverged verdict; null to give the code's own name (ABF++, W11b) */
  const char *not_converged_reason = nullptr;

  bool within_budget() const
  {
    return iterations <= budget_iterations && evaluations <= budget_evaluations;
  }
};

struct MethodInput {
  const topo::ComplexBase *k = nullptr;
  std::string_view layout;
  const ChartSet *cs = nullptr; /* built from k and layout in traits().charts mode */
  /* Optional, one per chart: a phase-3 stage solves only the charts whose
   * entry is non-zero and refuses the others ("not in scope") without
   * solving them. Empty: every chart. The fallback chain (chain.h, W13) uses
   * it to run a step on the charts still pending. */
  std::span<const uint8_t> solve;
};

struct MethodOutput {
  litestl::util::Vector<litestl::math::float2> uv; /* one per UV vertex */
  litestl::util::Vector<ChartOutcome> chart;       /* one per chart */
  MethodStatus status = MethodStatus::Ok;
  const char *reason = nullptr; /* the run's reason, or the first chart's that isn't Ok */
  uint32_t charts_ok = 0, charts_refused = 0, charts_failed = 0;
  bool no_input = false; /* the method had nothing to work from (set by the method) */
  uint64_t ns = 0;       /* wall time of Method::run; informational only */
  litestl::util::Vector<ChartReport> report; /* one per chart from a phase-3 stage, else empty */
};

class Method {
public:
  virtual ~Method() = default;
  /** A short identifier ("planar"), used in paths and on the command line. */
  virtual const char *name() const = 0;
  virtual const char *description() const = 0;
  virtual MethodTraits traits() const = 0;
  /** Fills out.uv and out.chart, which run_method() has sized (every UV
   * unset, every chart Ok), and may set out.no_input and out.reason. */
  virtual void run(const MethodInput &in, MethodOutput &out) const = 0;
};

/** Runs @p m on @p in into @p out (see the header comment). */
void run_method(const Method &m, const MethodInput &in, MethodOutput &out);

/** The flip pass a runner applied for a phase-3 stage. */
struct MethodFlips {
  bool ran = false;
  int64_t nondelaunay = 0; /* interior T(f) edges of planar Ok faces still failing the 3-D test */
  int64_t cloned = 0;      /* faces the overlay cloned (flipped) */
  uint64_t flips = 0;
};

/** Builds the chart set @p m reads, from layout @p layout of @p k, in
 * m.traits().charts mode: for a phase-3 stage (traits().param) with
 * AllNearDegenerate faces excluded, and the operator set flipped by a
 * TessOverlay over @p cache (uv::default_flip_options()), reported in
 * @p flips if given. @p cache must be current for @p k. */
template <geom::CoordType C>
ChartBuildCode build_method_chart_set(const Method &m, const topo::Complex<C> &k, std::string_view layout,
                                      const topo::TessCache<C> &cache, ChartSet &out, MethodFlips *flips = nullptr);

extern template ChartBuildCode build_method_chart_set<double>(const Method &, const topo::Complex<double> &,
                                                              std::string_view, const topo::TessCache<double> &,
                                                              ChartSet &, MethodFlips *);
extern template ChartBuildCode build_method_chart_set<float>(const Method &, const topo::Complex<float> &,
                                                             std::string_view, const topo::TessCache<float> &,
                                                             ChartSet &, MethodFlips *);
extern template ChartBuildCode build_method_chart_set<geom::Lattice>(const Method &,
                                                                     const topo::Complex<geom::Lattice> &,
                                                                     std::string_view,
                                                                     const topo::TessCache<geom::Lattice> &,
                                                                     ChartSet &, MethodFlips *);

} // namespace ubertopo::uv
