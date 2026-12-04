#pragma once

/* The views of the UV debug renders (plan 2026-12-02-uv-generation §6.3, W4):
 * what uvlab (W6) calls to turn a chart set, its UVs and their metrics into
 * an RGBA8 image.
 *
 * Every view is a UV-space image of the chart set's judge triangles (T(f),
 * P3) at one stored float2 UV per UV vertex. The triangles fill through
 * rasterize() (raster.h) on a grid of supersample^2 samples per pixel, each
 * sample shaded by the last triangle covering it; the samples of a pixel are
 * averaged in integers; overlays are drawn on top with draw_line. A triangle
 * with an unset or faulty corner has no position and isn't drawn. Triangles
 * are drawn in judge order, except that in the Metric and Flags views those
 * flipped or zero in UV are drawn after the rest, so nothing hides them.
 *
 * The views:
 *  - Metric: a heat map of one Metric (§5.1) from TriMetrics::value, in the
 *    metric's fixed range (colormap.h). A flipped triangle is magenta; one
 *    zero or near-degenerate in UV is black (and, having no area, also
 *    outlined in black); a missing value is hatched grey. A legend strip of
 *    legend_height rows is added below: the colour bar, with an end marker
 *    filled in the end colour when some value was clamped at that end.
 *  - Charts: each chart in its chart_colour.
 *
 * A mirrored chart (ChartMetrics::mirrored: reversed as a whole) is not a
 * flip: its triangles are flipped only where they disagree with it, so it
 * isn't magenta in any view. The Charts and Flags views outline it instead
 * (the mirrored overlay).
 *  - Flags: each triangle by its most severe flag: flipped, zero or
 *    near-zero UV, degenerate in 3-D, non-finite, NoNorm, BadCorner, else
 *    valid (colormap.h).
 *  - Overlap: the number of triangles covering each sample: once, twice,
 *    three or more times. The fill rule covers a shared edge once, so any
 *    count above one is a real overlap (a fold, a flip or two charts).
 *  - Checker: a 3-D checkerboard (cubes of the world grid, from the UV
 *    vertices' world positions, interpolated barycentrically per sample) seen
 *    through the map: square where the map is isometric on an axis-aligned
 *    plane, stretched or sheared where it distorts. The surface pattern is
 *    the same for every method on a case, so differences between images are
 *    the maps'. Dark checks take the chart's colour, darkened; on a flipped
 *    triangle (TriMetrics' Flipped flag, or without metrics the same rule
 *    from mirrored_charts) they are magenta.
 *
 * Overlays (each optional), drawn in this order:
 *  - tiles: UDIM tile borders, at every integer u and v in the view;
 *  - boundaries: the chart boundary loops;
 *  - mirrored: the boundary loops of mirrored charts, in teal (Charts
 *    and Flags views; needs the metrics in Flags, and reads them in Charts
 *    if given, else mirrored_charts);
 *  - seams: both sides of every SeamEdge, coloured by |log2| length ratio
 *    (seam_colour), black if flagged; needs the metrics and the complex;
 *  - cuts: caller-given UV vertex pairs, dashed (the added cuts of W14);
 *  - degenerate: triangles zero or near-zero in UV, outlined in black
 *    (Metric and Flags views; needs the metrics);
 *  - overlaps: boundary segments with an overlap hit, and the boundaries of
 *    charts in a Contain pair, in red (needs the metrics);
 *  - pins: UV vertices with a hard (yellow) or soft (orange) pin, as squares.
 *
 * The view rectangle is given, or fitted around every set UV with a margin
 * and grown to the image's aspect (fit_rect). udim_rect() gives the
 * rectangle of a UDIM tile range, for the page atlas view.
 *
 * Determinism (P1): the fill and the per-sample shading run in parallel over
 * fixed bands; everything else runs serially in a fixed order. An image is
 * the same, byte for byte, for any thread count and on every platform. */

