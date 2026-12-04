/* Metrics under §5.3's probes (plan 2026-12-02-uv-generation, W3), for
 * double, float and Lattice:
 *  - determinism: every output is the same, bit for bit, at 1, 2, 3, 8 and
 *    16 bands, on a grid of over 4096 triangles (several sum chunks) with
 *    random seams, flips and unset UVs, and on the same grid mirrored;
 *  - mirror symmetry: u -> -u negates every signed area exactly, so each
 *    chart that wasn't mirrored is (and the reverse), and every flag and value
 *    stays the same, bit for bit;
 *  - invariance: a power-of-two scale of the positions leaves every
 *    normalized value unchanged bit for bit and scales the raw sigmas
 *    exactly (double and float); axis permutations with sign changes,
 *    translations, and permuted positions, polygons and loop heads leave the
 *    layout's aggregates unchanged up to rounding;
 *  - speed and work: StageProbe's samples run in order, and see the
 *    allocator's bytes where the build counts them. */

#include <cmath>

#include "litestl/util/task.h"
#include "support/splitmix64.h"
#include "support/uv_metrics_check.h"
#include "support/uv_probe.h"
#include "ubertopo/uv/metrics/probe.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvm;
using litestl::test::SplitMix64;
using test::UvTestLayout;
using test::UvTestMesh;
using uv::ChartMode;
using uv::Normalization;

namespace {

template <typename V> bool same_vec(const V &a, const V &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), a.size() * sizeof(*a.data())) == 0);
}

/* an n by n grid with @p seam_pct % of its inner edges seams, UVs at the
 * positions plus a jitter per position (large on 3% of them, which flips
 * triangles), and 1% of the positions unset; @p mirror negates u */
UvTestMesh noisy_grid(uint32_t n, uint32_t seam_pct, bool mirror = false)
{
  UvTestMesh m;
  const test::uvc::Grid g = test::uvc::grid(m, n, n);
  SplitMix64 rng(0xde7e2u);
  UvTestLayout &l = m.layout("main");
  for (uint32_t y = 1; y < n; y++) {
    for (uint32_t x = 0; x < n; x++) {
      if (rng.below(100) < seam_pct) {
        l.seams.append({g.v(x, y), g.v(x + 1, y)});
      }
      if (rng.below(100) < seam_pct) {
        l.seams.append({g.v(y, x), g.v(y, x + 1)});
      }
    }
  }
  util::Vector<float2> at;
  for (uint32_t i = 0; i < uint32_t(m.positions.size()); i++) {
    const double3 &p = m.positions[int(i)];
    const uint64_t r = rng.below(100);
    const double j = r < 3 ? 1.5 : 0.1;
    const double dx = j * (double(rng.below(1001)) / 1000.0 - 0.5), dy = j * (double(rng.below(1001)) / 1000.0 - 0.5);
    const float u = float(p[0] + dx);
    at.append(rng.below(100) == 0 ? uv::unset_uv() : float2(mirror ? -u : u, float(p[1] + dy)));
  }
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    l.uv[int(c)] = at[int(m.corner_vert[int(c)])];
  }
  return m;
}

/* 60 by 60 (7200 triangles, many charts); and, for double, 130 by 130 with
 * no seams: one chart of 33800 triangles, whose sums take parallel_reduce */
template <geom::CoordType C> void test_thread_counts(uint32_t n, uint32_t seam_pct, bool mirror = false)
{
  const UvTestMesh m = noisy_grid(n, seam_pct, mirror);
  util::Vector<MetricsReport> reps;
  for (const int bands : {1, 2, 3, 8, 16}) {
    litestl::task::ScopedBandCount sb(bands);
    Measured<C> r(m, ChartMode::Seams);
    UT_CHECK(r.ok && r.rep.tri.size() == 2 * n * n);
    if (!r.ok) {
      return;
    }
    if (bands == 1) {
      const uv::TriCounts &cnt = r.rep.layout.counts;
      UT_CHECK(cnt.flipped > 0 && cnt.unset > 0 && non_finite_outputs(r.rep) == 0);
      UT_CHECK((r.cs.chart_count() > 1) == (seam_pct > 0));
      UT_CHECK((r.rep.layout.charts_mirrored > 0) == mirror);
    }
    reps.append(std::move(r.rep));
  }
  for (int i = 1; i < reps.size(); i++) {
    UT_CHECK(reps[i].same_as(reps[0]));
  }
}

/* a 6 by 6 grid of triangle pairs on a tilted plane, with UV a fixed shear
 * and stretch of (x, y): every triangle has the same singular values. The
 * faces are triangles so that T(f) is the same under every probe (a quad's
 * diagonal could change with the axes, and AngleError with it) */
