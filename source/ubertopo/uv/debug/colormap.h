#pragma once

/* Colour maps and reserved colours of the UV debug renders (plan
 * 2026-12-02-uv-generation §6.2, W4).
 *
 *  - Sequential: viridis, for metrics that grow from zero. The table is
 *    matplotlib's 256-entry viridis (CC0; _cm_listed.py), each channel
 *    rounded to floor(255 x + 0.5).
 *  - Diverging: Moreland's cool-warm, for log area. The table is matplotlib's
 *    "coolwarm" (Moreland's 33 control points) at 256 entries, linearly
 *    interpolated as LinearSegmentedColormap does, and rounded the same way.
 *  - A value maps to entry floor(255 t + 0.5), t = (v - lo) / (hi - lo)
 *    clamped to [0, 1], in IEEE double: the same on every platform.
 *  - Each metric has a fixed range (metric_range), shared by every run so that
 *    images compare across methods and versions. Values outside it are
 *    clamped, and the legend strip marks the end that clamped. A value
 *    beyond an end by at most kClampMarkerTol of the range's width takes the
 *    end's colour but doesn't count as clamped: MIPS and stretch sit at their
 *    lower ends on exact maps, and rounding just below must not light the
 *    marker (plan §15 item 18, W8b).
 *  - Reserved colours (§6.2): flipped is magenta, zero or near-degenerate in
 *    UV is black, overlap is a red outline. A mirrored chart (reversed as a
 *    whole, not a flip; metrics.h) gets a solid teal outline, which nothing
 *    else uses (dashes would read as a cut). A value that is missing (its
 *    TriMetrics::valid bit is clear) is drawn as grey diagonal hatching,
 *    which no colour map contains. A triangle with an unset or faulty corner has no
 *    position and isn't drawn; the report lists it. */

#include <cstdint>

#include "ubertopo/uv/debug/image.h"
#include "ubertopo/uv/metrics/tri_metrics.h"

namespace ubertopo::uv::debug {

namespace colour {
inline constexpr Rgba kBackground{255, 255, 255, 255};
inline constexpr Rgba kFlipped{255, 0, 255, 255};
inline constexpr Rgba kZeroUv{0, 0, 0, 255};
inline constexpr Rgba kMissingLight{176, 176, 176, 255}; /* missing value: hatching */
inline constexpr Rgba kMissingDark{112, 112, 112, 255};
inline constexpr Rgba kOverlap{230, 0, 0, 255};
inline constexpr Rgba kBoundary{40, 40, 40, 255};
inline constexpr Rgba kTile{150, 150, 150, 255};
inline constexpr Rgba kCut{0, 110, 255, 255};
inline constexpr Rgba kPinHard{255, 215, 0, 255};
inline constexpr Rgba kPinSoft{255, 128, 0, 255};
inline constexpr Rgba kPinBorder{0, 0, 0, 255};
inline constexpr Rgba kSeamFlagged{0, 0, 0, 255}; /* a seam side of zero length, or not set */
inline constexpr Rgba kMirrored{0, 160, 160, 255}; /* a mirrored chart's boundary, solid */
inline constexpr int kMirroredDash = 0; /* solid: dashes read as a cut */
/* Flags view, most severe first; flipped and zero UV use the colours above */
inline constexpr Rgba kDegenerate3d{255, 140, 0, 255};
inline constexpr Rgba kNonFinite{0, 200, 255, 255};
inline constexpr Rgba kNoNorm{60, 90, 255, 255};
inline constexpr Rgba kBadCorner{255, 230, 0, 255};
inline constexpr Rgba kValid{190, 215, 190, 255};
/* Overlap view: cells covered once, twice, three or more times */
inline constexpr Rgba kCover1{200, 210, 225, 255};
inline constexpr Rgba kCover2{255, 165, 0, 255};
inline constexpr Rgba kCover3{230, 0, 0, 255};
/* Checker view */
inline constexpr Rgba kCheckLight{240, 240, 240, 255};
} // namespace colour

/** Entry @p i (0..255) of the sequential map. */
Rgba viridis(int i);
/** Entry @p i (0..255) of the diverging map. */
Rgba coolwarm(int i);

/** A metric's fixed colour range. */
struct MetricRange {
  double lo = 0.0, hi = 1.0;
  bool diverging = false; /* coolwarm, else viridis */
};

/** The fixed range of each metric (provisional until phase 2, like
 * default_thresholds()):
 *  Angle [0, 2], Mips [2, 6], AngleError [0, 0.5] rad, Area [-2, 2]
 *  (diverging), LogSigma [0, 2], StretchL2 [1, 4], StretchLinf [1, 8],
 *  Arap [0, 1], SymDirichlet [4, 12]. */
MetricRange metric_range(Metric m);

/** How far beyond a range end, relative to the range's width, a value may
 * be without counting as clamped (see the header comment). */
inline constexpr double kClampMarkerTol = 0x1p-20;

/** The table entry of @p v in @p r (see the header comment); @p clamped gets
 * -1 if v < lo - tol, +1 if v > hi + tol, else 0, with tol =
 * kClampMarkerTol * (hi - lo). */
int map_index(const MetricRange &r, double v, int *clamped = nullptr);

/** The colour of @p v in @p r. */
Rgba map_colour(const MetricRange &r, double v, int *clamped = nullptr);

/** A chart's colour: one of 12 light, distinct colours, by chart id, none
 * of them reserved. */
Rgba chart_colour(uint32_t chart);

/** A seam's colour by its |log2| length ratio: green at 0 through yellow to
 * orange-red at 1 and above (factor 2). */
Rgba seam_colour(double log2_ratio);

/** @p c scaled by @p num / 256, per channel, rounded down. */
Rgba shade(Rgba c, uint32_t num);

} // namespace ubertopo::uv::debug
