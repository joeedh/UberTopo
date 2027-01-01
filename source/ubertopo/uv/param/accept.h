#pragma once

/* Acceptance (plan 2026-12-02-uv-generation §4.6, W10b): whether a single
 * stage's layout of a chart is accepted, and the driver the single stages
 * share (run_single_stage).
 *
 * A solved chart is checked, on the stored float2 UVs, in this order; the
 * first failure is its verdict (AcceptCode):
 *  1. NotFinite: every UV of the chart is finite;
 *  2. NotConverged: the solves converged, or ran out of their iteration
 *     budget while still decreasing (ChartReport::converged). A stage may set
 *     ChartReport::not_converged_reason, and the chart then reports that reason;
 *  3. Flipped: no judge triangle (T(f), P3) that isn't near-degenerate is
 *     flipped or of zero area against the chart's orientation, by exact
 *     orient2d on the stored values. The orientation is the stage's: +1, or
 *     -1 for a chart it solved mirrored. Near-degenerate triangles that flip
 *     are counted apart and don't reject (§4.6);
 *  4. ZeroArea: the chart's UV area (sum |A_uv|) isn't zero;
 *  5. Overlaps: its boundary doesn't cross or touch itself (overlap.h, within
 *     the chart). An overlap test that hit its cap counts as overlapping,
 *     never as a pass;
 *  6. OverBound, if AcceptOptions::bound: the chart's area-weighted p95 of
 *     the angle distortion is at most angle_p95 and of |log2 sigma1 sigma2|
 *     at most area_p95, measured normalized (defaults.h: 2.0 and 2.5).
 * 3 to 6 read one measure() of the layout (Normalized, overlaps within
 * charts only, as before packing). */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/function.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/defaults.h"
#include "ubertopo/uv/param/method.h"

namespace ubertopo::uv {

struct AcceptOptions {
  bool bound = true; /* the distortion bound (§4.6: on by default in unwrap) */
  double angle_p95 = defaults::kBoundAngleP95;
  double area_p95 = defaults::kBoundAreaP95;
};

/** Triangles of chart @p c's judge set that are flipped or zero against
 * @p orientation (+1 or -1), by exact orient2d on @p uv (one per UV vertex
 * of the chart set): @p flipped counts those that aren't near-degenerate
 * (@p judge_cls), @p near_degenerate the others. Triangles with a UV that
 * isn't finite aren't counted. */
void count_flips(const ChartSet &cs, uint32_t c, std::span<const litestl::math::float2> uv,
                 std::span<const TriClass> judge_cls, int orientation, uint32_t &flipped, uint32_t &near_degenerate);

/** Runs acceptance (see the header comment) on every chart of @p out whose
 * report says it was solved, and fails the rejected ones with the verdict as
 * their reason. @p out.uv and @p out.report must be filled. */
void accept_charts(const topo::ComplexBase &k, const ChartSet &cs, std::span<const TriClass> judge_cls,
                   const AcceptOptions &opt, MethodOutput &out);

/** One chart's solve for run_single_stage: fills the chart's UVs (in its
 * order, world units) and its report, or returns false with a reason. */
using ChartSolveFn = litestl::util::function_ref<bool(uint32_t c, litestl::util::Vector<litestl::math::double2> &uv,
                                                     ChartReport &rep, const char *&reason)>;

/** The single stages' driver: sizes out.report; refuses charts that aren't
 * disks or disks with holes (NotDisk); solves the others with @p solve, in
 * parallel over fixed chunks of charts, storing each UV as float2; fails a
 * chart whose solve fails; then runs accept_charts. Deterministic: each
 * chart writes only its own UVs and report. */
void run_single_stage(const MethodInput &in, MethodOutput &out, std::span<const TriClass> judge_cls,
                      const AcceptOptions &opt, ChartSolveFn solve);

} // namespace ubertopo::uv