#include <array>
#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/debug/colormap.h"
#include "ubertopo/uv/debug/image.h"
#include "ubertopo/uv/debug/raster.h"
#include "ubertopo/uv/metrics/metrics.h"

namespace ubertopo::uv::debug {

enum class ViewKind : uint8_t {
  Metric,
  Charts,
  Flags,
  Overlap,
  Checker,
};
const char *view_kind_name(ViewKind v);

struct Overlays {
  bool tiles = false;
  bool boundaries = true;
  bool seams = false;
  bool cuts = true;
  bool degenerate = true;
  bool overlaps = true;
  bool pins = true;
  bool mirrored = true; /* drawn right after the boundaries */
};

/** An added cut, as a pair of UV vertices; drawn dashed. */
struct CutSegment {
  uint32_t a = 0, b = 0;
};

struct ViewOptions {
  ViewKind kind = ViewKind::Charts;
  Metric metric = Metric::Angle; /* Metric view */
  int width = 256, height = 256; /* the view, without the legend strip */
  int supersample = 2;           /* samples per pixel per axis: 1, 2 (4x) or 4 */
  bool fit = true;               /* fit_rect; otherwise rect */
  UvRect rect;
  double margin = 0.05; /* fit_rect's margin, as a fraction of the larger extent */
  int legend_height = 12; /* Metric view; 0: none */
  bool custom_range = false; /* Metric view: range instead of metric_range() */
  MetricRange range;
  double checker_cells = 16.0; /* Checker view: checks across the view's larger UV extent */
  Overlays overlays;
};

/** What a view reads. Only cs and uv are always needed. */
struct RenderInput {
  const ChartSet *cs = nullptr;
  std::span<const litestl::math::float2> uv; /* one per UV vertex */
  const MetricsReport *metrics = nullptr;    /* Metric and Flags views; seam, degenerate and overlap overlays */
  const topo::ComplexBase *complex = nullptr; /* the complex cs was built from: seam overlay */
  std::span<const CutSegment> cuts;
};

enum class RenderCode : uint8_t {
  Ok,
  NoChartSet, /* cs is null */
  BadUvCount, /* uv doesn't have one entry per UV vertex */
  NoMetrics,  /* the view needs metrics measured on this chart set, and has none */
  BadSize,    /* width or height outside [1, 4096], or supersample not 1, 2 or 4 */
  BadRect,    /* the given rectangle isn't valid() */
};
const char *render_code_name(RenderCode c);

/** Renders view @p opt of @p in into @p out (see the header comment). On
 * failure @p out is empty. */
RenderCode render(const RenderInput &in, const ViewOptions &opt, Image &out);

/** The box of every set UV of @p cs's judge triangles' corners, widened by
 * @p margin times its larger extent on each side and grown about its centre
 * to the aspect of @p width by @p height. A box of zero extent becomes one
 * UV unit wide; with no set UV it is [0, 1]^2. */
UvRect fit_rect(const ChartSet &cs, std::span<const litestl::math::float2> uv, int width, int height,
                double margin = 0.05);

/** The rectangle of UDIM tiles @p first to @p last (1001 = [0, 1]^2, tile
 * 1001 + 10 v + u covers [u, u + 1] x [v, v + 1]): the box of both tiles.
 * An invalid tile number gives tile 1001. */
UvRect udim_rect(uint32_t first, uint32_t last);

/** The UV vertices at the two ends of each side of seam @p s, as
 * measure_seams found them: {side 0 start, side 0 end, side 1 start, side 1
 * end}. @p corner_of maps coedge rows to corners of @p cs (seam_corner_map). */
std::array<uint32_t, 4> seam_ends(const topo::ComplexBase &k, const ChartSet &cs,
                                  std::span<const uint32_t> corner_of, const SeamEdge &s);

/** Coedge row to corner of @p cs, kNoTri where the coedge has none. */
void seam_corner_map(const topo::ComplexBase &k, const ChartSet &cs, litestl::util::Vector<uint32_t> &out);

} // namespace ubertopo::uv::debug
