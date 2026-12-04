/* The UV debug rasterizer, lines and colour maps (plan
 * 2026-12-02-uv-generation §6.1, §6.2, W4):
 *  - the fill rule: fans around a vertex (at a cell centre, a cell corner, an
 *    edge midpoint and random points) and grids (vertices on cell centres,
 *    both diagonals, jittered interiors) cover each cell of their union
 *    exactly once, the same cells as another triangulation of the union, in
 *    either winding;
 *  - overlapping triangles count twice; zero-area triangles cover nothing;
 *  - the fill is the same for 1, 2, 3, 8 and 16 bands;
 *  - the viewport's fixed-point mapping and its clamp;
 *  - integer Wu lines (through centres, split between rows, dashed, clipped);
 *  - colour map tables, ranges and clamping;
 *  - PNG bytes of an image decode back to its pixels (stored deflate). */

#include <cmath>
#include <cstring>

#include "litestl/util/task.h"
#include "support/splitmix64.h"
#include "ubertopo/uv/debug/colormap.h"
#include "ubertopo/uv/debug/raster.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::uv::debug;
namespace util = litestl::util;

namespace {

constexpr int64_t S = kSub;
constexpr int64_t H = kSub / 2;

FixedTri tri(Fixed2 a, Fixed2 b, Fixed2 c)
{
  FixedTri t;
  t.p = {a, b, c};
  return t;
}

Coverage fill(const util::Vector<FixedTri> &tris, int w, int h)
{
  Coverage c;
  rasterize(std::span<const FixedTri>(tris.data(), size_t(tris.size())), w, h, c);
  return c;
}

/* every cell counted at most once, and covered exactly where @p ref covers */
bool same_cover_once(const Coverage &a, const Coverage &ref, const char *what)
{
  uint32_t twice = 0, differ = 0, covered = 0;
  for (int i = 0; i < a.w * a.h; i++) {
    twice += a.count[i] > 1;
    differ += (a.count[i] > 0) != (ref.count[i] > 0);
    covered += a.count[i] > 0;
  }
  const bool ok = twice == 0 && differ == 0 && covered > 0;
  if (!ok) {
    fprintf(stderr, "%s: %u cells twice, %u differ, %u covered\n", what, twice, differ, covered);
  }
  return ok;
}

/* a convex polygon (counter-clockwise or clockwise) fanned from @p c, and
 * fanned from its first vertex */
void fan_vs_polygon(Fixed2 c, const util::Vector<Fixed2> &poly, int w, int h, bool reverse, const char *what)
{
  util::Vector<FixedTri> fan, alt;
  const int n = poly.size();
  for (int i = 0; i < n; i++) {
    const Fixed2 a = poly[i], b = poly[(i + 1) % n];
    fan.append(reverse ? tri(c, b, a) : tri(c, a, b));
  }
  for (int i = 1; i + 1 < n; i++) {
    alt.append(tri(poly[0], poly[i], poly[i + 1]));
  }
  UT_CHECK(same_cover_once(fill(fan, w, h), fill(alt, w, h), what));
}

void test_fans()
{
  const int w = 40, h = 40;
  /* vertices on cell centres: spokes through many centres */
  const Fixed2 c{20 * S + H, 20 * S + H};
  const int dirs[8][2] = {{8, 0}, {6, 6}, {0, 8}, {-6, 6}, {-8, 0}, {-6, -6}, {0, -8}, {6, -6}};
  util::Vector<Fixed2> poly;
  for (const auto &d : dirs) {
    poly.append(Fixed2{c.x + d[0] * S, c.y + d[1] * S});
  }
  fan_vs_polygon(c, poly, w, h, false, "fan on centres");
  fan_vs_polygon(c, poly, w, h, true, "fan on centres, reversed");
  /* the centre at a cell corner and at an edge midpoint */
  fan_vs_polygon(Fixed2{20 * S, 20 * S}, poly, w, h, false, "fan at a corner");
  fan_vs_polygon(Fixed2{20 * S + H, 20 * S}, poly, w, h, false, "fan at an edge midpoint");

  /* the centre cell is covered exactly once */
  {
    util::Vector<FixedTri> fan;
    for (int i = 0; i < 8; i++) {
      fan.append(tri(c, poly[i], poly[(i + 1) % 8]));
    }
    const Coverage cv = fill(fan, w, h);
    UT_CHECK(cv.count_at(20, 20) == 1);
  }

  /* random convex fans: points on a circle, rounded to fixed point */
  litestl::test::SplitMix64 rng(0x5eed);
  for (int it = 0; it < 200; it++) {
    const int n = 3 + int(rng.below(20));
    const double r = 256.0 * (2.0 + double(rng.below(14)));
    const Fixed2 ctr{20 * S + rng.range(-S, S), 20 * S + rng.range(-S, S)};
    util::Vector<double> ang;
    for (int i = 0; i < n; i++) {
      ang.append(double(rng.below(1 << 20)) / double(1 << 20) * 6.283185307179586);
    }
    /* sort the angles (insertion) */
    for (int i = 1; i < n; i++) {
      for (int j = i; j > 0 && ang[j] < ang[j - 1]; j--) {
        const double t = ang[j];
        ang[j] = ang[j - 1];
        ang[j - 1] = t;
      }
    }
    util::Vector<Fixed2> pts;
    for (int i = 0; i < n; i++) {
      const Fixed2 p{ctr.x + int64_t(std::floor(r * std::cos(ang[i]))), ctr.y + int64_t(std::floor(r * std::sin(ang[i])))};
      if (pts.size() == 0 || !(p == pts[pts.size() - 1])) {
        pts.append(p);
      }
    }
    /* keep it strictly convex: drop points that aren't */
    bool convex = pts.size() >= 3;
    for (int i = 0; convex && i < pts.size(); i++) {
      const Fixed2 a = pts[i], b = pts[(i + 1) % pts.size()], d = pts[(i + 2) % pts.size()];
      convex = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x) > 0;
    }
    /* the centre must be strictly inside: a fan from it is then a tiling */
    bool inside = convex;
    for (int i = 0; inside && i < pts.size(); i++) {
      const Fixed2 a = pts[i], b = pts[(i + 1) % pts.size()];
      inside = (b.x - a.x) * (ctr.y - a.y) - (b.y - a.y) * (ctr.x - a.x) > 0;
    }
    if (!inside) {
      continue;
    }
    fan_vs_polygon(ctr, pts, w, h, (it & 1) != 0, "random fan");
  }
}