UvTestMesh tilted()
{
  UvTestMesh m;
  const uint32_t n = 6;
  for (uint32_t y = 0; y <= n; y++) {
    for (uint32_t x = 0; x <= n; x++) {
      m.vertex(double(x), double(y), 0.5 * x + 0.25 * y);
    }
  }
  for (uint32_t y = 0; y < n; y++) {
    for (uint32_t x = 0; x < n; x++) {
      const uint32_t a = y * (n + 1) + x, b = a + 1, c = a + n + 2, d = a + n + 1;
      m.polygon({{a, b, c}});
      m.polygon({{a, c, d}});
    }
  }
  uvs_from_positions(m, [](const double3 &p, uint32_t) {
    return float2(float(1.5 * p[0] + 0.5 * p[1]), float(0.75 * p[1]));
  });
  return m;
}

bool stats_close(const uv::MetricStats &a, const uv::MetricStats &b)
{
  const double t = 1e-9;
  bool ok = a.count == b.count && a.missing == b.missing && rel_near(a.mean, b.mean, t) &&
            rel_near(a.p50, b.p50, t) && rel_near(a.p95, b.p95, t) && rel_near(a.p99, b.p99, t) &&
            rel_near(a.max, b.max, t) && rel_near(a.weight, b.weight, t);
  for (int j = 0; j < uv::kThresholds; j++) {
    ok = ok && a.above[j] == b.above[j];
  }
  return ok;
}

bool layout_close(const uv::LayoutMetrics &a, const uv::LayoutMetrics &b)
{
  bool ok = a.counts.tris == b.counts.tris && a.counts.flipped == b.counts.flipped && a.charts == b.charts &&
            a.charts_injective == b.charts_injective && rel_near(a.stretch_l2, b.stretch_l2, 1e-9) &&
            rel_near(a.counts.area3d, b.counts.area3d, 1e-9) && rel_near(a.counts.area_uv, b.counts.area_uv, 1e-9);
  for (int m = 0; m < uv::kMetricCount; m++) {
    if (!stats_close(a.stat[m], b.stat[m])) {
      fprintf(stderr, "  %s: mean %.17g / %.17g max %.17g / %.17g above %g %g %g / %g %g %g count %u / %u\n",
              uv::metric_name(Metric(m)), a.stat[m].mean, b.stat[m].mean, a.stat[m].max, b.stat[m].max,
              a.stat[m].above[0], a.stat[m].above[1], a.stat[m].above[2], b.stat[m].above[0], b.stat[m].above[1],
              b.stat[m].above[2], a.stat[m].count, b.stat[m].count);
      ok = false;
    }
  }
  return ok;
}

template <geom::CoordType C> void test_invariance()
{
  const UvTestMesh base = tilted();
  Measured<C> b(base);
  UT_CHECK(b.ok && b.cs.chart_count() == 1 && b.rep.layout.counts.flipped == 0);
  if (!b.ok) {
    return;
  }
  /* the metrics are constant, so the grid really tests aggregation */
  UT_CHECK(b.rep.layout.stat[int(Metric::Angle)].max > 0.5);

  if constexpr (!std::is_same_v<C, geom::Lattice>) {
    for (const int k : {-20, -7, 5, 20}) {
      Measured<C> s(test::uvprobe::scaled_pow2(base, k));
      UT_CHECK(s.ok);
      if (!s.ok) {
        continue;
      }
      bool same = same_vec(s.rep.tri.flags, b.rep.tri.flags) && same_vec(s.rep.tri.valid, b.rep.tri.valid) &&
                  same_vec(s.rep.tri.corner_err, b.rep.tri.corner_err);
      for (int m = 0; m < uv::kMetricCount; m++) {
        same = same && same_vec(s.rep.tri.value[size_t(m)], b.rep.tri.value[size_t(m)]);
      }
      UT_CHECK(same);
      for (uint32_t t = 0; t < b.rep.tri.size(); t++) {
        UT_CHECK(s.rep.tri.sigma1[int(t)] == std::ldexp(b.rep.tri.sigma1[int(t)], -k));
        UT_CHECK(s.rep.tri.area3d[int(t)] == std::ldexp(b.rep.tri.area3d[int(t)], 2 * k));
      }
      UT_CHECK(s.rep.chart[0].norm_scale == std::ldexp(b.rep.chart[0].norm_scale, k));
    }
  }
  struct Probe {
    const char *name;
    UvTestMesh m;
  };
  util::Vector<Probe> probes;
  probes.append(Probe{"axes", test::uvprobe::permuted_axes(base, {2, 0, 1}, {1, -1, 1})});
  probes.append(Probe{"mirror", test::uvprobe::permuted_axes(base, {1, 0, 2}, {1, 1, 1})});
  probes.append(Probe{"translate", test::uvprobe::translated(base, double3(1024.0, -2048.0, 512.0))});
  probes.append(Probe{"positions", test::uvprobe::permuted_positions(base, 11)});
  probes.append(Probe{"polygons", test::uvprobe::permuted_polygons(base, 12)});
  probes.append(Probe{"loop heads", test::uvprobe::rotated_loop_heads(base, 13)});
  for (const Probe &p : probes) {
    Measured<C> r(p.m);
    UT_CHECK(r.ok);
    if (!r.ok) {
      continue;
    }
    const bool ok = layout_close(r.rep.layout, b.rep.layout);
    UT_CHECK(ok);
    if (!ok) {
      fprintf(stderr, "probe %s: angle mean %.17g vs %.17g, flipped %u\n", p.name,
              r.rep.layout.stat[int(Metric::Angle)].mean, b.rep.layout.stat[int(Metric::Angle)].mean,
              r.rep.layout.counts.flipped);
    }
  }
}

