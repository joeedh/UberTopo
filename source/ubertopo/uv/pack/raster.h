#pragma once

/* Conservative coverage of a chart for packing (plan 2026-12-02-uv-generation
 * §4.7; W16, docs/plans/2026-12-08-uv-w16-packing.md).
 *
 * Each pixel (i, j) covers the square [i, i + 1) x [j, j + 1). A triangle covers it
 * when the square, grown by e on every side, meets the triangle with strict
 * inequalities: a triangle that only touches the grown square's edge doesn't
 * cover it. Per row, the triangle is clipped to the grown row's slab and its
 * x extent there decides the pixels, which is exact for a triangle (convex).
 * A degenerate triangle (a segment or a point) covers what it touches the
 * same way.
 *
 * A Mask stores the covered pixels as sorted, disjoint, non-adjacent runs
 * [x0, x1) per row, rows y0 .. y0 + h - 1 (h = row_off.size() - 1). Empty rows
 * inside the range have no runs. Coordinates are in the mask's own pixel
 * frame; placing the mask at (X, Y) adds X and Y to every pixel. */

#include <array>
#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"

namespace ubertopo::uv::packing {

using litestl::math::double2;

struct Run {
  int32_t x0 = 0, x1 = 0; /* [x0, x1) */
};

struct Mask {
  int32_t y0 = 0;
  litestl::util::Vector<uint32_t> row_off; /* h + 1, into runs; empty: no pixel */
  litestl::util::Vector<Run> runs;
  int32_t xmin = 0, xmax = 0;    /* the covered columns [xmin, xmax) */
  int32_t widest = 0;            /* the longest run */
  int32_t widest_row = 0;        /* the row (0-based from y0) holding it */
  uint64_t pixels = 0;

  int32_t h() const
  {
    return row_off.size() == 0 ? 0 : int32_t(row_off.size() - 1);
  }
  bool empty() const
  {
    return pixels == 0;
  }
  /** The runs of row @p r, 0 <= r < h(). */
  std::span<const Run> row(int32_t r) const
  {
    return {runs.data() + row_off[r], row_off[r + 1] - row_off[r]};
  }
  /** Every field equal (the same pixels in the same frame). */
  bool same_as(const Mask &o) const;
  void clear();
};

/** The pixels triangles @p tris over points @p pts (pixel units) cover,
 * each grown by @p e >= 0 (see the header comment), into @p out. */
void raster_tris(std::span<const double2> pts, std::span<const std::array<uint32_t, 3>> tris, double e, Mask &out);

/** @p in dilated by @p p >= 0 pixels in the Chebyshev metric: every pixel
 * within p columns and p rows of a covered one. */
void dilate(const Mask &in, int32_t p, Mask &out);

} // namespace ubertopo::uv::packing