void test_grids()
{
  /* n x n cells of 3 pixels, vertices on cell centres, both diagonals, and
   * the interior jittered; compared with the outer square as two triangles */
  litestl::test::SplitMix64 rng(42);
  const int n = 8, step = 3, w = n * step + 4, h = n * step + 4;
  for (int pass = 0; pass < 6; pass++) {
    const bool jitter = pass >= 2;
    util::Vector<Fixed2> v;
    for (int j = 0; j <= n; j++) {
      for (int i = 0; i <= n; i++) {
        Fixed2 p{(2 + i * step) * S + H, (2 + j * step) * S + H};
        if (jitter && i > 0 && j > 0 && i < n && j < n) {
          p.x += rng.range(-S, S);
          p.y += rng.range(-S, S);
        }
        v.append(p);
      }
    }
    auto at = [&](int i, int j) { return v[j * (n + 1) + i]; };
    util::Vector<FixedTri> grid, outer;
    for (int j = 0; j < n; j++) {
      for (int i = 0; i < n; i++) {
        const bool diag = (pass & 1) ? ((i + j) & 1) != 0 : false;
        const Fixed2 a = at(i, j), b = at(i + 1, j), c = at(i + 1, j + 1), d = at(i, j + 1);
        if (diag) {
          grid.append(tri(a, b, d));
          grid.append(tri(b, c, d));
        }
        else {
          grid.append(tri(a, b, c));
          grid.append(tri(a, c, d));
        }
      }
    }
    outer.append(tri(at(0, 0), at(n, 0), at(n, n)));
    outer.append(tri(at(0, 0), at(n, n), at(0, n)));
    UT_CHECK(same_cover_once(fill(grid, w, h), fill(outer, w, h), jitter ? "jittered grid" : "grid"));
  }
}

