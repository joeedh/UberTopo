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
 * Phase 3 will add options (budgets, determinism mode, the recipe) to
 * MethodInput and a strategy trail to MethodOutput (§4.8's per-chart
 * report); the runner passes them through without knowing them. */

#include <cstdint>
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
  /* The output places charts in one shared UV space (stored or packed UVs),
   * so overlaps between charts count. False for charts left in their own
   * frames, all near the origin (§5.2's between_charts). */
  bool packed = false;
};

struct MethodInput {
  const topo::ComplexBase *k = nullptr;
  std::string_view layout;
  const ChartSet *cs = nullptr; /* built from k and layout in traits().charts mode */
};

struct MethodOutput {
  litestl::util::Vector<litestl::math::float2> uv; /* one per UV vertex */
  litestl::util::Vector<ChartOutcome> chart;       /* one per chart */
  MethodStatus status = MethodStatus::Ok;
  const char *reason = nullptr; /* the run's reason, or the first chart's that isn't Ok */
  uint32_t charts_ok = 0, charts_refused = 0, charts_failed = 0;
  bool no_input = false; /* the method had nothing to work from (set by the method) */
  uint64_t ns = 0;       /* wall time of Method::run; informational only */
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

} // namespace ubertopo::uv
