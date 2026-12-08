#pragma once

/* The expectation evaluator (plan 2026-12-03-uv-phase3 §1, W10a): checks a
 * method family's result on one case point against the expectation table's
 * entries for it (gen/uv_cases/expect.h), with a message per failure. Phase
 * 3's family tests (W10b onward) call it per case point; uvlab can call
 * evaluate() on the runs it already has.
 *
 * What a result is (EvalInput): the complex and chart set it was solved on,
 * one stored float2 per UV vertex (before packing), and optionally the
 * method's per-chart outcomes, a RunReport of what the metrics can't see
 * (refusals with their faces, cut pieces, the fallback step, the flip
 * pass's counts, the budget), and the generated case (for kCaseNamed and
 * polygon numbers). A claim whose measure isn't supplied is NotMeasured,
 * never a pass.
 *
 * How each claim is measured (expect.h; phase 3 file §1):
 *  - Exact(tol), per chart: the max of LogSigma over the chart's Good
 *    triangles (classes.h, on the judge set), measured Normalized (pinned
 *    charts too) on the stored float2. The bound is max(tol, 2^-21 U / h):
 *    U the chart's largest |u| or |v| in normalized units, h the smallest
 *    altitude 2A / L1 of its good triangles in world units. It also fails if
 *    a triangle that isn't near-degenerate is flipped, or a good triangle has
 *    no value (unset, zero in UV). A chart without good triangles passes
 *    vacuously, and says so. The worst chart is reported;
 *  - Bounded(q <= v): a layout aggregate of the metrics at the default
 *    normalization (Metric, StretchGlobal, NotInjective, SelfOverlaps,
 *    Mirrored, TexelCv); Flipped counts flipped judge triangles that aren't
 *    near-degenerate; PinResidual is the largest |u - target| over Hard pins
 *    (soft pins are met within kPinUnmetRel or reported, not here); Charts
 *    is the report's count, else the chart set's; NonDelaunay and Cloned
 *    come from the report; the packing quantities from EvalInput::pack
 *    (NotMeasured without it); UntouchedChanged and RerunDiff from
 *    EvalInput::edit (NotMeasured without it); ProbeDiff from
 *    EvalInput::probe (NotMeasured without it: test_uv_probes supplies it
 *    and treats the verdict as a measurement, never a gate; W18);
 *  - Refuse(code): the code on the faces the entry names (a polygon, the
 *    case's named faces, or, for kNoPoly, anywhere). Exclusions (NoTess,
 *    Virtual, Aperture), forced seams and pin conflicts or ignored pins are
 *    read from the chart set; every code also from the report;
 *  - Cut(n): the report's pieces <= n, with at least one cut or split;
 *  - Fallback(step): the report's step <= step;
 *  - Survive (and the floor for every result): every UV of a chart the
 *    method calls Ok is finite (of every chart, without outcomes), every
 *    chart that isn't Ok has a reason, and the run stayed within its budget;
 *  - Tbd: never measured. */

#include <cstdint>
#include <span>

#include "gen/uv_cases/expect.h"
#include "gen/uv_cases/registry.h"
#include "litestl/math/vector.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::test::uvexpect {

namespace util = litestl::util;
namespace expect = uvcases::expect;

enum class Verdict : uint8_t { Pass, Fail, NotMeasured };
const char *verdict_name(Verdict v);

/** A status the run reported on a face (or a chart). */
struct Refusal {
  expect::Code code = expect::Code::None;
  uint32_t face = topo::NONE;  /* face row, or NONE */
  uint32_t chart = topo::NONE; /* chart, or NONE */
};

/** What a run reports beyond its UVs. -1: not reported. */
struct RunReport {
  util::Vector<Refusal> refusals;
  int32_t pieces = -1;        /* the case's chart's pieces after cuts and feedback */
  int32_t cuts = -1;          /* cuts and splits made */
  int32_t fallback_step = -1; /* the highest step of §4.6's chain any chart was accepted at */
  int32_t charts = -1;        /* charts after charting and cuts */
  int64_t nondelaunay = -1;   /* interior T(f) edges failing the 3-D test after the flip pass */
  int64_t cloned = -1;        /* faces the overlay cloned */
  bool within_budget = true;  /* every stage within its iteration and evaluation budgets */
};

/** What a packed run measured (W16): the quantities of the table's Pack
 * entries that the metrics can't see. -1: not measured. */
struct PackMeasure {
  int32_t pages = -1;
  int32_t padding_violations = -1;
  int32_t mixed_pages = -1;
  int32_t pinned_rescaled = -1;
  double waste = -1.0;
  double texel_quant = -1.0; /* texels */
};

/** What C6's edit procedure measured (W17, test_uv_expect_edit). -1: not
 * measured. */
struct EditMeasure {
  int64_t untouched_changed = -1;
  int64_t rerun_diff = -1;
};