void test_basics()
{
  /* a unit-cell triangle and its winding */
  util::Vector<FixedTri> a, b;
  a.append(tri({0, 0}, {4 * S, 0}, {0, 4 * S}));
  b.append(tri({0, 0}, {0, 4 * S}, {4 * S, 0}));
  const Coverage ca = fill(a, 8, 8), cb = fill(b, 8, 8);
  UT_CHECK(memcmp(ca.count.data(), cb.count.data(), size_t(ca.count.size())) == 0);
  /* six centres (i + 0.5, j + 0.5) lie strictly inside (i + j <= 2) and four
   * on the hypotenuse (i + j = 3); the rule takes all four or none */
  int covered = 0;
  for (int i = 0; i < 64; i++) {
    covered += ca.count[i];
  }
  UT_CHECK(covered == 6 || covered == 10);
  /* its mirror image across the hypotenuse takes the other 4 */
  util::Vector<FixedTri> both;
  both.append(a[0]);
  both.append(tri({4 * S, 0}, {4 * S, 4 * S}, {0, 4 * S}));
  const Coverage cboth = fill(both, 8, 8);
  int total = 0, twice = 0;
  for (int i = 0; i < 64; i++) {
    total += cboth.count[i] > 0;
    twice += cboth.count[i] > 1;
  }
  UT_CHECK(total == 16 && twice == 0);

  /* overlap counts twice; a later triangle is on top */
  util::Vector<FixedTri> ov;
  ov.append(tri({0, 0}, {6 * S, 0}, {0, 6 * S}));
  ov.append(tri({0, 0}, {6 * S, 0}, {0, 6 * S}));
  const Coverage co = fill(ov, 8, 8);
  UT_CHECK(co.count_at(0, 0) == 2 && co.at(0, 0) == 1);

  /* zero area and skipped triangles cover nothing */
  util::Vector<FixedTri> z;
  z.append(tri({0, 0}, {6 * S, 6 * S}, {3 * S, 3 * S}));
  z.append(tri({0, 0}, {6 * S, 0}, {0, 6 * S}));
  z[1].skip = 1;
  const Coverage cz = fill(z, 8, 8);
  int any = 0;
  for (int i = 0; i < 64; i++) {
    any += cz.count[i];
  }
  UT_CHECK(any == 0);

  /* barycentric weights at a centre */
  double wts[3];
  UT_CHECK(barycentric(a[0], 0, 0, wts));
  UT_CHECK(std::fabs(wts[0] - 0.75) < 1e-15 && std::fabs(wts[1] - 0.125) < 1e-15 && std::fabs(wts[2] - 0.125) < 1e-15);

  /* triangles reaching far outside the grid */
  util::Vector<FixedTri> big;
  big.append(tri({-kFixedLimit, -kFixedLimit}, {kFixedLimit, -kFixedLimit}, {0, kFixedLimit}));
  const Coverage cbig = fill(big, 8, 8);
  int all = 0;
  for (int i = 0; i < 64; i++) {
    all += cbig.count[i] == 1;
  }
  UT_CHECK(all == 64);
}