/* u -> -u (float negation, exact) negates every A_uv and every chart's sum
 * exactly. A chart whose sum is clear of the margin changes its mirrored
 * flag, and keeps its flags and values bit for bit: the triangles against
 * its orientation are the same ones. */
template <geom::CoordType C> void test_mirror_symmetry(uint32_t n, uint32_t seam_pct)
{
  Measured<C> a(noisy_grid(n, seam_pct, false), ChartMode::Seams);
  Measured<C> b(noisy_grid(n, seam_pct, true), ChartMode::Seams);
  UT_CHECK(a.ok && b.ok && a.cs.chart_count() == b.cs.chart_count());
  if (!a.ok || !b.ok || a.cs.chart_count() != b.cs.chart_count()) {
    return;
  }
  const uv::TriMetrics &A = a.rep.tri, &B = b.rep.tri;
  uint32_t charts = 0, bad = 0;
  for (uint32_t c = 0; c < a.cs.chart_count(); c++) {
    const uv::ChartMetrics &ca = a.rep.chart[int(c)], &cb = b.rep.chart[int(c)];
    bad += cb.area_uv_signed != -ca.area_uv_signed;
    if (!uv::mirrored_rule(ca.area_uv_signed, ca.counts.area_uv) &&
        !uv::mirrored_rule(-ca.area_uv_signed, ca.counts.area_uv))
    {
      continue; /* within the margin: not mirrored either way */
    }
    charts++;
    bad += ca.mirrored == cb.mirrored;
    bad += ca.counts.flipped != cb.counts.flipped || ca.injective != cb.injective;
    const uv::ChartView v = a.cs.chart(c);
    for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
      bad += A.flags[int(t)] != B.flags[int(t)] || A.valid[int(t)] != B.valid[int(t)];
      for (int m = 0; m < uv::kMetricCount; m++) {
        bad += memcmp(&A.value[size_t(m)][int(t)], &B.value[size_t(m)][int(t)], sizeof(double)) != 0;
      }
    }
  }
  UT_CHECK(bad == 0 && charts > 0);
  UT_CHECK(a.rep.layout.counts.flipped > 0 && a.rep.layout.counts.flipped == b.rep.layout.counts.flipped);
  UT_CHECK(b.rep.layout.charts_mirrored > a.rep.layout.charts_mirrored);
  if (bad) {
    fprintf(stderr, "mirror symmetry: %u differences over %u charts\n", bad, charts);
  }
}

void test_stage_probe()
{
  uv::StageProbe probe;
  util::Vector<double> big;
  probe.mark("start");
  big.resize(1 << 20);
  probe.mark("allocated");
  const UvTestMesh m = tilted();
  Measured<double> r(m);
  probe.mark("measured");
  const auto s = probe.samples();
  UT_CHECK(r.ok && s.size() == 3 && std::string_view(s[1].stage) == "allocated");
  UT_CHECK(s[0].ns <= s[1].ns && s[1].ns <= s[2].ns);
  if (uv::StageProbe::bytes_in_use() >= 0) {
    UT_CHECK(s[1].bytes >= s[0].bytes + int64_t(sizeof(double) << 20));
  }
  else {
    UT_CHECK(s[0].bytes == -1 && s[2].bytes == -1);
  }
}

template <geom::CoordType C> void run()
{
  test_thread_counts<C>(60, 30);
  test_thread_counts<C>(60, 30, true);
  test_mirror_symmetry<C>(40, 30);
  if constexpr (std::is_same_v<C, double>) {
    test_thread_counts<C>(130, 0);
  }
  test_invariance<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  test_stage_probe();
  return ut_test_end();
}