/** What a probe run measured (W18, test_uv_probes): ProbeDiff's max
 * |u - u_ref| over corners in float ulps of D, the reference chart's UV
 * diameter (W18b; uv_probe_diff.h), after undoing the exact transform (and,
 * where the entry's UV rotation is free, the best 2-D rigid fit per chart).
 * -1: not measured. */
struct ProbeMeasure {
  double diff = -1.0;
};

/** A result to evaluate (see the header comment). */
struct EvalInput {
  const topo::ComplexBase *k = nullptr;
  const uv::ChartSet *cs = nullptr;
  std::span<const litestl::math::float2> uv; /* one per UV vertex */
  const uv::MethodOutput *out = nullptr;      /* the chart outcomes, if any */
  const RunReport *report = nullptr;
  const uvcases::CaseOut *case_out = nullptr; /* for kCaseNamed */
  std::span<const uint32_t> face_of;          /* polygon -> face row (UvBuildReport::face_of) */
  /* a packed layout (W16): its measures, and the overlap test runs between
   * charts too, so NotInjective adds the chart pairs that cross, touch or
   * contain one another */
  const PackMeasure *pack = nullptr;
  /* C6's edit procedure (W17): UntouchedChanged and RerunDiff */
  const EditMeasure *edit = nullptr;
  /* a probe against the entry's reference run (W18): ProbeDiff */
  const ProbeMeasure *probe = nullptr;
};

struct EntryResult {
  const expect::Expect *e = nullptr;
  Verdict verdict = Verdict::NotMeasured;
  double measured = 0.0, bound = 0.0;
  util::string msg; /* why it failed, or wasn't measured; for Exact, the worst chart */
};

struct EvalResult {
  util::Vector<EntryResult> entries; /* in the order given */
  bool survive = true;               /* the floor */
  util::string survive_msg;
  uint32_t pass = 0, fail = 0, not_measured = 0;

  bool ok() const
  {
    return fail == 0 && survive;
  }
  /** One line per failure (and for the floor), "" when ok. */
  util::string failures() const;
  /** One line per entry: verdict, claim, measured and bound, message. */
  util::string text() const;
};

/** Evaluates @p in against @p entries (see the header comment). */
void evaluate(const EvalInput &in, std::span<const expect::Expect *const> entries, EvalResult &out);

/** The table's entries for case run @p run whose families include one of
 * @p families and whose coordinate types include one of @p coords, in table
 * order. */
void entries_for(const uvcases::CaseRun &run, uint16_t families, util::Vector<const expect::Expect *> &out,
                 uint8_t coords = uvcases::kAllCoords);

/** Exact's measure of one chart (see the header comment). */
struct ExactChart {
  double max_logsigma = 0.0; /* over good triangles with a value */
  double bound = 0.0;        /* max(tol, 2^-21 U / h) */
  double u_max = 0.0;        /* U, normalized UV units */
  double h_min = 0.0;        /* h, world units; 0 without good triangles */
  uint32_t good = 0, thin = 0, near_degenerate = 0;
  uint32_t flipped = 0;   /* flipped triangles that aren't near-degenerate */
  uint32_t no_value = 0;  /* good triangles without a LogSigma value */
  bool pass = false;
};
/** Exact(@p tol) on chart @p c of @p cs at @p uv, from @p normalized (a
 * report measured with Normalization::Normalized) and the judge set's
 * classes @p cls. */
void exact_chart(const uv::ChartSet &cs, std::span<const litestl::math::float2> uv,
                 const uv::MetricsReport &normalized, const util::Vector<uv::TriClass> &cls, uint32_t c, double tol,
                 ExactChart &out);

/** What run_case ran, for a caller that checks more than the table. */
struct CaseKeep {
  uv::ChartSet cs;
  uv::MethodOutput mo;
  RunReport report;
  uv::MethodFlips flips;
  uint32_t charts = 0;
};

/** Runs method @p m on case run @p run in coordinate type @p coord, and
 * evaluates the entries of family @p family: the case is generated and
 * built (the frame for its type), the chart set made from the mesh's first
 * layout by uv::build_method_chart_set (the method's mode; a phase-3 stage's
 * exclusions and flip pass), the method run, and the result evaluated with
 * @p report, or if none is given and the method is a phase-3 stage, the
 * report derived from its output and the flip pass (report_from_output). @p keep, if given, gets
 * the output and report. False, with @p out empty, if the point doesn't
 * apply to @p coord or doesn't build. */
bool run_case(const uvcases::CaseRun &run, uvcases::Coord coord, const uv::Method &m, uint16_t family,
              EvalResult &out, const RunReport *report = nullptr, CaseKeep *keep = nullptr);

/** The RunReport of a phase-3 stage's output @p mo on @p cs: its per-chart
 * codes as refusals on the chart (NotDisk, PinsCoincide, PinsUnmet), the
 * chart count, whether every chart's solves stayed within their budgets,
 * and the flip pass's NonDelaunay and Cloned counts from @p flips. */
void report_from_output(const uv::ChartSet &cs, const uv::MethodOutput &mo, const uv::MethodFlips *flips,
                        RunReport &out);

} // namespace ubertopo::test::uvexpect