void test_viewport()
{
  const Viewport vp(UvRect{-1.0, 2.0, 3.0, 4.0}, 16, 8);
  UT_CHECK(vp.to_fixed(-1.0, 4.0) == (Fixed2{0, 0}));
  UT_CHECK(vp.to_fixed(3.0, 2.0) == (Fixed2{16 * S, 8 * S}));
  UT_CHECK(vp.to_fixed(0.0, 3.0) == (Fixed2{4 * S, 4 * S}));
  /* rounding to the nearest unit, halves up */
  UT_CHECK(vp.to_fixed(-1.0 + 1.0 / 1024.0, 4.0).x == 1);
  UT_CHECK(vp.to_fixed(-1.0 + 1.0 / 2048.0, 4.0).x == 1);
  UT_CHECK(vp.to_fixed(-1.0 + 1.0 / 4096.0, 4.0).x == 0);
  /* the clamp, and NaN */
  UT_CHECK(vp.to_fixed(1e30, -1e30) == (Fixed2{kFixedLimit, kFixedLimit}));
  UT_CHECK(vp.to_fixed(-1e30, 1e30) == (Fixed2{-kFixedLimit, -kFixedLimit}));
  UT_CHECK(vp.to_fixed(std::nan(""), 0.0).x == -kFixedLimit);
  UT_CHECK(!(UvRect{0, 0, 0, 1}.valid()) && !(UvRect{0, 0, 1, std::nan("")}.valid()) && UvRect{}.valid());
  UT_CHECK(floor_div(-1, 256) == -1 && floor_div(-256, 256) == -1 && floor_div(255, 256) == 0 &&
           ceil_div(1, 256) == 1 && ceil_div(-255, 256) == 0);
}

void test_bands()
{
  /* a soup of overlapping triangles, more than one band, same at any count */
  litestl::test::SplitMix64 rng(7);
  util::Vector<FixedTri> soup;
  for (int i = 0; i < 3000; i++) {
    const int64_t x = rng.range(-10 * S, 210 * S), y = rng.range(-10 * S, 170 * S);
    soup.append(tri({x, y}, {x + rng.range(-20 * S, 20 * S), y + rng.range(-20 * S, 20 * S)},
                    {x + rng.range(-20 * S, 20 * S), y + rng.range(-20 * S, 20 * S)}));
  }
  Coverage ref;
  for (const int bands : {1, 2, 3, 8, 16}) {
    litestl::task::ScopedBandCount sb(bands);
    const Coverage c = fill(soup, 200, 160);
    if (bands == 1) {
      ref = c;
      continue;
    }
    UT_CHECK(memcmp(c.id.data(), ref.id.data(), size_t(c.id.size()) * 4) == 0 &&
             memcmp(c.count.data(), ref.count.data(), size_t(c.count.size())) == 0);
  }
}

