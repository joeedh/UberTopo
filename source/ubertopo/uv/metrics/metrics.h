#pragma once

/* Quality metrics of a UV layout (plan 2026-12-02-uv-generation §5, W3).
 *
 * measure() judges a ChartSet's judge triangles (T(f), P3) at one stored
 * float2 UV per UV vertex (P2), in double:
 *  - per triangle (TriMetrics, indexed like ChartSet::judge): the raw
 *    singular values, areas, flags, the per-corner angle error, and one value
 *    column per Metric in the chart's normalization, with a mask of the
 *    values that exist. A renderer colours by any metric from value[m] and
 *    valid; what can't be computed has no value (it is 0 and its bit is
 *    clear) and is drawn from the flags, never as NaN.
 *  - per chart and per layout (ChartMetrics, LayoutMetrics): area-weighted
 *    mean, percentiles (p50, p95, p99), max and the area fraction above set
 *    thresholds for every metric, weighted by 3-D area; counts of each flag;
 *    Sander's global L2 stretch; texel density; the pin residual; boundary
 *    crossings and touches (overlap.h) and whether the chart is injective;
 *  - per seam edge (SeamEdge): log2 of the ratio of its two sides' UV
 *    lengths.
 *
 * Orientation (owner decision 2026-12-03): a chart is mirrored when its UV
 * orientation is reversed as a whole, which is usually deliberate. The rule
 * (mirrored_rule): S, the sum of the signed A_uv of the chart's judge
 * triangles with set UVs, is below -kMirrorMargin times A, the sum of their
 * |A_uv|. Both are fixed-chunk sums in triangle order, so the answer is the
 * same for any thread count. S is the area the chart's boundary winds
 * (interior edges cancel), so a few folds don't change its sign: a chart is
 * mirrored only when more of its UV area runs reversed than forward, not
 * when some of its triangles are. The margin only absorbs rounding: a chart
 * with |S| within it (folded about half over itself), or with A = 0, isn't
 * mirrored, and its reversed triangles count as flipped. A triangle is
 * Flipped when its orientation disagrees with its chart's: A_uv < 0 in a
 * chart that isn't mirrored, A_uv > 0 in one that is; ZeroUv stays its own
 * flag. In a mirrored chart the metric values take
 * sigma2 with the chart's sign (-sigma2), so Arap doesn't charge the
 * reflection; TriMetrics::sigma2 and area_uv stay raw. A mirrored chart with
 * no flipped triangle can be injective.
 *
 * Normalization (§5.1): each chart's UVs are scaled by
 * sqrt(A_3d / sum |A_uv|) (absolute areas, so flips don't cancel), unless
 * Raw is asked for, or by default when two or more of the chart's UV
 * vertices are pinned (the pins fix its scale). A chart whose sum |A_uv| or
 * A_3d is zero (K7) has no normalized values, only flags (NoNorm).
 *
 * Values that can't be computed are flags, left out of the aggregates and
 * counted (§5.1):
 *  - a triangle with a corner unset or a fault, or a 3-D frame of zero area,
 *    or whose J overflows, has no values;
 *  - a triangle that is zero in UV has no value for the metrics that divide
 *    by sigma2 or take its log (kMetricsNeedSigma2);
 *  - a value that overflows is left out and the triangle flagged NonFinite.
 *
 * Determinism (P1): per-triangle values use IEEE arithmetic, exact scaling
 * and detmath only. Sums are taken over fixed chunks of 4096 items in a fixed
 * order (parallel_reduce): a chart's triangles in order, and for the
 * aggregates the values sorted by (value, triangle). Charts run in parallel
 * over fixed chunks, each writing its own record. Every output is the same,
 * bit for bit, for any thread count. There is no Relaxed mode here: the fixed
 * chunks cost nothing measurable, so the metrics are always Strict. */

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/metrics/overlap.h"
#include "ubertopo/uv/metrics/tri_metrics.h"

