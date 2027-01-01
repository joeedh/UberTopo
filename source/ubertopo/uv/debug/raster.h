#pragma once

/* The deterministic rasterizer of the UV debug renders (plan
 * 2026-12-02-uv-generation §6.1, W4).
 *
 * Every rule here is exact integer arithmetic on fixed-point coordinates, so a
 * render is the same, byte for byte, on every compiler, platform and thread
 * count (P1). Floating point appears only in the mapping from a UV to fixed point.
 * The mapping uses IEEE +, -, * and floor, so the mapping is also reproducible.
 *
 * Coordinates:
 *  - A Viewport maps a UV rectangle onto a grid of w by h cells (pixels, or
 *    samples when supersampling): u to the right, v up, row 0 at the top.
 *  - Fixed point has kSubBits = 8 fractional bits: a cell is 256 units, and
 *    cell (i, j) spans [256 i, 256 (i + 1)) x [256 j, 256 (j + 1)). Its centre
 *    is (256 i + 128, 256 j + 128).
 *  - A UV maps to x = floor((u - u0) * w * 256 / (u1 - u0) + 0.5), and y the
 *    same way from v1 - v, clamped to +-kFixedLimit. A vertex beyond the clamp
 *    (over 2^20 cells off the grid) moves, and its triangle is drawn clamped.
 *    The clamp keeps every edge function product below 2^59 in int64.
 *
 * Triangle coverage (fill rule):
 *  - A triangle covers the cells whose centres it contains, tested with exact
 *    edge functions E_ab(p) = (b.x - a.x)(p.y - a.y) - (b.y - a.y)(p.x - a.x)
 *    after winding it so that E_ab(c) > 0 (clockwise on screen, y down).
 *  - A centre exactly on an edge belongs to the triangle only if that edge is
 *    a top or a left edge (D3D's top-left rule): with d = b - a, a top edge
 *    has d.y = 0 and d.x > 0, a left edge has d.y < 0. Two triangles that
 *    share an edge traverse it in opposite directions, so exactly one owns
 *    the centres on it, and a fan of triangles around a vertex covers a
 *    centre at the vertex exactly once.
 *  - A triangle with zero area in fixed point covers nothing.
 *  - Triangles are drawn in index order: a sample shows the last triangle
 *    covering it, and counts every triangle covering it. Because the fill
 *    rule covers shared edges once, a count above 1 is a true overlap.
 *  - The grid is split into bands of kBandRows rows, binned up front; bands
 *    run in parallel, and each draws its triangles in index order, so the
 *    result doesn't depend on the thread count.
 *
 * Lines (Wu's algorithm, in integers):
 *  - Endpoints are fixed point in image pixels. The line steps along its
 *    major axis through the pixel centres whose major coordinate lies within
 *    the segment; at each, the minor coordinate is
 *    y = y0 + floor(dy (x - x0) / dx), exactly, in fixed point, and the two
 *    pixels straddling it get coverage 256 - f and f, f = y mod 256.
 *  - Coverage times the style's alpha, rounded, blends the colour in
 *    (Image::blend). A segment that passes no pixel centre (shorter than a
 *    pixel) draws the pixel nearest its midpoint.
 *  - Dashes count whole pixels along the major axis from the first endpoint.
 *  - Lines draw serially, in the order given. */

#include <array>
#include <cstdint>
#include <span>

#include "litestl/util/vector.h"
#include "ubertopo/uv/debug/image.h"

namespace ubertopo::uv::debug {

inline constexpr int kSubBits = 8;
inline constexpr int64_t kSub = int64_t(1) << kSubBits;
inline constexpr int64_t kFixedLimit = int64_t(1) << 28;
/** Rows per band of the parallel fill: fixed, so binning doesn't depend on
 * the thread count. */
inline constexpr int kBandRows = 16;
/** The largest grid side a Viewport accepts. */
inline constexpr int kMaxGridSide = 1 << 15;
inline constexpr uint32_t kNoTri = 0xFFFFFFFFu;

struct Fixed2 {
  int64_t x = 0, y = 0;

  constexpr bool operator==(const Fixed2 &o) const = default;
};

/** A UV rectangle: [u0, u1] x [v0, v1]. */
struct UvRect {
  double u0 = 0.0, v0 = 0.0, u1 = 1.0, v1 = 1.0;

  /** Finite, with u1 > u0 and v1 > v0. */
  bool valid() const;
};

/** Maps a UV rectangle onto a w by h grid (see the header comment). */
struct Viewport {
  UvRect rect;
  int w = 0, h = 0;
  double kx = 0.0, ky = 0.0; /* fixed units per UV unit */

  Viewport() = default;
  Viewport(const UvRect &r, int w, int h);

  Fixed2 to_fixed(double u, double v) const;
};

/** floor(a / b) and ceil(a / b) for b > 0. */
constexpr int64_t floor_div(int64_t a, int64_t b)
{
  return a >= 0 ? a / b : -((-a + b - 1) / b);
}
constexpr int64_t ceil_div(int64_t a, int64_t b)
{
  return -floor_div(-a, b);
}

/** A triangle in fixed point; skip leaves it out of the fill. */
struct FixedTri {
  std::array<Fixed2, 3> p;
  uint8_t skip = 0;
};

/** Twice the signed area of a fixed-point triangle, y down: E_ab(c). */
int64_t fixed_area2(const FixedTri &t);

/** The fill of a triangle set on a grid. */
struct Coverage {
  int w = 0, h = 0;
  litestl::util::Vector<uint32_t> id;  /* per cell: the last triangle covering its centre, or kNoTri */
  litestl::util::Vector<uint8_t> count; /* per cell: triangles covering its centre, saturating at 255 */

  uint32_t at(int x, int y) const
  {
    return id[y * w + x];
  }
  uint8_t count_at(int x, int y) const
  {
    return count[y * w + x];
  }
};

/** Fills @p tris on a @p w by @p h grid (see the header comment). */
void rasterize(std::span<const FixedTri> tris, int w, int h, Coverage &out);

/** Barycentric weights of cell (x, y)'s centre in @p t, from the exact edge
 * functions, each divided once by the area: weight i belongs to corner i.
 * False for a triangle of zero area. */
bool barycentric(const FixedTri &t, int x, int y, double out[3]);

/** A line style: colour, opacity, and dashes of @p dash pixels on and
 * @p dash off (0: solid). */
struct LineStyle {
  Rgba colour;
  uint8_t alpha = 255;
  int dash = 0;
};

/** Draws segment a-b, fixed point in @p img's pixels (see the header
 * comment). */
void draw_line(Image &img, Fixed2 a, Fixed2 b, const LineStyle &s);

/** A filled square of side 2 radius + 1 centred on the pixel containing
 * @p c, with a one-pixel border (border == fill: none). */
void draw_square(Image &img, Fixed2 c, int radius, Rgba fill, Rgba border);

} // namespace ubertopo::uv::debug