void test_lines()
{
  const Rgba black{0, 0, 0, 255}, white{255, 255, 255, 255};
  /* horizontal, through centres: full coverage on row 2, x = 1..6 */
  Image img;
  img.reset(8, 5, white);
  draw_line(img, {1 * S + H, 2 * S + H}, {6 * S + H, 2 * S + H}, LineStyle{black});
  int dark = 0;
  for (int y = 0; y < 5; y++) {
    for (int x = 0; x < 8; x++) {
      const bool on = y == 2 && x >= 1 && x <= 6;
      dark += img.at(x, y) == (on ? black : white);
    }
  }
  UT_CHECK(dark == 40);
  /* half a pixel down: split 128 / 128 between rows 2 and 3 */
  img.reset(8, 5, white);
  draw_line(img, {1 * S + H, 3 * S}, {6 * S + H, 3 * S}, LineStyle{black});
  UT_CHECK(img.at(3, 2) == (Rgba{127, 127, 127, 255}) && img.at(3, 3) == (Rgba{127, 127, 127, 255}));
  /* steep diagonal through centres */
  img.reset(8, 8, white);
  draw_line(img, {1 * S + H, 1 * S + H}, {6 * S + H, 6 * S + H}, LineStyle{black});
  UT_CHECK(img.at(1, 1) == black && img.at(4, 4) == black && img.at(6, 6) == black && img.at(4, 5) == white);
  /* reversed endpoints draw the same pixels */
  Image rev;
  rev.reset(8, 8, white);
  draw_line(rev, {6 * S + H, 6 * S + H}, {1 * S + H, 1 * S + H}, LineStyle{black});
  UT_CHECK(rev.hash() == img.hash());
  /* dashes of 2: on, on, off, off, ... from the first endpoint */
  img.reset(10, 3, white);
  draw_line(img, {0 * S + H, 1 * S + H}, {9 * S + H, 1 * S + H}, LineStyle{black, 255, 2});
  const bool pattern = img.at(0, 1) == black && img.at(1, 1) == black && img.at(2, 1) == white &&
                       img.at(3, 1) == white && img.at(4, 1) == black;
  UT_CHECK(pattern);
  /* clipped and far endpoints: no crash, the visible part drawn */
  img.reset(8, 8, white);
  draw_line(img, {-kFixedLimit, 3 * S + H}, {kFixedLimit, 3 * S + H}, LineStyle{black});
  UT_CHECK(img.at(0, 3) == black && img.at(7, 3) == black);
  /* shorter than a pixel: the pixel at its midpoint */
  img.reset(8, 8, white);
  draw_line(img, {3 * S + 10, 3 * S + 10}, {3 * S + 40, 3 * S + 20}, LineStyle{black});
  UT_CHECK(img.at(3, 3) == black);
  /* alpha */
  img.reset(2, 2, white);
  img.blend(0, 0, black, 128);
  UT_CHECK(img.at(0, 0) == (Rgba{127, 127, 127, 255}));
  /* a square with a border */
  img.reset(8, 8, white);
  draw_square(img, {4 * S + 10, 4 * S + 10}, 2, Rgba{255, 0, 0, 255}, black);
  UT_CHECK(img.at(4, 4) == (Rgba{255, 0, 0, 255}) && img.at(2, 4) == black && img.at(6, 6) == black &&
           img.at(7, 7) == white);
}

void test_colormaps()
{
  UT_CHECK(viridis(0) == (Rgba{68, 1, 84, 255}) && viridis(255) == (Rgba{253, 231, 37, 255}));
  UT_CHECK(viridis(128) == (Rgba{33, 145, 140, 255}));
  /* Moreland's endpoints and white-ish middle */
  UT_CHECK(coolwarm(0) == (Rgba{59, 76, 192, 255}) && coolwarm(255) == (Rgba{180, 4, 38, 255}));
  UT_CHECK(coolwarm(127).r >= 218 && coolwarm(128).r >= 218 && coolwarm(128).g >= 218);
  const MetricRange r{0.0, 2.0, false};
  int c = 9;
  UT_CHECK(map_index(r, 0.0, &c) == 0 && c == 0);
  UT_CHECK(map_index(r, 2.0, &c) == 255 && c == 0);
  UT_CHECK(map_index(r, 1.0, &c) == 128 && c == 0);
  UT_CHECK(map_index(r, -0.1, &c) == 0 && c == -1);
  UT_CHECK(map_index(r, 5.0, &c) == 255 && c == 1);
  /* within kClampMarkerTol of the width (2^-19 here) of an end: the end's
   * entry, not clamped; just beyond it: clamped */
  UT_CHECK(kClampMarkerTol == 0x1p-20);
  UT_CHECK(map_index(r, -0x1p-19, &c) == 0 && c == 0);
  UT_CHECK(map_index(r, 2.0 + 0x1p-19, &c) == 255 && c == 0);
  UT_CHECK(map_index(r, std::nextafter(-0x1p-19, -1.0), &c) == 0 && c == -1);
  UT_CHECK(map_index(r, std::nextafter(2.0 + 0x1p-19, 3.0), &c) == 255 && c == 1);
  /* StretchL2's lower end: 1 - 1 ulp, an isometric chart's rounding */
  const MetricRange rs = metric_range(uv::Metric::StretchL2);
  UT_CHECK(map_index(rs, std::nextafter(1.0, 0.0), &c) == 0 && c == 0);
  /* diverging: 0 is the middle of Area's range */
  const MetricRange ra = metric_range(uv::Metric::Area);
  UT_CHECK(ra.diverging && map_index(ra, 0.0) == 128);
  for (int m = 0; m < uv::kMetricCount; m++) {
    const MetricRange mr = metric_range(uv::Metric(m));
    UT_CHECK(mr.hi > mr.lo && mr.diverging == (uv::Metric(m) == uv::Metric::Area));
  }
  /* no colour map entry is a reserved colour */
  for (int i = 0; i < 256; i++) {
    for (const Rgba res : {colour::kFlipped, colour::kZeroUv, colour::kMissingLight, colour::kMissingDark}) {
      UT_CHECK(!(viridis(i) == res) && !(coolwarm(i) == res));
    }
  }
  UT_CHECK(seam_colour(0.0) == (Rgba{0, 170, 0, 255}) && seam_colour(9.0) == (Rgba{255, 70, 0, 255}));
}

