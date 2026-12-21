#pragma once

/* Packing (plan 2026-12-02-uv-generation §4.7, D6; W16,
 * docs/plans/2026-12-08-uv-w16-packing.md): places a chart set's charts on
 * texture pages (UDIM tiles or plain pages) or lightmap pages.
 *
 * pack() is a pure stage: a chart set and one float2 per UV vertex in, one
 * float2 per UV vertex, each chart's page and a report out. unwrap() (api.h,
 * W17) writes the UVs and uv.L.page to a complex.
 *
 * Scale. A chart is first brought to UV area = 3-D area (a solved chart is
 * already there; an input island, K7 and N4, gets it here). A chart whose
 * sum |A_uv| is at most 2^-40 of its UV box's squared diagonal, or whose
 * 3-D area is zero, or with a UV that isn't finite, is ZeroArea
 * (ZeroAreaChart): not placed, its UVs returned as given. A pinned chart (two
 * or more UV vertices with a hard or soft pin) keeps its UVs' scale, read as
 * page units (1 = one page), and is only translated (or not moved at all with
 * keep_pinned_in_place). The other charts get density d texels a world unit.
 *
 * Placement (Shape): each chart's coverage (raster.h) at five orientations
 * (0, 90, 180 and 270 degrees, and the minimum-area rectangle's, long side
 * along u; orientations whose masks repeat are dropped; pinned charts: 0
 * only) is scanned bottom-left on each page of its group in order (place.h),
 * and the lowest (page, row, column) wins, ties to the orientation tried
 * first (the rectangle's, then 0 to 270 degrees). Placed charts are
 * stamped dilated by the padding p, so at least p empty texels lie between
 * any two charts' coverage; coverage stays ceil(p / 2) from page edges.
 * Order: pinned charts first, then by texel area, then boundary length (both
 * descending), then the chart's smallest UV-vertex persistent ID.
 * Skyline (the fast mode): the coverage's bounding boxes, grown by p on the
 * right and top, bottom-left on a skyline; orientations: the rectangle's and
 * that plus 90 degrees.
 *
 * Coverage margin. Placement rasterizes with e = e_check + 2^-6 + 2 q, where
 * e_check is measure_pack's (0, or 1/2 in lightmap mode) and q = 1/2 ulp(U)
 * res is the largest float2 rounding of a written UV in texels (U bounds the
 * UVs the options can write). So the check on the stored float2 never sees a
 * chart larger than placement did.
 *
 * float2 precision at high UDIM tiles (N4): a packed UV u < 2^(k+1) rounds by
 * at most 2^(k-24) res texels, so the rounding stays at most 2^-4 texel for
 * res <= 2^(20-k): 128 k texels in the first tile row (u, v < 10), 32 k up to
 * row 63 and 16 k up to row 99 (v < 100). PackReport::texel_quant measures it.
 *
 * Density. Fixed: d as given, pages opened as needed (UDIM 1001, 1002, ...);
 * a chart larger than an empty page at d goes alone on a page at the largest
 * scale that fits it (Shrunk). With max_pages, if the charts need more pages
 * than that, d is lowered as in Fit with d as the upper bound. Fit: the
 * largest d at which every group fits in max_pages pages (0 reads as 1),
 * one d for all groups: from d0 = sqrt(pages * usable area / A) (A: the
 * largest group's unpinned 3-D area), halved until a trial fits (at most
 * kPackFitHalvings), then kPackFitTrials bisections in log2 d; the largest d
 * that fitted is kept. If even the smallest trial doesn't fit, it is used
 * and the charts that don't fit are Overflow.
 *
 * Pages. UDIM: page number n (from first_page) is tile (n mod 10, n div 10),
 * UDIM 1001 + n. Plain and lightmap: UVs in [0, 1], the page in chart_page.
 * Groups (face_group, per face row; a chart takes its first face's): each
 * group has its own, disjoint run of pages, in ascending group order, so no
 * page or tile holds two groups. Pages per group are capped (UDIM: 999 -
 * first_page tiles in all; plain: kPackMaxPages), and under Shape by memory
 * (kPackMaxBitmapBytes: over 999 pages at 4096 texels, 64 at 16384); a chart
 * past the cap is Overflow.
 *
 * Per chart (owner, 2026-12-06): a chart that can't be placed is reported
 * for that chart; nothing is re-parameterized, and only Fit's shared density
 * links one chart's placement to another's.
 *
 * Determinism (P1): sequential; integer bitmaps; fixed orders with the
 * persistent-ID tie-break; double arithmetic in a fixed order, no trig. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/pack/report.h"

namespace ubertopo::uv {

/* None (§4.8, W17): no packing; pack() returns the UVs as given, every
 * chart unplaced (chart_page NONE), and an empty report */
enum class PackMode : uint8_t { Texture, Lightmap, None };
enum class PageKind : uint8_t { Udim, Plain }; /* Texture only; Lightmap is always Plain */
enum class Placement : uint8_t { Shape, Skyline };
enum class DensityMode : uint8_t { Fixed, Fit };

inline constexpr uint32_t kPackMaxResolution = 16384;
inline constexpr uint32_t kPackMaxPages = 4096; /* plain pages per layout */
inline constexpr uint64_t kPackMaxBitmapBytes = uint64_t(1) << 31; /* Shape's page bitmaps together */
inline constexpr int kPackFitHalvings = 16;
inline constexpr int kPackFitTrials = 8;
inline constexpr double kPackTexturePadding = 4.0;  /* texels */
inline constexpr double kPackLightmapPadding = 2.0; /* texels */

struct PackOptions {
  PackMode mode = PackMode::Texture;
  PageKind pages = PageKind::Udim;
  Placement placement = Placement::Shape;
  DensityMode density_mode = DensityMode::Fit;
  double density = 0.0;        /* Fixed: texels per world unit */
  uint32_t resolution = 4096;  /* texels a page side; 1 .. kPackMaxResolution */
  double padding = -1.0;       /* texels; < 0: the mode's default */
  uint32_t max_pages = 0;      /* per group; 0: no limit (Fixed), one page (Fit) */
  uint32_t first_page = 0;     /* page 0's number (UDIM tile index) */
  bool keep_pinned_in_place = false;
  std::span<const uint32_t> face_group; /* per face row; empty: one group */

  double padding_texels() const
  {
    return padding >= 0.0 ? padding : (mode == PackMode::Lightmap ? kPackLightmapPadding : kPackTexturePadding);
  }
  bool udim() const
  {
    return mode == PackMode::Texture && pages == PageKind::Udim;
  }
  /** measure_pack's coverage growth: the lightmap's half-texel inset. */
  double e_check() const
  {
    return mode == PackMode::Lightmap ? 0.5 : 0.0;
  }
};

struct PackResult {
  litestl::util::Vector<litestl::math::float2> uv; /* per UV vertex */
  litestl::util::Vector<uint32_t> chart_page;      /* per chart: index into report.page, NONE if not placed */
  PackReport report;
};

/** Packs @p cs at @p uv (one float2 per UV vertex) into @p out; see the
 * header comment. */
void pack(const ChartSet &cs, std::span<const litestl::math::float2> uv, const PackOptions &opt, PackResult &out);

} // namespace ubertopo::uv
