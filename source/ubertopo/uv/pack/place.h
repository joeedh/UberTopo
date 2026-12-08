#pragma once

/* Placement for packing (plan 2026-12-02-uv-generation §4.7; W16,
 * docs/plans/2026-12-08-uv-w16-packing.md): page occupancy bitmaps, the
 * bottom-left scan of a mask against them, the skyline of bounding boxes
 * (the fast mode), and the minimum-area-rectangle orientation.
 *
 * Page: R x R texels, one bit each, rows of 64-bit words. Each row also
 * keeps its longest free run, and each block of 64 rows the largest of
 * those, so the scan can skip rows (and blocks) where the mask's widest run
 * can't fit (the page row under that mask row must hold it, so the skip
 * never drops a position that fits).
 *
 * The scan (find_first): bottom rows Y from the lowest, positions X from the
 * left; the first (Y, X) where no run of the mask meets a set bit and the
 * mask stays within the page's border is the answer. On a collision at
 * column c the next X puts the colliding run's start just past the set run
 * that holds c, which is exact: every X in between collides there too.
 *
 * Padding is the caller's: it stamps each placed mask dilated by the padding
 * and tests undilated masks (the Chebyshev dilation is symmetric).
 *
 * Determinism: integer bitmaps and fixed scan orders; the orientation uses
 * only +, *, / and sqrt (correctly rounded), no trig (P1). */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/pack/raster.h"

namespace ubertopo::uv::packing {

struct PageBits {
  int32_t res = 0, words = 0;
  litestl::util::Vector<uint64_t> bits;   /* res * words */
  litestl::util::Vector<int32_t> maxfree; /* per row: the longest run of clear bits */
  litestl::util::Vector<int32_t> blockmax; /* per 64 rows: the largest maxfree */

  /** All clear, @p r x @p r. Reuses its storage. */
  void reset(int32_t r);
  /** The first set bit in [a, b) of row @p y (clipped to the page), or -1. */
  int32_t first_set(int32_t y, int32_t a, int32_t b) const;
  /** The first clear bit >= @p c in row @p y, or res. */
  int32_t next_clear(int32_t y, int32_t c) const;
  /** Sets @p m's pixels moved by (@p X, @p Y), clipped to the page. */
  void stamp(const Mask &m, int32_t X, int32_t Y);
  /** Whether any pixel of @p m moved by (@p X, @p Y) is set (clipped). */
  bool hits(const Mask &m, int32_t X, int32_t Y) const;
};

/** Where a mask goes on a page: its pixels move by (x, y). */
struct Pos {
  int32_t x = 0, y = 0;
};

/** The first position (lowest Y + m.y0, then lowest X) of @p m on @p page
 * where it meets no set bit and every pixel lies in [border, res - border)
 * in both axes. Bottom rows above @p max_bottom (in page rows) aren't
 * tried. False if none. */
bool find_first(const PageBits &page, const Mask &m, int32_t border, int32_t max_bottom, Pos &out);

/** A skyline (bottom-left) of boxes on one page. */
struct Skyline {
  struct Seg {
    int32_t x = 0, y = 0, w = 0;
  };
  litestl::util::Vector<Seg> segs;
  int32_t lo = 0, hi = 0; /* the usable square [lo, hi) in both axes */

  void reset(int32_t lo_, int32_t hi_);
  /** The lowest, then leftmost, corner for a @p w x @p h box. False if none. */
  bool find(int32_t w, int32_t h, Pos &out) const;
  void add(const Pos &p, int32_t w, int32_t h);
};

/** The minimum-area bounding rectangle of @p pts (convex hull, rotating
 * calipers): the unit direction (c, s) of the hull edge it lies along, so
 * that (x, y) -> (c x + s y, -s x + c y) makes it axis-aligned. Ties: the
 * first hull edge. (1, 0) for fewer than three distinct hull points. */
double2 min_area_rect_dir(std::span<const double2> pts);

} // namespace ubertopo::uv::packing
