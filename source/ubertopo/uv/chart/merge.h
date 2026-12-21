#pragma once

/* Chart merging (W15b, plan docs/plans/2026-12-07-uv-w15b-chart-merge.md):
 * after automatic charting (auto.h), neighbouring charts are merged when the
 * merged chart is one the pipeline (seam_pipeline.h) would accept at step 1
 * as it stands. unwrap_auto runs it once, between auto_chart and the
 * pipeline.
 *
 *  - A candidate is two charts of one base chart that share a base chart
 *    edge. It is built alone (the chart set over the union's faces, as round
 *    0 builds it, the shared edges no longer seams) and must be one chart,
 *    a disk or a disk with holes (so the pipeline's cuts leave it alone).
 *  - Two charts that are each exactly coplanar merge only if the union is
 *    coplanar too: a box's sides stay apart.
 *  - The union then gets the pipeline's flip pass and step 1's method:
 *    PlaneMethod if it is coplanar, else ChainOptions::requested (null: the
 *    registry's ABF++), judged by its acceptance with the default bound (a
 *    stub without a ChartReport by stub_accept), through run_chain_step.
 *    Accepted iff the chart is Ok with AcceptCode::Ok and its normalized
 *    angle and area p95 are within MergeOptions' own, stricter bound
 *    (kChartMergeAngleP95, kChartMergeAreaP95). A rejected merge
 *    leaves both charts as they were.
 *  - Two charts that each lie flat without stretch merge only if the union
 *    does (MergeOptions::keep_flat, kChartFlat; plan
 *    2026-12-21-uv-merge-unstretched). A coplanar chart lies flat. Another
 *    does if its solve is accepted and no triangle's angle or area
 *    distortion is over kChartFlat, near-degenerate triangles left out (the
 *    solve gives them almost no weight). A merged chart's answer comes from
 *    its union's solve. The starting charts are solved together, the first
 *    time a stretched union passes every other check.
 *  - Charts with a pinned UV vertex, and charts that are already not a disk
 *    or a disk with holes, take no part.
 *  - Order: a heap of charts by (faces, id); the smallest is popped and its
 *    neighbours tried by shared boundary length (3-D, summed in ascending
 *    edge row) descending, then by id; the first accepted merge is applied
 *    (the merged chart keeps the lower id and is pushed again); a chart with
 *    no accepted merge isn't pushed again, though a neighbour can still
 *    absorb it. A rejected pair isn't tried again until one of its charts
 *    changes. Ids are auto_chart's, so ties follow its order (persistent ID
 *    on a freshly built complex). Sequential and deterministic.
 *  - Budgets (MergeOptions): attempts (attempts_per_chart times the starting
 *    chart count, one cap for the whole pass), and work: R per
 *    attempt (R the face, edge and coedge capacities summed: the builds size
 *    arrays by capacity) plus the union's faces when it is solved, at most
 *    max(work_per_row R, min_work). Both are checked before an attempt.
 *    The starting charts' solve costs R plus their faces. If that would pass
 *    the budget, the pass stops and the union isn't accepted.
 *
 * Feedback can't undo a merge in a loop: the pass runs once, before the
 * pipeline, which never calls it; and a merged chart was accepted under the
 * pipeline's own build, flip pass, method and acceptance, so the pipeline
 * accepts it at step 1. */

#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/auto.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/chain.h"

namespace ubertopo::uv {

/** Merges the automatic charts of @p rep (auto_chart's report over @p base,
 * whose seams are @p seams) as the header comment says, updating @p seams
 * (merged boundaries cleared) and @p rep (charts, edges, chart_of_face
 * renumbered in order of the surviving ids, merge). @p co is the options
 * @p base was built with (Seams, exclude_near_degenerate,
 * ignore_layout_seams), @p faces its scope, @p view the layout view auto_chart
 * read. Only chain.requested and chain.stub_accept are read from @p chain. */
template <geom::CoordType C>
void merge_charts(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                  const LayoutView &view, const ChartOptions &co, const ChartSet &base,
                  std::span<const uint32_t> faces, const ChainOptions &chain, const MergeOptions &opt,
                  litestl::util::Vector<uint8_t> &seams, AutoChartReport &rep);

#define UT_MERGE_EXTERN(C)                                                                                         \
  extern template void merge_charts<C>(const topo::Complex<C> &, std::string_view, const topo::TessCache<C> &,     \
                                       const LayoutView &, const ChartOptions &, const ChartSet &,                \
                                       std::span<const uint32_t>, const ChainOptions &, const MergeOptions &,     \
                                       litestl::util::Vector<uint8_t> &, AutoChartReport &);
UT_MERGE_EXTERN(double)
UT_MERGE_EXTERN(float)
UT_MERGE_EXTERN(geom::Lattice)
#undef UT_MERGE_EXTERN

} // namespace ubertopo::uv
