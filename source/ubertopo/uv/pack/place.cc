/* Placement (place.h). */

#include "ubertopo/uv/pack/place.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace ubertopo::uv::packing {

namespace util = litestl::util;

namespace {

/* the longest run of clear bits in row @p y */
int32_t row_maxfree(const PageBits &p, int32_t y)
{
  int32_t best = 0, pos = 0;
  while (pos < p.res) {
    const int32_t z = p.next_clear(y, pos);
    if (z >= p.res) {
      break;
    }
    int32_t s = p.first_set(y, z, p.res);
    if (s < 0) {
      s = p.res;
    }
    best = std::max(best, s - z);
    pos = s;
  }
  return best;
}

void set_range(uint64_t *row, int32_t a, int32_t b)
{
  while (a < b) {
    const int32_t w = a >> 6, bit = a & 63;
    const int32_t n = std::min(64 - bit, b - a);
    const uint64_t m = (n == 64 ? ~0ull : ((1ull << n) - 1)) << bit;
    row[w] |= m;
    a += n;
  }
}

} // namespace

void PageBits::reset(int32_t r)
{
  res = r;
  words = (r + 63) >> 6;
  bits.resize(size_t(res) * size_t(words));
  std::fill(bits.data(), bits.data() + bits.size(), 0ull);
  maxfree.resize(size_t(res));
  std::fill(maxfree.data(), maxfree.data() + maxfree.size(), res);
  blockmax.resize(size_t((res + 63) >> 6));
  std::fill(blockmax.data(), blockmax.data() + blockmax.size(), res);
}

int32_t PageBits::first_set(int32_t y, int32_t a, int32_t b) const
{
  a = std::max(a, 0);
  b = std::min(b, res);
  if (y < 0 || y >= res || a >= b) {
    return -1;
  }
  const uint64_t *row = bits.data() + size_t(y) * size_t(words);
  int32_t w = a >> 6;
  uint64_t m = row[w] & (~0ull << (a & 63));
  while (true) {
    if (m) {
      const int32_t c = (w << 6) + std::countr_zero(m);
      return c < b ? c : -1;
    }
    if (++w > ((b - 1) >> 6)) {
      return -1;
    }
    m = row[w];
  }
}

int32_t PageBits::next_clear(int32_t y, int32_t c) const
{
  if (c >= res) {
    return res;
  }
  c = std::max(c, 0);
  const uint64_t *row = bits.data() + size_t(y) * size_t(words);
  int32_t w = c >> 6;
  uint64_t m = ~row[w] & (~0ull << (c & 63));
  while (true) {
    if (m) {
      return std::min(res, (w << 6) + int32_t(std::countr_zero(m)));
    }
    if (++w >= words) {
      return res;
    }
    m = ~row[w];
  }
}

void PageBits::stamp(const Mask &m, int32_t X, int32_t Y)
{
  const int32_t h = m.h();
  int32_t ylo = res, yhi = -1;
  for (int32_t r = 0; r < h; r++) {
    const int32_t y = m.y0 + r + Y;
    if (y < 0 || y >= res) {
      continue;
    }
    uint64_t *row = bits.data() + size_t(y) * size_t(words);
    bool any = false;
    for (const Run &x : m.row(r)) {
      const int32_t a = std::max(0, x.x0 + X), b = std::min(res, x.x1 + X);
      if (a < b) {
        set_range(row, a, b);
        any = true;
      }
    }
    if (any) {
      maxfree[y] = row_maxfree(*this, y);
      ylo = std::min(ylo, y);
      yhi = std::max(yhi, y);
    }
  }
  for (int32_t b = ylo >> 6; yhi >= 0 && b <= (yhi >> 6); b++) {
    int32_t mx = 0;
    for (int32_t y = b << 6; y < std::min(res, (b + 1) << 6); y++) {
      mx = std::max(mx, maxfree[y]);
    }
    blockmax[b] = mx;
  }
}

bool PageBits::hits(const Mask &m, int32_t X, int32_t Y) const
{
  const int32_t h = m.h();
  for (int32_t r = 0; r < h; r++) {
    const int32_t y = m.y0 + r + Y;
    if (y < 0 || y >= res) {
      continue;
    }
    for (const Run &x : m.row(r)) {
      if (first_set(y, x.x0 + X, x.x1 + X) >= 0) {
        return true;
      }
    }
  }
  return false;
}

