#pragma once

/* The packing report and its independent check (plan
 * 2026-12-02-uv-generation §4.7, §5.2; W16,
 * docs/plans/2026-12-08-uv-w16-packing.md).
 *
 * PackReport is what pack() says it did: per page and per chart, the
 * density, the Fit trials, occupancy and texel density. texel_quant (the
 * largest float2 rounding of a placed UV, in texels) can only be measured
 * here, since it needs the packer's double UVs.
 *
 * measure_pack() checks a packed layout from the stored float2 alone (and
 * the chart set, the options and each chart's status and plain page):
 *  - a placed chart's page is the UDIM tile of its UV box minimum (plain
 *    pages: PackResult::chart_page); a chart whose box crosses a tile edge
 *    is a padding violation;
 *  - its coverage is raster.h's at e = 0 (texture) or 1/2 (lightmap's
 *    half-texel inset), in the page's texels;
 *  - padding violations: charts whose coverage comes within the padding of
 *    an earlier chart's on their page (fewer than p empty texels between),
 *    or within ceil(p / 2) of a page edge. The smallest gap between two
 *    charts is measured up to p + 1 texels;
 *  - waste: 1 - sum |A_uv| of the placed charts over the area of the pages
 *    found;
 *  - mixed pages: pages holding faces of two face groups;
 *  - pinned rescaled: pinned charts whose UV area changed by more than
 *    2^-16 relatively, or that were not only translated. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"
#include "ubertopo/topo/complex.h"
#include "ubertopo/uv/chart/chart_set.h"

namespace ubertopo::uv {

struct PackOptions;
struct PackResult;

enum class PackStatus : uint8_t {
  Placed,       /* scaled to the density and placed */
  PinnedPlaced, /* pinned: kept at its scale, only translated */
  PinnedKept,   /* Pinned, so keep_pinned_in_place left the chart unmoved. */
  ZeroArea,     /* zero UV or 3-D area, or a UV that isn't finite: not placed (ZeroAreaChart) */
  Shrunk,       /* larger than an empty page at the density: alone on a page, scaled down to fit */
  Overflow,     /* didn't fit within the page limit (or the page cap): not placed */
};
const char *pack_status_name(PackStatus s);

inline bool pack_placed(PackStatus s)
{
  return s == PackStatus::Placed || s == PackStatus::PinnedPlaced || s == PackStatus::PinnedKept ||
         s == PackStatus::Shrunk;
}

struct PackChart {
  PackStatus status = PackStatus::Placed;
  /* 0-3: 90-degree turns of the input; 4: the minimum-area rectangle's; 5: that
   * turned 90 degrees (Skyline) */
  uint8_t orient = 0;
  uint8_t pinned = 0;
  uint8_t pad = 0;
  uint32_t group = 0;
  uint32_t page = topo::NONE; /* index into PackReport::page; NONE if not placed */
  double density = 0.0;       /* texels per world unit: sqrt(placed texel area / A_3d) */
  double area3d = 0.0;        /* world units^2 */
};

struct PackPage {
  uint32_t group = 0;
  uint32_t number = 0;     /* global page number from first_page (the UDIM tile index) */
  uint32_t udim = 0;       /* 1001 + number */
  uint32_t resolution = 0; /* texels a side (each lightmap page records its own) */
  uint32_t charts = 0;
  double occupancy = 0.0;  /* sum of chart texel area / resolution^2 */
};

struct PackReport {
  litestl::util::Vector<PackChart> chart;
  litestl::util::Vector<PackPage> page; /* ascending number */
  double density = 0.0;  /* texels per world unit the unpinned charts got */
  double padding = 0.0;  /* texels */
  uint32_t trials = 0;   /* placements run (Fit's search) */
  uint32_t placed = 0, pinned = 0, zero_area = 0, shrunk = 0, overflow = 0;
  uint32_t mixed_group_charts = 0; /* charts whose faces' groups disagree */
  uint32_t kept_demoted = 0;       /* keep_pinned_in_place charts placed by translation instead */
  double waste = 0.0;              /* 1 - sum chart texel area / sum page area, pages used */
  double texel_mean = 0.0, texel_cv = 0.0; /* over placed unpinned charts, weighted by A_3d */
  double texel_quant = 0.0;        /* the largest |float2 - double| of a placed UV, in texels */
  double secs = 0.0;
};

/** measure_pack's findings (see the header comment). */
struct PackCheck {
  uint32_t pages = 0;
  uint32_t padding_violations = 0;
  uint32_t straddling = 0; /* of those, charts whose box crosses a tile edge or leaves the page */
  uint32_t mixed_pages = 0;
  uint32_t pinned_rescaled = 0;
  int32_t min_gap = -1;    /* texels between the closest two charts on a page; -1: none within p + 1 */
  double waste = 0.0;
};

/** Checks @p res (pack()'s result for @p cs with @p opt) from its float2
 * UVs; see the header comment. @p uv_in is the layout pack() was given (for
 * the pinned charts' check). */
void measure_pack(const ChartSet &cs, std::span<const litestl::math::float2> uv_in, const PackOptions &opt,
                  const PackResult &res, PackCheck &out);

/** A summary line, then one line per page. */
void format_pack_report(const PackReport &r, litestl::util::string &out);

} // namespace ubertopo::uv
