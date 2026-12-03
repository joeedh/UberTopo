/* The deterministic rasterizer of the UV debug renders. See raster.h. */

#include "ubertopo/uv/debug/raster.h"

#include <cmath>

#include "litestl/util/task.h"

namespace ubertopo::uv::debug {

namespace util = litestl::util;
namespace task = litestl::task;

bool UvRect::valid() const
{
  return std::isfinite(u0) && std::isfinite(u1) && std::isfinite(v0) && std::isfinite(v1) && u1 > u0 && v1 > v0;
}

Viewport::Viewport(const UvRect &r, int w_, int h_) : rect(r), w(w_), h(h_)
{
  kx = double(w) * double(kSub) / (r.u1 - r.u0);
  ky = double(h) * double(kSub) / (r.v1 - r.v0);
}

namespace {

int64_t to_fixed_1(double d)
{
  d = std::floor(d + 0.5);
  if (!(d >= -double(kFixedLimit))) { /* also NaN */
    return -kFixedLimit;
  }
  if (d > double(kFixedLimit)) {
    return kFixedLimit;
  }
  return int64_t(d);
}

/* E_ab(p), exact: every operand is below 2^29 in magnitude */
inline int64_t edge(const Fixed2 &a, const Fixed2 &b, int64_t px, int64_t py)
{
  return (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x);
}

inline bool top_left(const Fixed2 &a, const Fixed2 &b)
{
  const int64_t dx = b.x - a.x, dy = b.y - a.y;
  return dy < 0 || (dy == 0 && dx > 0);
}

/* A triangle wound so that its area is positive, with the edges' biases:
 * a centre is in if E - bias >= 0 for all three edges. */
struct Setup {
  Fixed2 a, b, c;
  int64_t bias[3] = {0, 0, 0};
  int x0 = 0, x1 = -1, y0 = 0, y1 = -1; /* cells to test, inclusive */
};

bool setup(const FixedTri &t, int w, int h, Setup &s)
{
  if (t.skip) {
    return false;
  }
  s.a = t.p[0];
  s.b = t.p[1];
  s.c = t.p[2];
  const int64_t area = edge(s.a, s.b, s.c.x, s.c.y);
  if (area == 0) {
    return false;
  }
  if (area < 0) {
    const Fixed2 tmp = s.b;
    s.b = s.c;
    s.c = tmp;
  }
  s.bias[0] = top_left(s.a, s.b) ? 0 : 1;
  s.bias[1] = top_left(s.b, s.c) ? 0 : 1;
  s.bias[2] = top_left(s.c, s.a) ? 0 : 1;
  int64_t minx = s.a.x, maxx = s.a.x, miny = s.a.y, maxy = s.a.y;
  for (const Fixed2 &p : {s.b, s.c}) {
    minx = p.x < minx ? p.x : minx;
    maxx = p.x > maxx ? p.x : maxx;
    miny = p.y < miny ? p.y : miny;
    maxy = p.y > maxy ? p.y : maxy;
  }
  /* centres 256 i + 128 inside [min, max] */
  const int64_t half = kSub / 2;
  int64_t i0 = ceil_div(minx - half, kSub), i1 = floor_div(maxx - half, kSub);
  int64_t j0 = ceil_div(miny - half, kSub), j1 = floor_div(maxy - half, kSub);
  i0 = i0 < 0 ? 0 : i0;
  j0 = j0 < 0 ? 0 : j0;
  i1 = i1 > w - 1 ? w - 1 : i1;
  j1 = j1 > h - 1 ? h - 1 : j1;
  if (i0 > i1 || j0 > j1) {
    return false;
  }
  s.x0 = int(i0);
  s.x1 = int(i1);
  s.y0 = int(j0);
  s.y1 = int(j1);
  return true;
}

void fill_rows(const Setup &s, uint32_t id, int ya, int yb, Coverage &out)
{
  const int64_t half = kSub / 2;
  const Fixed2 *v[3] = {&s.a, &s.b, &s.c};
  int64_t step[3];
  for (int k = 0; k < 3; k++) {
    const Fixed2 &p = *v[k], &q = *v[(k + 1) % 3];
    step[k] = -(q.y - p.y) * kSub;
  }
  const int64_t px0 = int64_t(s.x0) * kSub + half;
  for (int y = ya; y <= yb; y++) {
    const int64_t py = int64_t(y) * kSub + half;
    int64_t e[3];
    for (int k = 0; k < 3; k++) {
      e[k] = edge(*v[k], *v[(k + 1) % 3], px0, py) - s.bias[k];
    }
    uint32_t *ids = out.id.data() + size_t(y) * size_t(out.w);
    uint8_t *cnt = out.count.data() + size_t(y) * size_t(out.w);
    for (int x = s.x0; x <= s.x1; x++) {
      if ((e[0] | e[1] | e[2]) >= 0) {
        ids[x] = id;
        cnt[x] = uint8_t(cnt[x] == 255 ? 255 : cnt[x] + 1);
      }
      e[0] += step[0];
      e[1] += step[1];
      e[2] += step[2];
    }
  }
}

} // namespace

Fixed2 Viewport::to_fixed(double u, double v) const
{
  return Fixed2{to_fixed_1((u - rect.u0) * kx), to_fixed_1((rect.v1 - v) * ky)};
}

int64_t fixed_area2(const FixedTri &t)
{
  return edge(t.p[0], t.p[1], t.p[2].x, t.p[2].y);
}

void rasterize(std::span<const FixedTri> tris, int w, int h, Coverage &out)
{
  out.w = w > 0 ? w : 0;
  out.h = h > 0 ? h : 0;
  const int cells = out.w * out.h;
  out.id.resize(cells);
  out.count.resize(cells);
  for (int i = 0; i < cells; i++) {
    out.id[i] = kNoTri;
    out.count[i] = 0;
  }
  if (cells == 0) {
    return;
  }
  /* bin the triangles into bands, in index order */
  const int bands = (out.h + kBandRows - 1) / kBandRows;
  util::Vector<Setup> setups;
  util::Vector<uint32_t> live; /* index into tris of each setup */
  for (uint32_t t = 0; t < uint32_t(tris.size()); t++) {
    Setup s;
    if (setup(tris[t], out.w, out.h, s)) {
      setups.append(s);
      live.append(t);
    }
  }
  util::Vector<uint32_t> band_off;
  band_off.resize(bands + 1);
  for (int b = 0; b <= bands; b++) {
    band_off[b] = 0;
  }
  for (const Setup &s : setups) {
    for (int b = s.y0 / kBandRows; b <= s.y1 / kBandRows; b++) {
      band_off[b + 1]++;
    }
  }
  for (int b = 0; b < bands; b++) {
    band_off[b + 1] += band_off[b];
  }
  util::Vector<uint32_t> band_tris, fill;
  band_tris.resize(int(band_off[bands]));
  fill.resize(bands);
  for (int b = 0; b < bands; b++) {
    fill[b] = band_off[b];
  }
  for (uint32_t i = 0; i < uint32_t(setups.size()); i++) {
    const Setup &s = setups[int(i)];
    for (int b = s.y0 / kBandRows; b <= s.y1 / kBandRows; b++) {
      band_tris[int(fill[b]++)] = i;
    }
  }
  task::parallel_for_chunks(util::IndexRange(0, bands), 1, [&](int, util::IndexRange r) {
    for (const int b : r) {
      const int ya = b * kBandRows, yb = (b + 1) * kBandRows - 1 < out.h - 1 ? (b + 1) * kBandRows - 1 : out.h - 1;
      for (uint32_t k = band_off[b]; k < band_off[b + 1]; k++) {
        const uint32_t i = band_tris[int(k)];
        const Setup &s = setups[int(i)];
        const int y0 = s.y0 > ya ? s.y0 : ya, y1 = s.y1 < yb ? s.y1 : yb;
        fill_rows(s, live[int(i)], y0, y1, out);
      }
    }
  });
}

bool barycentric(const FixedTri &t, int x, int y, double out[3])
{
  const int64_t area = fixed_area2(t);
  if (area == 0) {
    return false;
  }
  const int64_t px = int64_t(x) * kSub + kSub / 2, py = int64_t(y) * kSub + kSub / 2;
  /* the weight of corner i is the edge function of the opposite edge */
  const int64_t e0 = edge(t.p[1], t.p[2], px, py);
  const int64_t e1 = edge(t.p[2], t.p[0], px, py);
  const int64_t e2 = edge(t.p[0], t.p[1], px, py);
  const double a = double(area);
  out[0] = double(e0) / a;
  out[1] = double(e1) / a;
  out[2] = double(e2) / a;
  return true;
}

namespace {

/* Plots a pixel of a line in the line's own frame (swapped if steep). */
struct Plotter {
  Image &img;
  const LineStyle &s;
  bool steep;
  void operator()(int64_t major, int64_t minor, int64_t cover) const
  {
    if (cover <= 0) {
      return;
    }
    const uint32_t a = uint32_t((cover * int64_t(s.alpha) + kSub / 2) >> kSubBits);
    const int64_t x = steep ? minor : major, y = steep ? major : minor;
    if (x < 0 || y < 0 || x >= img.width || y >= img.height) {
      return;
    }
    img.blend(int(x), int(y), s.colour, a);
  }
};

} // namespace

void draw_line(Image &img, Fixed2 a, Fixed2 b, const LineStyle &s)
{
  if (img.width <= 0 || img.height <= 0) {
    return;
  }
  /* centre coordinates: pixel k's centre at 256 k */
  const int64_t half = kSub / 2;
  int64_t x0 = a.x - half, y0 = a.y - half, x1 = b.x - half, y1 = b.y - half;
  const int64_t adx = x1 > x0 ? x1 - x0 : x0 - x1, ady = y1 > y0 ? y1 - y0 : y0 - y1;
  const bool steep = ady > adx;
  if (steep) {
    int64_t t = x0;
    x0 = y0;
    y0 = t;
    t = x1;
    x1 = y1;
    y1 = t;
  }
  /* dashes count from the first endpoint as given */
  const bool reversed = x0 > x1;
  if (reversed) {
    int64_t t = x0;
    x0 = x1;
    x1 = t;
    t = y0;
    y0 = y1;
    y1 = t;
  }
  const Plotter plot{img, s, steep};
  const int64_t major_n = steep ? img.height : img.width;
  const int64_t dx = x1 - x0, dy = y1 - y0;
  int64_t X0 = ceil_div(x0, kSub), X1 = floor_div(x1, kSub);
  if (X0 > X1) {
    /* no centre within the segment: the pixel nearest its midpoint */
    const int64_t mx = floor_div(x0 + x1 + kSub, 2 * kSub), my = floor_div(y0 + y1 + kSub, 2 * kSub);
    plot(mx, my, kSub);
    return;
  }
  const int64_t first = X0, last = X1;
  X0 = X0 < 0 ? 0 : X0;
  X1 = X1 > major_n - 1 ? major_n - 1 : X1;
  for (int64_t X = X0; X <= X1; X++) {
    if (s.dash > 0) {
      const int64_t along = reversed ? last - X : X - first;
      if ((along / s.dash) & 1) {
        continue;
      }
    }
    const int64_t y = y0 + (dx ? floor_div(dy * (X * kSub - x0), dx) : 0);
    const int64_t Y = floor_div(y, kSub), f = y - Y * kSub;
    plot(X, Y, kSub - f);
    plot(X, Y + 1, f);
  }
}

void draw_square(Image &img, Fixed2 c, int radius, Rgba fill, Rgba border)
{
  const int64_t cx = floor_div(c.x, kSub), cy = floor_div(c.y, kSub);
  for (int64_t y = cy - radius; y <= cy + radius; y++) {
    for (int64_t x = cx - radius; x <= cx + radius; x++) {
      if (x < 0 || y < 0 || x >= img.width || y >= img.height) {
        continue;
      }
      const bool edge_px = x == cx - radius || x == cx + radius || y == cy - radius || y == cy + radius;
      img.set(int(x), int(y), edge_px ? border : fill);
    }
  }
}

} // namespace ubertopo::uv::debug