bool find_first(const PageBits &page, const Mask &m, int32_t border, int32_t max_bottom, Pos &out)
{
  if (m.empty()) {
    return false;
  }
  const int32_t h = m.h(), R = page.res;
  const int32_t xlo = border - m.xmin, xhi = R - border - m.xmax;
  const int32_t ylo = border - m.y0, yhi = std::min(R - border - (m.y0 + h), max_bottom - m.y0);
  if (xlo > xhi || ylo > yhi) {
    return false;
  }
  const int32_t wr = m.y0 + m.widest_row; /* the widest run's row, before moving */
  int32_t Y = ylo, hot = 0;
  while (Y <= yhi) {
    const int32_t wy = wr + Y;
    if (page.blockmax[wy >> 6] < m.widest) {
      Y = (((wy >> 6) + 1) << 6) - wr;
      continue;
    }
    if (page.maxfree[wy] < m.widest) {
      Y++;
      continue;
    }
    int32_t X = xlo;
    while (X <= xhi) {
      bool hit = false;
      /* the row that collided last first (the order doesn't change the answer, only the time) */
      for (int32_t i = -1; i < h && !hit; i++) {
        const int32_t r = i < 0 ? hot : i;
        if (i == hot) {
          continue;
        }
        const int32_t y = m.y0 + r + Y;
        for (const Run &x : m.row(r)) {
          const int32_t c = page.first_set(y, x.x0 + X, x.x1 + X);
          if (c >= 0) {
            X = std::max(X + 1, page.next_clear(y, c) - x.x0);
            hit = true;
            hot = r;
            break;
          }
        }
      }
      if (!hit) {
        out = {X, Y};
        return true;
      }
    }
    Y++;
  }
  return false;
}

void Skyline::reset(int32_t lo_, int32_t hi_)
{
  lo = lo_;
  hi = hi_;
  segs.clear();
  segs.append({lo, lo, hi - lo});
}

bool Skyline::find(int32_t w, int32_t h, Pos &out) const
{
  bool found = false;
  for (int i = 0; i < int(segs.size()); i++) {
    const int32_t x = segs[i].x;
    if (x + w > hi) {
      break;
    }
    int32_t y = 0, covered = 0;
    for (int j = i; j < int(segs.size()) && covered < w; j++) {
      y = std::max(y, segs[j].y);
      covered = segs[j].x + segs[j].w - x;
    }
    if (y + h > hi) {
      continue;
    }
    if (!found || y < out.y || (y == out.y && x < out.x)) {
      out = {x, y};
      found = true;
    }
  }
  return found;
}

void Skyline::add(const Pos &p, int32_t w, int32_t h)
{
  util::Vector<Seg> next;
  const int32_t x1 = p.x + w;
  bool placed = false;
  for (const Seg &s : segs) {
    const int32_t sx1 = s.x + s.w;
    if (sx1 <= p.x) {
      next.append(s);
      continue;
    }
    if (s.x < p.x) {
      next.append({s.x, s.y, p.x - s.x});
    }
    if (!placed) {
      next.append({p.x, p.y + h, w});
      placed = true;
    }
    if (sx1 > x1) {
      const int32_t a = std::max(s.x, x1);
      next.append({a, s.y, sx1 - a});
    }
  }
  /* merge neighbours at one height */
  segs.clear();
  for (const Seg &s : next) {
    if (segs.size() && segs.last().y == s.y && segs.last().x + segs.last().w == s.x) {
      segs.last().w += s.w;
    }
    else {
      segs.append(s);
    }
  }
}

double2 min_area_rect_dir(std::span<const double2> pts)
{
  util::Vector<double2> p;
  for (const double2 &q : pts) {
    p.append(q);
  }
  std::sort(p.data(), p.data() + p.size(),
            [](const double2 &a, const double2 &b) { return a[0] != b[0] ? a[0] < b[0] : a[1] < b[1]; });
  const int n = int(p.size());
  if (n < 3) {
    return double2(1.0, 0.0);
  }
  auto cross = [](const double2 &o, const double2 &a, const double2 &b) {
    return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]);
  };
  util::Vector<double2> hull;
  hull.resize(size_t(2 * n));
  int k = 0;
  for (int i = 0; i < n; i++) {
    while (k >= 2 && cross(hull[k - 2], hull[k - 1], p[i]) <= 0.0) {
      k--;
    }
    hull[k++] = p[i];
  }
  for (int i = n - 2, t = k + 1; i >= 0; i--) {
    while (k >= t && cross(hull[k - 2], hull[k - 1], p[i]) <= 0.0) {
      k--;
    }
    hull[k++] = p[i];
  }
  const int m = k - 1; /* the last point repeats the first */
  if (m < 3) {
    return double2(1.0, 0.0);
  }
  double best = HUGE_VAL;
  double2 dir(1.0, 0.0);
  for (int i = 0; i < m; i++) {
    const double ex = hull[i + 1][0] - hull[i][0], ey = hull[i + 1][1] - hull[i][1];
    const double len = std::sqrt(ex * ex + ey * ey);
    if (!(len > 0.0)) {
      continue;
    }
    const double c = ex / len, s = ey / len;
    double ulo = HUGE_VAL, uhi = -HUGE_VAL, vlo = HUGE_VAL, vhi = -HUGE_VAL;
    for (int j = 0; j < m; j++) {
      const double u = c * hull[j][0] + s * hull[j][1], v = -s * hull[j][0] + c * hull[j][1];
      ulo = std::min(ulo, u);
      uhi = std::max(uhi, u);
      vlo = std::min(vlo, v);
      vhi = std::max(vhi, v);
    }
    const double area = (uhi - ulo) * (vhi - vlo);
    if (area < best) {
      best = area;
      dir = double2(c, s);
    }
  }
  return dir;
}

} // namespace ubertopo::uv::packing
