/* Conservative coverage (raster.h). */

#include "ubertopo/uv/pack/raster.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::uv::packing {

namespace util = litestl::util;

namespace {

struct RowRun {
  int32_t y = 0;
  Run r;
};

/* builds @p out from row runs in any order: sorted by row and start, merged
 * where they overlap or touch */
void build_mask(util::Vector<RowRun> &rr, Mask &out)
{
  out.clear();
  if (rr.size() == 0) {
    return;
  }
  int32_t y0 = rr[0].y, y1 = rr[0].y;
  for (const RowRun &r : rr) {
    y0 = std::min(y0, r.y);
    y1 = std::max(y1, r.y);
  }
  /* counted into their rows, then sorted within each */
  util::Vector<uint32_t> at;
  at.resize(size_t(y1 - y0 + 2));
  std::fill(at.data(), at.data() + at.size(), 0u);
  for (const RowRun &r : rr) {
    at[r.y - y0 + 1]++;
  }
  for (int i = 1; i < int(at.size()); i++) {
    at[i] += at[i - 1];
  }
  util::Vector<Run> sorted;
  sorted.resize(rr.size());
  for (const RowRun &r : rr) {
    sorted[at[r.y - y0]++] = r.r;
  }
  out.y0 = y0;
  out.row_off.resize(size_t(y1 - y0 + 2));
  out.xmin = INT32_MAX;
  out.xmax = INT32_MIN;
  uint32_t k = 0;
  for (int32_t y = y0; y <= y1; y++) {
    out.row_off[y - y0] = uint32_t(out.runs.size());
    const int first = int(out.runs.size());
    const uint32_t end = at[y - y0]; /* the counting left each row's end */
    if (end - k > 1) {
      std::sort(sorted.data() + k, sorted.data() + end, [](const Run &a, const Run &b) { return a.x0 < b.x0; });
    }
    while (k < end) {
      const Run r = sorted[k++];
      if (r.x1 <= r.x0) {
        continue;
      }
      if (int(out.runs.size()) > first && r.x0 <= out.runs.last().x1) {
        out.runs.last().x1 = std::max(out.runs.last().x1, r.x1);
      }
      else {
        out.runs.append(r);
      }
    }
    for (int i = first; i < int(out.runs.size()); i++) {
      const Run &r = out.runs[i];
      const int32_t w = r.x1 - r.x0;
      out.pixels += uint64_t(w);
      out.xmin = std::min(out.xmin, r.x0);
      out.xmax = std::max(out.xmax, r.x1);
      if (w > out.widest) {
        out.widest = w;
        out.widest_row = y - y0;
      }
    }
  }
  out.row_off[y1 - y0 + 1] = uint32_t(out.runs.size());
}

/* the x extent of triangle (a, b, c) within y in [lo, hi] (lo <= hi, and the
 * triangle reaches into it) */
void x_extent(const double2 *v, double lo, double hi, double &xl, double &xr)
{
  xl = HUGE_VAL;
  xr = -HUGE_VAL;
  auto take = [&](double x) {
    xl = std::min(xl, x);
    xr = std::max(xr, x);
  };
  for (int i = 0; i < 3; i++) {
    const double2 &p = v[i], &q = v[(i + 1) % 3];
    if (p[1] >= lo && p[1] <= hi) {
      take(p[0]);
    }
    if (p[1] == q[1]) {
      continue;
    }
    const double ya = std::min(p[1], q[1]), yb = std::max(p[1], q[1]);
    for (const double y : {lo, hi}) {
      if (y > ya && y < yb) {
        take(p[0] + (y - p[1]) * (q[0] - p[0]) / (q[1] - p[1]));
      }
    }
  }
}

} // namespace

bool Mask::same_as(const Mask &o) const
{
  if (y0 != o.y0 || pixels != o.pixels || row_off.size() != o.row_off.size() || runs.size() != o.runs.size()) {
    return false;
  }
  for (int i = 0; i < int(row_off.size()); i++) {
    if (row_off[i] != o.row_off[i]) {
      return false;
    }
  }
  for (int i = 0; i < int(runs.size()); i++) {
    if (runs[i].x0 != o.runs[i].x0 || runs[i].x1 != o.runs[i].x1) {
      return false;
    }
  }
  return true;
}

void Mask::clear()
{
  y0 = 0;
  row_off.clear();
  runs.clear();
  xmin = xmax = widest = widest_row = 0;
  pixels = 0;
}

void raster_tris(std::span<const double2> pts, std::span<const std::array<uint32_t, 3>> tris, double e, Mask &out)
{
  util::Vector<RowRun> rr;
  for (const std::array<uint32_t, 3> &t : tris) {
    const double2 v[3] = {pts[t[0]], pts[t[1]], pts[t[2]]};
    const double ymin = std::min(v[0][1], std::min(v[1][1], v[2][1]));
    const double ymax = std::max(v[0][1], std::max(v[1][1], v[2][1]));
    /* rows j with ymax > j - e and ymin < j + 1 + e */
    const int32_t jlo = int32_t(std::floor(ymin - 1.0 - e)) + 1;
    const int32_t jhi = int32_t(std::ceil(ymax + e)) - 1;
    for (int32_t j = jlo; j <= jhi; j++) {
      const double lo = std::max(ymin, double(j) - e), hi = std::min(ymax, double(j) + 1.0 + e);
      if (lo > hi) {
        continue;
      }
      double xl, xr;
      x_extent(v, lo, hi, xl, xr);
      if (!(xl <= xr)) {
        continue;
      }
      /* pixels i with xr > i - e and xl < i + 1 + e */
      const int32_t ilo = int32_t(std::floor(xl - 1.0 - e)) + 1;
      const int32_t ihi = int32_t(std::ceil(xr + e)) - 1;
      if (ilo <= ihi) {
        rr.append({j, {ilo, ihi + 1}});
      }
    }
  }
  build_mask(rr, out);
}

void dilate(const Mask &in, int32_t p, Mask &out)
{
  util::Vector<RowRun> rr;
  const int32_t h = in.h();
  for (int32_t r = 0; r < h; r++) {
    for (const Run &x : in.row(r)) {
      for (int32_t d = -p; d <= p; d++) {
        rr.append({in.y0 + r + d, {x.x0 - p, x.x1 + p}});
      }
    }
  }
  build_mask(rr, out);
}

} // namespace ubertopo::uv::packing
