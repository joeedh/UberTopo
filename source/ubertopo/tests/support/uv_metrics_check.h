#pragma once

/* Helpers shared by the metric tests (test_uv_metrics*.cc, test_uv_overlap.cc):
 * UVs written from positions, a build-chart-measure wrapper, and a check that
 * no output of the metrics is NaN or infinite. */

#include <cmath>
#include <cstdint>
#include <cstdio>

#include "litestl/util/vector.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "uv_chart_check.h"

namespace ubertopo::test::uvm {

namespace util = litestl::util;
using litestl::math::double2;
using litestl::math::double3;
using litestl::math::float2;
using uv::ChartSet;
using uv::Metric;
using uv::MetricsReport;

/* layout "main" (made if missing) with UV f(position) at every corner */
template <typename F> UvTestLayout &uvs_from_positions(UvTestMesh &m, F &&f)
{
  UvTestLayout *l = nullptr;
  for (UvTestLayout &x : m.layouts) {
    if (std::string_view(x.name.c_str()) == "main") {
      l = &x;
    }
  }
  if (!l) {
    l = &m.layout("main");
  }
  l->uv.resize(int(m.corner_count()));
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    const uint32_t p = m.corner_vert[int(c)];
    l->uv[int(c)] = f(m.positions[int(p)], p);
  }
  return *l;
}

/* a built, charted and measured case */
template <geom::CoordType C> struct Measured {
  uvc::Case<C> kc;
  ChartSet cs;
  util::Vector<float2> uv;
  uv::UvGather gather;
  MetricsReport rep;
  bool ok = false;

  explicit Measured(const UvTestMesh &m, uv::ChartMode mode = uv::ChartMode::Islands,
                    const uv::MetricOptions &opt = {}, const geom::TileFrame &frame = {})
      : kc(m, frame)
  {
    if (!kc.ok) {
      return;
    }
    uv::ChartOptions co;
    co.mode = mode;
    if (kc.charts(cs, co) != uv::ChartBuildCode::Ok || !uvc::checked(kc, cs)) {
      fprintf(stderr, "Measured: charts failed\n");
      return;
    }
    if (!uv::gather_uvs(kc.k, "main", cs, uv, &gather)) {
      fprintf(stderr, "Measured: no layout\n");
      return;
    }
    ok = remeasure(opt);
  }
  bool remeasure(const uv::MetricOptions &opt)
  {
    return uv::measure(kc.k, cs, std::span<const float2>(uv.data(), size_t(uv.size())), opt, rep) ==
           uv::MeasureCode::Ok;
  }
  std::span<const float2> uvs() const
  {
    return {uv.data(), size_t(uv.size())};
  }
};

inline bool finite_stats(const uv::MetricStats &s)
{
  bool ok = std::isfinite(s.mean) && std::isfinite(s.p50) && std::isfinite(s.p95) && std::isfinite(s.p99) &&
            std::isfinite(s.max) && std::isfinite(s.weight);
  for (const double a : s.above) {
    ok = ok && std::isfinite(a) && a >= 0.0 && a <= 1.0;
  }
  return ok;
}

inline bool finite_counts(const uv::TriCounts &c)
{
  return std::isfinite(c.area3d) && std::isfinite(c.area_uv) && std::isfinite(c.flipped_area3d);
}

/* every double the metrics produced is finite, and a missing value is 0 */
inline uint32_t non_finite_outputs(const MetricsReport &r)
{
  uint32_t bad = 0;
  auto chk = [&](double v, const char *what, uint32_t i) {
    if (!std::isfinite(v)) {
      if (bad++ < 8) {
        fprintf(stderr, "non-finite %s at %u\n", what, i);
      }
    }
  };
  const uv::TriMetrics &T = r.tri;
  for (uint32_t t = 0; t < T.size(); t++) {
    chk(T.area3d[int(t)], "area3d", t);
    chk(T.area_uv[int(t)], "area_uv", t);
    chk(T.sigma1[int(t)], "sigma1", t);
    chk(T.sigma2[int(t)], "sigma2", t);
    for (const double e : T.corner_err[int(t)]) {
      chk(e, "corner_err", t);
    }
    for (int m = 0; m < uv::kMetricCount; m++) {
      const double v = T.value[size_t(m)][int(t)];
      chk(v, "value", t);
      if (!T.has(Metric(m), t) && v != 0.0) {
        if (bad++ < 8) {
          fprintf(stderr, "missing value not 0 at %u\n", t);
        }
      }
    }
  }
  for (uint32_t c = 0; c < uint32_t(r.chart.size()); c++) {
    const uv::ChartMetrics &cm = r.chart[int(c)];
    for (const uv::MetricStats &s : cm.stat) {
      bad += !finite_stats(s);
    }
    bad += !finite_counts(cm.counts);
    chk(cm.norm_scale, "norm_scale", c);
    chk(cm.stretch_l2, "stretch_l2", c);
    chk(cm.texel_density, "texel_density", c);
    chk(cm.pin_residual, "pin_residual", c);
  }
  for (const uv::MetricStats &s : r.layout.stat) {
    bad += !finite_stats(s);
  }
  bad += !finite_counts(r.layout.counts);
  for (const double v : {r.layout.stretch_l2, r.layout.texel_density_mean, r.layout.texel_density_cv,
                         r.layout.pin_residual, r.layout.seam_mean, r.layout.seam_max})
  {
    chk(v, "layout", 0);
  }
  for (const uv::SeamEdge &s : r.seams) {
    chk(s.len[0], "seam len", s.edge);
    chk(s.len[1], "seam len", s.edge);
    chk(s.log2_ratio, "seam ratio", s.edge);
  }
  return bad;
}

inline bool rel_near(double a, double b, double tol)
{
  return std::fabs(a - b) <= tol * (std::fabs(a) + std::fabs(b) + 1e-300);
}

} // namespace ubertopo::test::uvm
