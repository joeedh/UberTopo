/* The packing report and its check (report.h). */

#include "ubertopo/uv/pack/report.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/pack/pack.h"
#include "ubertopo/uv/pack/place.h"
#include "ubertopo/uv/pack/raster.h"

namespace ubertopo::uv {

namespace util = litestl::util;
using litestl::math::double2;
using litestl::math::float2;
using packing::Mask;
using packing::PageBits;

namespace {

struct OnPage {
  uint32_t page = 0, chart = 0;
};

double uv_area(const ChartSet &cs, std::span<const float2> uv, uint32_t c)
{
  const ChartView v = cs.chart(c);
  double a = 0.0;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    const double2 p(uv[tv[0]][0], uv[tv[0]][1]), q(uv[tv[1]][0], uv[tv[1]][1]), r(uv[tv[2]][0], uv[tv[2]][1]);
    a += 0.5 * std::fabs((q[0] - p[0]) * (r[1] - p[1]) - (q[1] - p[1]) * (r[0] - p[0]));
  }
  return a;
}

} // namespace

void measure_pack(const ChartSet &cs, std::span<const float2> uv_in, const PackOptions &opt, const PackResult &res,
                  PackCheck &out)
{
  out = PackCheck();
  const std::span<const float2> uv(res.uv.data(), res.uv.size());
  const uint32_t nc = cs.chart_count();
  if (uv.size() != cs.uv_count() || res.report.chart.size() != nc) {
    return;
  }
  const bool udim = opt.udim();
  const int32_t R = int32_t(std::clamp<uint32_t>(opt.resolution, 1, kPackMaxResolution));
  const int32_t pad = int32_t(std::ceil(std::max(0.0, opt.padding_texels())));
  const int32_t border = (pad + 1) / 2;
  const double e = opt.e_check();
  /* each placed chart's page and texel offset */
  util::Vector<OnPage> on;
  util::Vector<double2> origin;
  origin.resize(nc);
  for (uint32_t c = 0; c < nc; c++) {
    if (!pack_placed(res.report.chart[int(c)].status)) {
      continue;
    }
    const ChartView v = cs.chart(c);
    double2 lo(HUGE_VAL, HUGE_VAL), hi(-HUGE_VAL, -HUGE_VAL);
    for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
      lo = double2(std::min(lo[0], double(uv[u][0])), std::min(lo[1], double(uv[u][1])));
      hi = double2(std::max(hi[0], double(uv[u][0])), std::max(hi[1], double(uv[u][1])));
    }
    uint32_t page = 0;
    double2 o(0.0, 0.0);
    if (udim) {
      const double tu = std::floor(lo[0]), tv = std::floor(lo[1]);
      if (std::floor(hi[0]) != tu || std::floor(hi[1]) != tv || tu < 0.0 || tu >= 10.0 || tv < 0.0) {
        out.straddling++;
        out.padding_violations++;
        continue;
      }
      page = uint32_t(tu + 10.0 * tv);
      o = double2(tu, tv);
    }
    else {
      page = res.chart_page[int(c)];
      if (lo[0] < 0.0 || lo[1] < 0.0 || hi[0] > 1.0 || hi[1] > 1.0) {
        out.straddling++;
        out.padding_violations++;
        continue;
      }
    }
    origin[int(c)] = o;
    on.append({page, c});
  }
  std::sort(on.data(), on.data() + on.size(),
            [](const OnPage &a, const OnPage &b) { return a.page != b.page ? a.page < b.page : a.chart < b.chart; });
  PageBits bits;
  util::Vector<double2> pts;
  util::Vector<std::array<uint32_t, 3>> tris;
  double area = 0.0;
  int32_t min_dist = -1; /* Chebyshev distance, pixels */
  for (int i = 0; i < int(on.size());) {
    const uint32_t page = on[i].page;
    out.pages++;
    bits.reset(R);
    uint32_t group0 = 0;
    bool mixed = false, have_group = false;
    for (; i < int(on.size()) && on[i].page == page; i++) {
      const uint32_t c = on[i].chart;
      const ChartView v = cs.chart(c);
      pts.clear();
      tris.clear();
      for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
        pts.append(double2((double(uv[u][0]) - origin[int(c)][0]) * R, (double(uv[u][1]) - origin[int(c)][1]) * R));
      }
      for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
        const auto &tv = cs.judge.verts[int(t)];
        tris.append({tv[0] - v.uv_begin, tv[1] - v.uv_begin, tv[2] - v.uv_begin});
      }
      area += uv_area(cs, uv, c);
      Mask m;
      packing::raster_tris(std::span<const double2>(pts.data(), pts.size()),
                        std::span<const std::array<uint32_t, 3>>(tris.data(), tris.size()), e, m);
      bool bad = m.xmin < border || m.xmax > R - border || m.y0 < border || m.y0 + m.h() > R - border;
      /* the smallest r <= pad + 1 at which m dilated by r meets an earlier chart */
      int32_t r_hit = -1;
      if (bits.hits(m, 0, 0)) {
        r_hit = 0;
      }
      else {
        Mask d;
        packing::dilate(m, pad + 1, d);
        if (bits.hits(d, 0, 0)) {
          int32_t lo = 0, hi = pad + 1; /* lo misses, hi hits */
          while (hi - lo > 1) {
            const int32_t mid = (lo + hi) / 2;
            packing::dilate(m, mid, d);
            (bits.hits(d, 0, 0) ? hi : lo) = mid;
          }
          r_hit = hi;
        }
      }
      if (r_hit >= 0) {
        min_dist = min_dist < 0 ? r_hit : std::min(min_dist, r_hit);
        bad = bad || r_hit <= pad;
      }
      out.padding_violations += bad;
      bits.stamp(m, 0, 0);
      for (const uint32_t f : cs.chart_faces(c)) {
        const uint32_t g = f < opt.face_group.size() ? opt.face_group[f] : 0u;
        if (!have_group) {
          group0 = g;
          have_group = true;
        }
        mixed = mixed || g != group0;
      }
    }
    out.mixed_pages += mixed;
  }
  out.min_gap = min_dist < 0 ? -1 : std::max(0, min_dist - 1);
  out.waste = out.pages ? 1.0 - area / double(out.pages) : 0.0;
  /* pinned charts: same area, only translated */
  for (uint32_t c = 0; c < nc; c++) {
    const PackChart &pc = res.report.chart[int(c)];
    if (!pc.pinned || !pack_placed(pc.status) || c >= cs.chart_count()) {
      continue;
    }
    const ChartView v = cs.chart(c);
    const double a0 = uv_area(cs, uv_in, c), a1 = uv_area(cs, uv, c);
    bool rescaled = !(std::fabs(a1 - a0) <= 0x1p-16 * a0);
    double diam = 0.0, moved = 0.0;
    const float2 &f0 = uv_in[v.uv_begin], &g0 = uv[v.uv_begin];
    for (uint32_t u = v.uv_begin; u < v.uv_end; u++) {
      const double ix = double(uv_in[u][0]) - f0[0], iy = double(uv_in[u][1]) - f0[1];
      const double ox = double(uv[u][0]) - g0[0], oy = double(uv[u][1]) - g0[1];
      diam = std::max(diam, std::sqrt(ix * ix + iy * iy));
      moved = std::max(moved, std::sqrt((ox - ix) * (ox - ix) + (oy - iy) * (oy - iy)));
    }
    rescaled = rescaled || moved > 0x1p-16 * diam;
    out.pinned_rescaled += rescaled;
  }
}

void format_pack_report(const PackReport &r, util::string &out)
{
  char buf[256];
  snprintf(buf, sizeof(buf),
           "pack: %u pages, density %.6g texels/unit, padding %g, %u trials, placed %u (pinned %u), zero area %u, "
           "shrunk %u, overflow %u, waste %.4f, texel cv %.3g, quant %.3g texel, %.3f s\n",
           uint32_t(r.page.size()), r.density, r.padding, r.trials, r.placed, r.pinned, r.zero_area, r.shrunk,
           r.overflow, r.waste, r.texel_cv, r.texel_quant, r.secs);
  out += buf;
  for (const PackPage &p : r.page) {
    snprintf(buf, sizeof(buf), "  page %u (udim %u, group %u): %u charts, occupancy %.4f, %u texels\n", p.number,
             p.udim, p.group, p.charts, p.occupancy, p.resolution);
    out += buf;
  }
}

} // namespace ubertopo::uv