namespace ubertopo::uv {

enum class Normalization : uint8_t {
  Default,    /* Normalized, except for charts with two or more pinned UV vertices (Raw) */
  Raw,        /* as solved: world units to UV units */
  Normalized, /* each chart scaled by sqrt(A_3d / sum |A_uv|) */
};

inline constexpr int kThresholds = 3;
using Thresholds = std::array<std::array<double, kThresholds>, kMetricCount>;

/** Thresholds for "the area fraction above", per metric. Provisional: phase 2
 * sets them (§8.3). Area is compared by magnitude, like its aggregates. */
Thresholds default_thresholds();

struct MetricOptions {
  Normalization norm = Normalization::Default;
  /* NearZeroUv: |A_uv| <= near_zero_rel times the chart's mean |A_uv| (§5.1) */
  double near_zero_rel = 0x1p-40;
  Thresholds thresholds = default_thresholds();
  bool overlaps = true; /* run find_overlaps; without it no chart is called injective */
  OverlapOptions overlap;
};

/** One metric over a set of triangles, weighted by 3-D area. Percentiles are
 * the smallest value whose cumulative weight reaches the fraction. Area is
 * aggregated as |log2 sigma1 sigma2|. All 0 when no triangle has a value. */
struct MetricStats {
  double mean = 0.0, p50 = 0.0, p95 = 0.0, p99 = 0.0, max = 0.0;
  double weight = 0.0;                        /* sum of A_3d over the triangles with a value */
  double above[kThresholds] = {0.0, 0.0, 0.0}; /* weight fraction with value > thresholds[i] */
  uint32_t count = 0;                         /* triangles with a value */
  uint32_t missing = 0;                       /* triangles without one */
};
static_assert(sizeof(MetricStats) == 80);

/** Flag counts and areas over a set of triangles. */
struct TriCounts {
  double area3d = 0.0;         /* sum of A_3d, world units^2 */
  double area_uv = 0.0;        /* sum of |A_uv|, raw UV units^2, over triangles with set UVs */
  double flipped_area3d = 0.0; /* sum of A_3d over flipped triangles */
  uint32_t tris = 0;
  uint32_t flipped = 0, zero_uv = 0, near_zero_uv = 0;
  uint32_t unset = 0, fault = 0, degenerate3d = 0, nonfinite = 0, bad_corner = 0, no_norm = 0;
};
static_assert(sizeof(TriCounts) == 64);

struct ChartMetrics {
  MetricStats stat[kMetricCount];
  TriCounts counts;
  double norm_scale = 1.0;    /* the UV scale the values carry: 1 for Raw */
  double stretch_l2 = 0.0;    /* sqrt(sum A_3d L2^2 / sum A_3d), Sander's global L2 */
  double texel_density = 0.0; /* sqrt(sum |A_uv| / A_3d): UV units per world unit, raw; 0 if undefined */
  double pin_residual = 0.0;  /* max |u - target| over pinned UV vertices with set UVs */
  uint32_t pins = 0;          /* pinned UV vertices (Hard or Soft) */
  uint32_t pins_unset = 0;    /* of those, the ones whose UV isn't set */
  uint32_t self_cross = 0;    /* boundary segment pairs of this chart that cross */
  uint32_t self_touch = 0;    /* ... that touch */
  uint8_t normalized = 0;     /* the values are normalized (norm_scale applied) */
  uint8_t injective = 0;      /* no flips, nothing zero or unset in UV, no crossing or touching boundary */
  uint8_t mirrored = 0;       /* the chart's UV orientation is reversed as a whole (mirrored_rule) */
  uint8_t pad[5] = {0, 0, 0, 0, 0};
  double area_uv_signed = 0.0; /* sum of signed A_uv over triangles with set UVs, raw UV units^2 */
};
static_assert(sizeof(ChartMetrics) == 80 * kMetricCount + 64 + 32 + 16 + 8 + 8);

struct LayoutMetrics {
  MetricStats stat[kMetricCount];
  TriCounts counts;
  double stretch_l2 = 0.0;         /* over every triangle, in their charts' normalizations */
  double texel_density_mean = 0.0; /* over charts with a density, weighted by A_3d */
  double texel_density_cv = 0.0;   /* its coefficient of variation */
  double pin_residual = 0.0;
  double seam_mean = 0.0, seam_max = 0.0; /* |log2 ratio| over seams with a value */
  uint32_t charts = 0, charts_injective = 0;
  uint32_t pins = 0, pins_unset = 0;
  uint32_t seams = 0, seams_flagged = 0;
  uint32_t self_cross = 0, self_touch = 0;      /* summed over charts */
  uint32_t pairs_cross = 0, pairs_touch = 0, pairs_contain = 0; /* chart pairs with each kind */
  uint32_t skipped_segments = 0;
  uint32_t segment_hits = 0;      /* boundary segment pairs that cross or touch */
  uint32_t overlap_truncated = 0; /* OverlapReport::truncated_chunks: if set, the overlap counts are lower bounds */
  uint32_t charts_mirrored = 0;   /* charts reversed as a whole: not counted as flips */
  uint32_t pad = 0;
};
static_assert(sizeof(LayoutMetrics) == 80 * kMetricCount + 64 + 48 + 64);

/** The per-triangle record, struct-of-arrays, indexed like ChartSet::judge. */
struct TriMetrics {
  litestl::util::Vector<double> area3d;  /* world units^2 */
  litestl::util::Vector<double> area_uv; /* signed, raw UV units^2 */
  litestl::util::Vector<double> sigma1;  /* raw */
  litestl::util::Vector<double> sigma2;  /* raw, signed */
  litestl::util::Vector<std::array<double, 3>> corner_err; /* |theta_uv - theta_3d| per corner, radians */
  litestl::util::Vector<uint16_t> flags; /* tri_flag */
  litestl::util::Vector<uint16_t> valid; /* bit m: value[m] holds metric m */
  std::array<litestl::util::Vector<double>, kMetricCount> value; /* in the chart's normalization */

