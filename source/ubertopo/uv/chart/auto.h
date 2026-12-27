#pragma once

/* Automatic charting (plan 2026-12-02-uv-generation §4.4; W15, plan
 * docs/plans/2026-12-07-uv-w15-auto-charting.md): splits each chart of a
 * base chart set into charts that are nearly flat, by region growing.
 *
 *  - Per face: its vector area (the judge triangles' cross products / 2, on
 *    the chart set's positions), scalar area, unit normal (none if the
 *    vector area is zero), perimeter and centroid. Its dual edges are the
 *    base set's chart edges (cut.h), each with its 3-D length.
 *  - A chart keeps a proxy normal (its summed vector area, normalized), an
 *    area and a boundary length. The cost of adding face f, with l the length
 *    of f's edges shared with the chart, is
 *      (1 - n.N) / (1 - cos max_angle)                      (normal)
 *      + w_compact (1 - 4 pi A' / P'^2)                      (compactness)
 *      + w_boundary (P_f - 2 l) / P_f                        (new boundary)
 *    with A', P' the chart's area and boundary length after adding f. f may
 *    join only if n.N >= cos max_angle and the cost is at most max_cost. A
 *    face without a normal skips the normal test and term; so does a chart
 *    without a proxy (zero summed vector area). A seed joins its chart
 *    without a cost check.
 *  - Growth: one heap of (cost, face rank, chart). A popped face whose cost
 *    against its chart's current state changed is pushed again with the new
 *    cost (if still admissible); otherwise it joins and pushes its
 *    unassigned neighbours.
 *  - Seeds, per base chart (farthest-point): the first is the face farthest
 *    (dual Dijkstra over centroid distances) from the face of lowest rank;
 *    it grows until its heap empties; then, while faces are unassigned, the
 *    unassigned face farthest from every seed so far seeds a chart and grows
 *    alone.
 *  - Lloyd passes: each chart's new seed is its face farthest from the
 *    chart's boundary (faces touching another chart or the base chart's
 *    boundary; Dijkstra over the chart's own faces); a chart without a
 *    boundary face keeps its seed. All charts regrow at once from the new
 *    seeds, then leftovers get farthest-point seeds. A pass stops the
 *    passes if its seed set equals the previous one. The last partition is
 *    kept.
 *  - Charts are numbered base chart by base chart, then by their seed's
 *    rank. An auto seam is a base chart edge between two charts.
 *
 * What the rule guarantees: every face was within max_angle of its chart's
 * proxy when it joined (AutoChartReport::worst_join_dot); the proxy moves as
 * later faces join. Charts are edge-connected. This is the growth phase's
 * guarantee: the merge pass (chart/merge.h, W15b) that unwrap_auto runs
 * after it joins charts by their layouts, not their normals.
 *
 * Ranks are by face persistent ID (§4.4). Sequential and deterministic: sums
 * run in the order faces join, which the heap fixes. */

#include <cstdint>
#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::uv {

struct AutoChartOptions {
  double max_angle = defaults::kChartMaxAngle; /* radians, in (0, pi / 2]; outside it the default */
  double max_cost = defaults::kChartMaxCost;
  double w_compact = defaults::kChartCompactWeight;
  double w_boundary = defaults::kChartBoundaryWeight;
  int lloyd_passes = defaults::kChartLloydPasses;
};

/** The merge pass (chart/merge.h, W15b). */
struct MergeOptions {
  bool enabled = true;
  int attempts_per_chart = defaults::kChartMergeAttemptsPerChart;
  double work_per_row = defaults::kChartMergeWorkPerRow;
  double min_work = defaults::kChartMergeMinWork;
  /* the merged chart's own bound (normalized p95), on top of acceptance's */
  double angle_p95 = defaults::kChartMergeAngleP95;
  double area_p95 = defaults::kChartMergeAreaP95;
  /* two charts that each lie flat (kChartFlat) merge only if the union does */
  bool keep_flat = true;
};

struct MergeReport {
  uint32_t before = 0, after = 0; /* charts */
  uint32_t attempts = 0, merges = 0;
  uint32_t excluded = 0;       /* charts that took no part: pinned, or not a disk before merging */
  uint32_t rejected_build = 0; /* the union wasn't one chart */
  uint32_t rejected_class = 0; /* the union isn't a disk or a disk with holes */
  uint32_t rejected_fold = 0;  /* two coplanar charts whose union isn't coplanar */
  uint32_t rejected_status = 0; /* the method refused or failed it before acceptance */
  uint32_t rejected_accept[8] = {}; /* by AcceptCode */
  uint32_t rejected_merge_bound = 0; /* accepted, but over MergeOptions' bound */
  uint32_t rejected_stretch = 0; /* within the bound, but stretched, and both charts lie flat (keep_flat) */
  uint32_t flat_solved = 0;      /* starting charts solved to learn whether they lie flat */
  uint64_t faces_solved = 0, work = 0, budget = 0;
  uint8_t ran = 0;             /* the pass ran (enabled, and the method reads the seam chart set) */
  uint8_t out_of_attempts = 0, out_of_work = 0;
  uint32_t left_small = 0;     /* charts of at most 2 faces after the pass */
};

struct AutoChartReport {
  uint32_t base = 0;        /* charts of the base set */
  uint32_t charts = 0;      /* automatic charts */
  uint32_t seeds_first = 0; /* charts before the Lloyd passes */
  uint32_t passes = 0;      /* Lloyd passes that regrew (summed over base charts) */
  uint32_t edges = 0;       /* auto seams */
  double worst_join_dot = 1.0; /* the smallest n.N any face had against its chart's proxy when it joined */
  litestl::util::Vector<uint32_t> chart_of_face; /* per face row; NONE outside the base set */
  MergeReport merge; /* the merge pass, if unwrap_auto ran it; charts, edges and chart_of_face are after it */
};

/** Partitions each chart of @p base (see the header comment). @p seams gets
 * one byte per edge row of @p k (resized, zeroed): 1 on each auto seam.
 * @p view is the layout the base set was built from, its seam column
 * dropped if the base set ignored it (ChartOptions::ignore_layout_seams). */
void auto_chart(const topo::ComplexBase &k, const LayoutView &view, const ChartSet &base,
                const AutoChartOptions &opt, litestl::util::Vector<uint8_t> &seams, AutoChartReport &rep);

/** Whether every UV vertex of chart @p c of @p cs lies exactly on one plane:
 * a reference triangle (the first UV vertex a, the one farthest from it b,
 * the one maximizing |(b - a) x (x - a)|, in double) and C's exact orient3d
 * of it with every source position. With double coordinates also a chart that
 * is flat except for rounding (topo/flat_enough.h), so that turning a mesh
 * doesn't change its charts. False if the reference triangle is within
 * 2^-30 |b - a|^2 of degenerate (conservative). */
template <geom::CoordType C> bool chart_is_coplanar(const topo::Complex<C> &k, const ChartSet &cs, uint32_t c);

extern template bool chart_is_coplanar<double>(const topo::Complex<double> &, const ChartSet &, uint32_t);
extern template bool chart_is_coplanar<float>(const topo::Complex<float> &, const ChartSet &, uint32_t);
extern template bool chart_is_coplanar<geom::Lattice>(const topo::Complex<geom::Lattice> &, const ChartSet &,
                                                      uint32_t);

} // namespace ubertopo::uv
