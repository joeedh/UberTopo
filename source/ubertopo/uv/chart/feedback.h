#pragma once

/* Feedback (plan 2026-12-02-uv-generation §4.4 "Feedback", D7; W14, plan
 * docs/plans/2026-12-07-uv-w14-cuts-feedback.md): split a chart that the
 * requested method's layout put over the distortion bound, or that
 * overlaps or touches itself, in two by region growing from two far-apart
 * seeds in its worst area.
 *
 *  - Worst area W:
 *    - OverBound: the faces with a judge triangle whose normalized angle
 *      distortion is over the bound's angle_p95 or whose |log2 area| is over
 *      its area_p95. Pick as w the face with the judge triangle that has the
 *      largest max(angle / angle_p95, |area| / area_p95). If no triangle is
 *      over, W = {w};
 *    - Overlaps: the faces of the chart's boundary segments that cross or
 *      touch, found on this chart alone (find_overlaps with only its UVs
 *      set, so no other chart can truncate its hits). w is W's face of
 *      lowest rank. If there are none or the test was truncated, W is the
 *      whole chart.
 *  - Seeds: A = W's face farthest from w, B = W's face farthest from A; if
 *    A = B, B = the chart's face farthest from A. Distances: Dijkstra over
 *    the chart's faces across chart edges (cut.h's definition), weighted by
 *    the 3-D distance between face centroids.
 *  - Region growing: two-source Dijkstra from A and B on that graph; each
 *    face takes the nearer seed (ties to A).
 *  - Pinches: a region whose faces around a UV vertex form two or more
 *    fans would pinch there (its two fans' UV vertices meet: a touch). One
 *    pass over the chart's UV vertices moves each region's smaller fans
 *    there to the other region.
 *  - The split: the chart edges between the two regions.
 *
 * Ranks (ties) are by face persistent ID. The split's boundary is the
 * bisector of A and B, so it passes between them through W: through a
 * spike's apex, across a touching gap or slit, between a sphere's two
 * distorted caps. Not tuned per case. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/accept.h"

namespace ubertopo::uv {

struct SplitReport {
  uint32_t seed[2] = {topo::NONE, topo::NONE}; /* face rows */
  uint32_t worst = 0;   /* faces in W */
  uint32_t region[2] = {0, 0}; /* faces per region */
  uint32_t moved = 0;   /* faces moved to undo pinches */
  uint8_t fallback = 0; /* W was empty or the overlap test truncated: the chart's farthest pair */
  const char *fail = nullptr; /* why the chart couldn't be split; null on success */
};

/** The split of chart @p c of @p cs (see the header comment), the edge
 * rows appended to @p edges (ascending, unique). @p uv is one per UV
 * vertex of @p cs (only chart c's are read); @p metrics a Normalized
 * measure() of them, read for OverBound only (its tri values). @p why is
 * the verdict that sent it to feedback: OverBound or Overlaps. False, with @p rep.fail set and
 * nothing appended, if the chart can't be split (one face, or no second
 * seed). */
bool plan_split(const topo::ComplexBase &k, const LayoutView &view, std::span<const uint8_t> added,
                const ChartSet &cs, uint32_t c, std::span<const litestl::math::float2> uv,
                const MetricsReport *metrics, const AcceptOptions &bound, AcceptCode why,
                litestl::util::Vector<uint32_t> &edges, SplitReport &rep);

} // namespace ubertopo::uv