  uint32_t size() const
  {
    return uint32_t(flags.size());
  }
  bool has(Metric m, uint32_t t) const
  {
    return (valid[int(t)] >> int(m)) & 1u;
  }
  double get(Metric m, uint32_t t) const
  {
    return value[size_t(m)][int(t)];
  }
};

namespace seam_flag {
enum : uint32_t {
  ZeroLength = 1 << 0, /* a side has zero UV length */
  NotSet = 1 << 1,     /* an end of a side has no set UV */
};
}

/** An edge with exactly two coedges, both on faces in the chart set, whose
 * two sides map to different UV vertices at either end: a seam (or an island
 * border) with two sides. */
struct SeamEdge {
  double len[2] = {0.0, 0.0}; /* UV length of each side */
  double log2_ratio = 0.0;    /* |log2(len[0] / len[1])|; 0 when flagged */
  uint32_t edge = 0;
  uint32_t coedge[2] = {0, 0}; /* the sides, in radial order from edge_coedge */
  uint32_t chart[2] = {0, 0};
  uint32_t flags = 0; /* seam_flag */
};
static_assert(sizeof(SeamEdge) == 48);

struct MetricsReport {
  TriMetrics tri;
  litestl::util::Vector<ChartMetrics> chart;
  LayoutMetrics layout;
  litestl::util::Vector<SeamEdge> seams; /* ascending edge row */
  OverlapReport overlap;

  /** Every array and record equal, byte for byte. */
  bool same_as(const MetricsReport &o) const;
};

/** The margin of the mirrored rule: |S| up to this fraction of A is
 * rounding, not orientation. */
inline constexpr double kMirrorMargin = 0x1p-20;

/** Whether a chart whose triangles' signed UV areas sum to @p signed_sum,
 * and whose |A_uv| sum to @p abs_sum, is mirrored (see the header comment):
 * signed_sum < -kMirrorMargin * abs_sum. */
inline bool mirrored_rule(double signed_sum, double abs_sum)
{
  return signed_sum < -kMirrorMargin * abs_sum;
}

/** Whether each chart of @p cs is mirrored at UVs @p uv, one per UV vertex:
 * the sums and rule measure() uses, so the two agree bit for bit. @p out
 * gets one byte per chart; it is empty if uv has the wrong size. For the
 * views that draw without a MetricsReport. */
void mirrored_charts(const ChartSet &cs, std::span<const litestl::math::float2> uv,
                     litestl::util::Vector<uint8_t> &out);

enum class MeasureCode : uint8_t {
  Ok,
  BadUvCount, /* uv doesn't have one entry per UV vertex: nothing measured */
};

/** Measures @p cs at UVs @p uv, one per UV vertex (see the header comment).
 * @p k is the complex @p cs was built from, unchanged since; it is read only
 * for the seams' coedges. */
MeasureCode measure(const topo::ComplexBase &k, const ChartSet &cs, std::span<const litestl::math::float2> uv,
                    const MetricOptions &opt, MetricsReport &out);

/** What gather_uvs found. */
struct UvGather {
  uint32_t unset = 0;    /* UV vertices read as unset */
  uint32_t fault = 0;    /* UV vertices read as a fault */
  uint32_t mismatch = 0; /* UV vertices whose coedges don't all hold the same UV */
};

/** The stored UV of each UV vertex of @p cs, from layout @p layout of @p k:
 * its first coedge's (in corner order), bit for bit. A UV vertex whose
 * coedges disagree (as floats, -0 = +0; unset or faulty values by their
 * bits) is counted as a mismatch: the solver writes one UV per UV vertex, so
 * that only happens on input UVs that don't follow the chart's seams. False,
 * with @p out empty, if the layout doesn't exist. */
bool gather_uvs(const topo::ComplexBase &k, std::string_view layout, const ChartSet &cs,
                litestl::util::Vector<litestl::math::float2> &out, UvGather *report = nullptr);

/** A chart compared with a reference (§5.2): the UVs aligned to the
 * reference by a least-squares similarity (rotation, uniform scale and
 * translation, no reflection), and the RMS residual relative to the
 * reference's diameter (its box diagonal). Informational. */
struct RefCompare {
  double rms_rel = 0.0; /* RMS residual / reference diameter */
  double scale = 0.0;   /* the similarity's scale */
  uint32_t verts = 0;   /* UV vertices compared */
  uint32_t ok = 0;      /* 0: a UV or reference value isn't set, or either is a single point */
};
static_assert(sizeof(RefCompare) == 24);

/** Compares each chart of @p cs at UVs @p uv with reference UVs @p ref, both
 * one per UV vertex (for input or oracle UVs, gather_uvs from their layout;
 * its mismatch count says whether the reference has one island per chart).
 * @p out gets one entry per chart. */
void compare_to_reference(const ChartSet &cs, std::span<const litestl::math::float2> uv,
                          std::span<const litestl::math::float2> ref, litestl::util::Vector<RefCompare> &out);

} // namespace ubertopo::uv