/* PNG chunks back to pixels: the zlib stream holds stored blocks only */
bool decode_stored_png(const util::Vector<uint8_t> &png, int &w, int &h, util::Vector<uint8_t> &rgba)
{
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  if (png.size() < 8 || memcmp(png.data(), sig, 8) != 0) {
    return false;
  }
  auto be32 = [&](int at) {
    return (uint32_t(png[at]) << 24) | (uint32_t(png[at + 1]) << 16) | (uint32_t(png[at + 2]) << 8) |
           uint32_t(png[at + 3]);
  };
  util::Vector<uint8_t> z;
  int at = 8;
  bool end = false;
  while (at + 12 <= png.size() && !end) {
    const int len = int(be32(at));
    const char *type = reinterpret_cast<const char *>(png.data() + at + 4);
    if (memcmp(type, "IHDR", 4) == 0) {
      w = int(be32(at + 8));
      h = int(be32(at + 12));
      if (png[at + 16] != 8 || png[at + 17] != 6) {
        return false;
      }
    }
    else if (memcmp(type, "IDAT", 4) == 0) {
      for (int i = 0; i < len; i++) {
        z.append(png[at + 8 + i]);
      }
    }
    else if (memcmp(type, "IEND", 4) == 0) {
      end = true;
    }
    at += 12 + len;
  }
  if (!end || z.size() < 6) {
    return false;
  }
  util::Vector<uint8_t> raw;
  int p = 2;
  for (;;) {
    const uint8_t hdr = z[p];
    const int len = int(z[p + 1]) | (int(z[p + 2]) << 8);
    p += 5;
    for (int i = 0; i < len; i++) {
      raw.append(z[p + i]);
    }
    p += len;
    if (hdr & 1) {
      break;
    }
  }
  if (raw.size() != h * (w * 4 + 1)) {
    return false;
  }
  rgba.clear();
  for (int y = 0; y < h; y++) {
    if (raw[y * (w * 4 + 1)] != 0) {
      return false;
    }
    for (int i = 0; i < w * 4; i++) {
      rgba.append(raw[y * (w * 4 + 1) + 1 + i]);
    }
  }
  return true;
}

void test_png()
{
  Image img;
  img.reset(13, 7, Rgba{10, 20, 30, 255});
  draw_line(img, {0, 0}, {13 * S, 7 * S}, LineStyle{Rgba{200, 0, 100, 255}});
  util::Vector<uint8_t> bytes;
  UT_CHECK(encode_png(img, bytes));
  int w = 0, h = 0;
  util::Vector<uint8_t> back;
  UT_CHECK(decode_stored_png(bytes, w, h, back));
  UT_CHECK(w == 13 && h == 7 && back.size() == img.px.size() &&
           memcmp(back.data(), img.px.data(), size_t(back.size())) == 0);
  Image empty;
  UT_CHECK(!encode_png(empty, bytes));
}

} // namespace

int main()
{
  test_basics();
  test_fans();
  test_grids();
  test_viewport();
  test_bands();
  test_lines();
  test_colormaps();
  test_png();
  return ut_test_end();
}
