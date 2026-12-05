#pragma once

/* Boundary self-intersection and overlap between charts (plan
 * 2026-12-02-uv-generation §5.2, W3).
 *
 * The segments are the ChartSet's boundary loop edges: segment i runs from
 * loop_uv[i] to the next UV vertex of its loop (the last one back to the
 * loop's first), so a segment id is an index into loop_uv. Each is tested on
 * the stored float2 UVs (converted to double, exactly) with litestl's exact
 * orient2d, against the segments of its own chart and, with between_charts,
 * of every other chart. A segment with an endpoint whose UV isn't set is left
 * out and counted.
 *
 * What counts:
 *  - Cross: the two segments' interiors cross at one point (each one's
 *    endpoints strictly on opposite sides of the other's line).
 *  - Touch: the segments meet in any other way: an endpoint on the other
 *    segment, two endpoints at the same UV, or a collinear overlap. Two
 *    segments that share a UV vertex (neighbours in a loop) don't touch there;
 *    they touch only if they fold back over each other (collinear, the other
 *    ends on the same side). Two UV vertices at the same UV do touch: a
 *    boundary that meets itself, or another chart's, at a point is not
 *    injective there, and a packer must keep charts apart anyway.
 *  - Contain (between charts only): two charts whose boundaries neither cross
 *    nor touch, where a UV vertex of one lies inside the other's boundary
 *    loops (even-odd rule, exact). Boundary tests alone miss a chart lying
 *    wholly inside another.
 *
 * A chart with no flips, no triangles zero in UV and no crossing or touching
 * boundary segments is injective (§5.2); the metrics combine these.
 *
 * Candidate pairs come from a uniform grid over the segments' boxes; a pair is
 * tested once, in the first cell the two boxes share, so each is found
 * exactly once. The cells run in fixed chunks in parallel, and the hits are
 * sorted at the end: the report doesn't depend on the thread count. A chunk
 * stops at OverlapOptions::max_hits_per_chunk hits (see there). */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"

namespace ubertopo::uv {

namespace overlap_kind {
enum : uint8_t {
  Cross = 1 << 0,
  Touch = 1 << 1,
  Contain = 1 << 2,
};
}

struct OverlapOptions {
  /* test charts against each other too (UVs after packing, or stored input
   * UVs); off for charts still in their solved frames, which all sit at the
   * origin */
  bool between_charts = true;
  /* At most this many hits are recorded per chunk of grid cells. Stacked
   * charts (a layout that maps thousands of faces to one square, as some
   * real meshes do) make every pair of their segments touch, and the hits
   * grow quadratically. A chunk that reaches the cap stops testing; the
   * report counts it in truncated_chunks, its hits are then a subset (so
   * every count is a lower bound), and containment isn't tested. The cap is
   * per chunk so the report still doesn't depend on the thread count. */
  uint32_t max_hits_per_chunk = 8192;
};

/** Two boundary segments that meet; a < b (indices into loop_uv). */
struct SegmentHit {
  uint32_t a = 0, b = 0;
  uint32_t kind = 0; /* overlap_kind::Cross or Touch */
};

/** Two charts that overlap; a < b. kind: any of overlap_kind's bits. */
struct ChartOverlap {
  uint32_t a = 0, b = 0;
  uint32_t kind = 0;
};

struct OverlapReport {
  litestl::util::Vector<SegmentHit> hits;          /* ascending (a, b) */
  litestl::util::Vector<uint8_t> seg_flags;        /* per segment: the kinds of its hits */
  litestl::util::Vector<ChartOverlap> chart_pairs; /* ascending (a, b); between_charts only */
  litestl::util::Vector<uint32_t> self_cross;      /* per chart: crossing hits within it */
  litestl::util::Vector<uint32_t> self_touch;      /* per chart: touching hits within it */
  uint32_t skipped_segments = 0;                   /* an endpoint's UV isn't set */
  uint32_t truncated_chunks = 0; /* chunks that reached max_hits_per_chunk */

  /** Every array equal, byte for byte. */
  bool same_as(const OverlapReport &o) const;
};

/** Tests the boundary segments of @p cs at UVs @p uv (one per UV vertex). */
void find_overlaps(const ChartSet &cs, std::span<const litestl::math::float2> uv, const OverlapOptions &opt,
                   OverlapReport &out);

/** Chart @p c's boundary tested against itself alone: find_overlaps with
 * between_charts off, for a layout that isn't stored with the others' (Tutte+SD
 * tests its LSCM start with it). @p uv holds only the chart's UVs: uv[i] is
 * UV vertex uv_begin + i. The pairs, their classification and the cap per
 * chunk of grid cells are find_overlaps'. The grid covers only this chart's
 * segments, so whether the cap is reached can differ from a test of the
 * whole chart set. */
struct ChartSelfOverlap {
  uint32_t cross = 0, touch = 0;
  uint32_t skipped_segments = 0; /* an endpoint's UV isn't set */
  uint32_t truncated_chunks = 0;

  /** The boundary crosses or touches itself, or the test was truncated
   * (which counts as overlapping, as in acceptance). */
  bool overlaps() const
  {
    return cross || touch || truncated_chunks;
  }
};
void find_chart_overlaps(const ChartSet &cs, uint32_t c, std::span<const litestl::math::float2> uv,
                         const OverlapOptions &opt, ChartSelfOverlap &out);

/** Even-odd point-in-chart test against chart @p c's boundary loops, exact.
 * 1 inside, 0 outside, -1 on a loop. Loop segments with an unset endpoint are
 * skipped. */
int point_in_chart(const ChartSet &cs, std::span<const litestl::math::float2> uv, uint32_t c,
                   const litestl::math::float2 &p);

} // namespace ubertopo::uv
