/* Layout metrics (plan 2026-12-02-uv-generation §5.1, §5.2, W3), through
 * ChartSet and measure(), for double, float and Lattice:
 *  - analytic maps: affine maps with known sigma on a grid (raw and
 *    normalized, aggregates and threshold fractions), the percentiles by
 *    area on a strip with one stretched cell (W19, mutant M29), a cylinder unrolled
 *    (isometric), exp on an annulus sector (conformal: MIPS near 2);
 *  - near-degenerate triangles keep their sigma2;
 *  - unset, faulty and mismatched UVs, a degenerate 3-D frame and a chart
 *    zero in UV (K7) are flagged and counted, never NaN;
 *  - pins (residual, and the default normalization of a pinned chart), seam
 *    length ratios, and the comparison with a reference;
 *  - mirrored charts: a chart reversed as a whole has no flips and can be
 *    injective; flips are counted against the chart's orientation, inside a
 *    positive chart and inside a mirrored one; a chart whose signed area sums
 *    to 0 isn't mirrored. */

#include <cmath>
#include <limits>

#include "support/uv_metrics_check.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvm;
using test::UvTestLayout;
using test::UvTestMesh;
using uv::ChartMode;
using uv::Normalization;

namespace {

namespace tf = uv::tri_flag;

constexpr float kInf = std::numeric_limits<float>::infinity();
constexpr double kPi = 3.14159265358979323846;

uv::MetricOptions with_norm(Normalization n)
{
  uv::MetricOptions o;
  o.norm = n;
  return o;
}

/* an n by n grid of unit quads with UV A (x, y) + t */
UvTestMesh affine_grid(uint32_t n, double a, double b, double c, double d, double tx = 0.0, double ty = 0.0)
{
  UvTestMesh m;
  test::uvc::grid(m, n, n);
  uvs_from_positions(m, [&](const double3 &p, uint32_t) {
    return float2(float(a * p[0] + b * p[1] + tx), float(c * p[0] + d * p[1] + ty));
  });
  return m;
}

template <geom::CoordType C> void test_affine()
{
  const double phi = (1.0 + std::sqrt(5.0)) / 2.0;
  struct Map {
    const char *name;
    double a, b, c, d, s1, s2;
  };
  const Map maps[] = {
      {"identity", 1, 0, 0, 1, 1, 1},  {"scale 2", 2, 0, 0, 2, 2, 2},  {"aniso", 2, 0, 0, 0.5, 2, 0.5},
      {"shear", 1, 1, 0, 1, phi, 1 / phi}, {"rotate", 0, -1, 1, 0, 1, 1}, {"reflect", -1, 0, 0, 1, 1, -1},
  };
  for (const Map &mp : maps) {
    const UvTestMesh m = affine_grid(4, mp.a, mp.b, mp.c, mp.d, 0.5, 0.25);
    Measured<C> raw(m, ChartMode::Islands, with_norm(Normalization::Raw));
    UT_CHECK(raw.ok && raw.cs.chart_count() == 1 && raw.rep.tri.size() == 32);
    if (!raw.ok) {
      continue;
    }
    UT_CHECK(non_finite_outputs(raw.rep) == 0);
    const uv::TriMetrics &T = raw.rep.tri;
    uint32_t bad = 0;
    for (uint32_t t = 0; t < T.size(); t++) {
      const bool ok = rel_near(T.sigma1[int(t)], mp.s1, 1e-14) && rel_near(T.sigma2[int(t)], mp.s2, 1e-14) &&
                      T.flags[int(t)] == 0 && T.valid[int(t)] == uv::kAllMetrics &&
                      T.area3d[int(t)] == 0.5;
      bad += !ok;
    }
    UT_CHECK(bad == 0);
    if (bad) {
      fprintf(stderr, "%s: %u triangles off (sigma %.17g %.17g)\n", mp.name, bad, T.sigma1[0], T.sigma2[0]);
    }
    const uv::ChartMetrics &cm = raw.rep.chart[0];
    const uv::LayoutMetrics &L = raw.rep.layout;
    /* a constant metric: every aggregate is that constant */
    const double angle = std::log2(mp.s1 / std::fabs(mp.s2));
    const uv::MetricStats &sa = cm.stat[int(Metric::Angle)];
    UT_CHECK(sa.count == 32 && sa.missing == 0 && sa.weight == 16.0);
    UT_CHECK(std::fabs(sa.mean - angle) < 1e-13 && std::fabs(sa.p50 - angle) < 1e-13 &&
             std::fabs(sa.p99 - angle) < 1e-13 && std::fabs(sa.max - angle) < 1e-13);
    /* the area fraction above each threshold is 0 or 1 */
    const uv::Thresholds all_thr = uv::default_thresholds();
    const auto &thr = all_thr[int(Metric::Angle)];
    for (int j = 0; j < uv::kThresholds; j++) {
      UT_CHECK(sa.above[j] == (angle > thr[size_t(j)] + 1e-12 ? 1.0 : 0.0) || std::fabs(angle - thr[size_t(j)]) < 1e-9);
    }
    UT_CHECK(std::fabs(cm.stat[int(Metric::Area)].mean - std::fabs(std::log2(mp.s1 * std::fabs(mp.s2)))) < 1e-13);
    UT_CHECK(rel_near(cm.stretch_l2, std::sqrt(0.5 * (1 / (mp.s1 * mp.s1) + 1 / (mp.s2 * mp.s2))), 1e-13));
    UT_CHECK(rel_near(cm.texel_density, std::sqrt(mp.s1 * std::fabs(mp.s2)), 1e-14));
    UT_CHECK(cm.normalized == 0 && cm.norm_scale == 1.0);
    UT_CHECK(cm.counts.tris == 32 && cm.counts.area3d == 16.0 && rel_near(cm.counts.area_uv, 16 * mp.s1 * std::fabs(mp.s2), 1e-14));
    /* the reflection mirrors the chart as a whole: not a flip, and still
     * injective; Arap takes sigma2 with the chart's sign */
    UT_CHECK(cm.counts.flipped == 0 && cm.counts.flipped_area3d == 0.0);
    UT_CHECK(cm.mirrored == (mp.s2 < 0) && rel_near(cm.area_uv_signed, 16 * mp.s1 * mp.s2, 1e-14));
    UT_CHECK(cm.injective == 1 && cm.self_cross == 0 && cm.self_touch == 0);
    UT_CHECK(std::fabs(T.get(Metric::Arap, 0) - ((mp.s1 - 1) * (mp.s1 - 1) + (std::fabs(mp.s2) - 1) * (std::fabs(mp.s2) - 1))) < 1e-13);
    UT_CHECK(L.charts == 1 && L.charts_injective == 1 && L.charts_mirrored == (mp.s2 < 0 ? 1u : 0u) &&
             L.stat[int(Metric::Angle)].count == 32);
    UT_CHECK(rel_near(L.stretch_l2, cm.stretch_l2, 1e-15) && L.texel_density_cv == 0.0);
    UT_CHECK(L.seams == 0 && raw.rep.seams.size() == 0);

    /* normalized: the chart is scaled by 1 / sqrt(s1 |s2|) */
    Measured<C> nrm(m, ChartMode::Islands, with_norm(Normalization::Normalized));
    UT_CHECK(nrm.ok);
    if (!nrm.ok) {
      continue;
    }
    const double k = 1.0 / std::sqrt(mp.s1 * std::fabs(mp.s2));
    UT_CHECK(nrm.rep.chart[0].normalized == 1 && rel_near(nrm.rep.chart[0].norm_scale, k, 1e-15));
    const uv::TriMetrics &N = nrm.rep.tri;
    /* raw sigmas stay raw; the values carry the scale */
    UT_CHECK(rel_near(N.sigma1[0], mp.s1, 1e-14));
    UT_CHECK(std::fabs(N.get(Metric::Area, 0)) < 1e-13);
    UT_CHECK(rel_near(N.get(Metric::StretchLinf, 0), 1.0 / (std::fabs(mp.s2) * k), 1e-13));
    UT_CHECK(std::fabs(N.get(Metric::Angle, 0) - angle) < 1e-13);
    /* Default is normalized for an unpinned chart */
    Measured<C> def(m, ChartMode::Islands);
    UT_CHECK(def.ok && def.rep.same_as(nrm.rep));
  }
}

/* a closed cylinder of radius r, n segments and rows of height h, with UV =
 * (chord length along the polygon, z): an isometry of the faceted surface.
 * Islands mode cuts it where u jumps from n chords back to 0. */
UvTestMesh cylinder(uint32_t n, uint32_t rows, double r, double h)
{
  UvTestMesh m;
  for (uint32_t j = 0; j <= rows; j++) {
    for (uint32_t i = 0; i < n; i++) {
      const double t = 2 * kPi * double(i) / double(n);
      m.vertex(r * std::cos(t), r * std::sin(t), h * double(j));
    }
  }
  auto v = [&](uint32_t i, uint32_t j) { return j * n + i % n; };
  const double chord = 2 * r * std::sin(kPi / double(n));
  util::Vector<std::array<float2, 4>> quv;
  for (uint32_t j = 0; j < rows; j++) {
    for (uint32_t i = 0; i < n; i++) {
      m.polygon({{v(i, j), v(i + 1, j), v(i + 1, j + 1), v(i, j + 1)}});
      const float u0 = float(chord * double(i)), u1 = float(chord * double(i + 1));
      const float z0 = float(h * double(j)), z1 = float(h * double(j + 1));
      quv.append({float2(u0, z0), float2(u1, z0), float2(u1, z1), float2(u0, z1)});
    }
  }
  UvTestLayout &l = m.layout("main");
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    for (uint32_t k = 0; k < 4; k++) {
      l.uv[int(m.corner(p, 0, k))] = quv[int(p)][k];
    }
  }
  return m;
}

/* a 12 x 1 strip whose last cell is stretched 2x along u: that cell (1/12
 * of the area) has angle distortion 1, the rest 0; p50 and p90 are 0, p95
 * and p99 are 1 */
template <geom::CoordType C> void test_percentiles()
{
  UvTestMesh m;
  test::uvc::grid(m, 12, 1);
  uvs_from_positions(m, [](const double3 &p, uint32_t) {
    const double u = p[0] <= 11.0 ? p[0] : 11.0 + 2.0 * (p[0] - 11.0);
    return float2(float(u), float(p[1]));
  });
  Measured<C> r(m, ChartMode::Islands, with_norm(Normalization::Raw));
  UT_CHECK(r.ok && r.cs.chart_count() == 1);
  if (!r.ok) {
    return;
  }
  const uv::MetricStats &sa = r.rep.chart[0].stat[int(Metric::Angle)];
  if (!(sa.p50 < 1e-9 && std::fabs(sa.p95 - 1.0) < 1e-9 && std::fabs(sa.p99 - 1.0) < 1e-9)) {
    fprintf(stderr, "percentiles: p50 %.17g p95 %.17g p99 %.17g\n", sa.p50, sa.p95, sa.p99);
  }
  UT_CHECK(sa.p50 < 1e-9 && std::fabs(sa.p95 - 1.0) < 1e-9 && std::fabs(sa.p99 - 1.0) < 1e-9);
}

template <geom::CoordType C> void test_cylinder()
{
  const UvTestMesh m = cylinder(32, 4, 64.0, 8.0);
  Measured<C> r(m, ChartMode::Islands, with_norm(Normalization::Raw));
  UT_CHECK(r.ok && r.cs.chart_count() == 1);
  if (!r.ok) {
    return;
  }
  UT_CHECK(r.cs.info[0].cls == uv::ChartClass::Disk);
  UT_CHECK(non_finite_outputs(r.rep) == 0);
  const uv::LayoutMetrics &L = r.rep.layout;
  /* float positions and UVs, and the Lattice quantum, set the tolerance */
  const double tol = std::is_same_v<C, geom::Lattice> ? 1e-3 : 3e-5;
  UT_CHECK(L.counts.flipped == 0 && L.stat[int(Metric::LogSigma)].count == 256);
  UT_CHECK(L.stat[int(Metric::LogSigma)].max < tol);
  UT_CHECK(L.stat[int(Metric::AngleError)].max < tol && L.stat[int(Metric::Arap)].max < tol * tol);
  UT_CHECK(std::fabs(L.stretch_l2 - 1.0) < tol && L.charts_injective == 1);
  if (L.stat[int(Metric::LogSigma)].max >= tol) {
    fprintf(stderr, "cylinder: max |log2 sigma| %g\n", L.stat[int(Metric::LogSigma)].max);
  }
  /* the seam is an island border with equal lengths on both sides */
  UT_CHECK(r.rep.seams.size() == 4 && L.seams_flagged == 0 && L.seam_max < tol);
}

/* exp on an annulus sector: positions R e^(u + iv) for a grid of (u, v) in
 * [0, 1]^2, UV (u, v). The map from the surface to UV is log: conformal, so
 * every triangle is nearly a similarity, while its scale 1 / (R e^u) varies.
 * A triangle's linear map misses log by O(h), so the conformal distortion
 * halves, and MIPS - 2 (quadratic in it) quarters, when n doubles */
template <geom::CoordType C> void test_conformal_at(uint32_t n, double &angle_max, double &mips_max);

template <geom::CoordType C> void test_conformal()
{
  double angle_max[2] = {0, 0}, mips_max[2] = {0, 0};
  for (int pass = 0; pass < 2; pass++) {
    test_conformal_at<C>(pass ? 32 : 16, angle_max[pass], mips_max[pass]);
  }
  const double ra = angle_max[1] / angle_max[0], rm = (mips_max[1] - 2.0) / (mips_max[0] - 2.0);
  const bool ok = angle_max[0] < 0.1 && mips_max[0] < 2.0 + 3e-3 && ra > 0.45 && ra < 0.55 && rm > 0.2 &&
                  rm < 0.3 && mips_max[1] < 2.0 + 1e-3;
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "conformal: angle max %g %g, mips max %.9f %.9f\n", angle_max[0], angle_max[1], mips_max[0],
            mips_max[1]);
  }
}

template <geom::CoordType C> void test_conformal_at(uint32_t n, double &angle_max, double &mips_max)
{
  const double R = 16.0;
  UvTestMesh m;
  for (uint32_t j = 0; j <= n; j++) {
    for (uint32_t i = 0; i <= n; i++) {
      const double u = double(i) / n, v = double(j) / n;
      m.vertex(R * std::exp(u) * std::cos(v), R * std::exp(u) * std::sin(v), 0.0);
    }
  }
  for (uint32_t j = 0; j < n; j++) {
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t a = j * (n + 1) + i;
      m.polygon({{a, a + 1, a + n + 2, a + n + 1}});
    }
  }
  uvs_from_positions(m, [&](const double3 &, uint32_t p) {
    return float2(float(double(p % (n + 1)) / n), float(double(p / (n + 1)) / n));
  });
  Measured<C> r(m, ChartMode::Islands, with_norm(Normalization::Raw));
  UT_CHECK(r.ok && r.cs.chart_count() == 1);
  if (!r.ok) {
    return;
  }
  UT_CHECK(non_finite_outputs(r.rep) == 0);
  const uv::LayoutMetrics &L = r.rep.layout;
  UT_CHECK(L.counts.flipped == 0);
  angle_max = L.stat[int(Metric::Angle)].max;
  mips_max = L.stat[int(Metric::Mips)].max;
  UT_CHECK(L.stat[int(Metric::Mips)].mean >= 2.0 - 1e-12);
  /* the scale is far from constant: log2(1 / (R e^u))^2 spans 2 / ln 2 */
  double lo = 1e300, hi = -1e300;
  for (uint32_t t = 0; t < r.rep.tri.size(); t++) {
    lo = (std::min)(lo, r.rep.tri.get(Metric::Area, t));
    hi = (std::max)(hi, r.rep.tri.get(Metric::Area, t));
  }
  UT_CHECK(hi - lo > 2.5 && hi - lo < 2.9);
}

/* needles: apex height 2^-13 over a base of 2^12 (Lattice: one quantum), and
 * 2^-40 over 1 for double and float, with a well-shaped neighbour; UV =
 * (x, q y), so sigma1 = 1 and sigma2 = q. With q = 2^-30 the naive
 * sigma2 = Q - R would cancel. */
template <geom::CoordType C> void test_needles()
{
  struct N {
    double base, h;
  };
  util::Vector<N> cases;
  cases.append(N{4096.0, 0x1p-13});
  if constexpr (!std::is_same_v<C, geom::Lattice>) {
    cases.append(N{1.0, 0x1p-40});
  }
  for (const N &k : cases) {
    for (const double q : {1.0, 0x1p-30}) {
      UvTestMesh m;
      m.vertex(0, 0, 0);
      m.vertex(k.base, 0, 0);
      m.vertex(k.base / 2, k.h, 0);
      m.vertex(k.base / 2, -k.base / 2, 0);
      m.polygon({{0, 1, 2}});
      m.polygon({{0, 3, 1}});
      uvs_from_positions(m, [&](const double3 &p, uint32_t) { return float2(float(p[0]), float(q * p[1])); });
      Measured<C> r(m, ChartMode::Islands, with_norm(Normalization::Raw));
      UT_CHECK(r.ok && r.rep.tri.size() == 2);
      if (!r.ok) {
        continue;
      }
      UT_CHECK(non_finite_outputs(r.rep) == 0);
      for (uint32_t t = 0; t < 2; t++) {
        const bool ok = rel_near(r.rep.tri.sigma1[int(t)], 1.0, 1e-12) && rel_near(r.rep.tri.sigma2[int(t)], q, 1e-12) &&
                        r.rep.tri.flags[int(t)] == 0;
        UT_CHECK(ok);
        if (!ok) {
          fprintf(stderr, "needle h %g: sigma %.17g %.17g flags %x\n", k.h, r.rep.tri.sigma1[int(t)],
                  r.rep.tri.sigma2[int(t)], r.rep.tri.flags[int(t)]);
        }
      }
    }
  }
}

/* unset, faulty and mismatched UVs, in Seams mode (one chart) and in Islands
 * mode; a degenerate 3-D frame; a chart zero in UV */
template <geom::CoordType C> void test_flags()
{
  /* 3 x 3 grid: position 5 = (1, 1) unset at every corner, 10 = (2, 2) a
   * fault at every corner, and one corner of 6 = (2, 1) off by 1 */
  UvTestMesh m;
  test::uvc::grid(m, 3, 3);
  UvTestLayout &l = uvs_from_positions(m, [](const double3 &p, uint32_t i) {
    if (i == 5) {
      return uv::unset_uv();
    }
    if (i == 10) {
      return float2(kInf, 0.0f);
    }
    return float2(float(p[0]), float(p[1]));
  });
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    if (m.corner_vert[int(c)] == 6) {
      l.uv[int(c)] = float2(5.0f, 5.0f);
      break;
    }
  }
  {
    Measured<C> r(m, ChartMode::Seams);
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      UT_CHECK(r.gather.unset == 1 && r.gather.fault == 1 && r.gather.mismatch == 1);
      UT_CHECK(non_finite_outputs(r.rep) == 0);
      const uv::TriCounts &n = r.rep.layout.counts;
      /* (1, 1) and (2, 2) are corners of 4 quads each, sharing quad (1, 1) */
      uint32_t unset = 0, fault = 0, none = 0;
      for (uint32_t t = 0; t < r.rep.tri.size(); t++) {
        const uint16_t f = r.rep.tri.flags[int(t)];
        unset += (f & tf::Unset) != 0;
        fault += (f & tf::Fault) != 0;
        none += r.rep.tri.valid[int(t)] == 0;
        if (f & (tf::Unset | tf::Fault)) {
          UT_CHECK(r.rep.tri.valid[int(t)] == 0 && r.rep.tri.sigma1[int(t)] == 0.0 && r.rep.tri.area_uv[int(t)] == 0.0);
        }
      }
      UT_CHECK(n.unset == unset && n.fault == fault && unset > 0 && fault > 0);
      UT_CHECK(r.rep.layout.stat[int(Metric::Angle)].missing >= none && r.rep.layout.charts_injective == 0);
      UT_CHECK(r.rep.layout.stat[int(Metric::Angle)].count + r.rep.layout.stat[int(Metric::Angle)].missing == 18);
      UT_CHECK(n.area3d == 9.0);
    }
  }
  {
    Measured<C> r(m, ChartMode::Islands);
    UT_CHECK(r.ok);
    if (r.ok) {
      UT_CHECK(non_finite_outputs(r.rep) == 0);
      UT_CHECK(r.rep.layout.counts.unset > 0 && r.rep.layout.counts.fault > 0);
    }
  }
  /* a degenerate 3-D frame, poked into the judge set */
  {
    Measured<C> r(affine_grid(2, 1, 0, 0, 1), ChartMode::Islands);
    UT_CHECK(r.ok);
    if (r.ok) {
      r.cs.judge.frame[0] = uv::TriFrame{1.0, 0.5, 0.0};
      r.cs.judge.frame[1] = uv::TriFrame{};
      UT_CHECK(r.remeasure({}));
      UT_CHECK(non_finite_outputs(r.rep) == 0);
      for (uint32_t t = 0; t < 2; t++) {
        UT_CHECK((r.rep.tri.flags[int(t)] & tf::Degenerate3d) && r.rep.tri.valid[int(t)] == 0 &&
                 r.rep.tri.area3d[int(t)] == 0.0);
      }
      UT_CHECK(r.rep.layout.counts.degenerate3d == 2 && r.rep.layout.stat[int(Metric::Angle)].missing == 2);
      /* the normalization takes the remaining 3-D area against all of the UV area */
      UT_CHECK(r.rep.chart[0].counts.area3d == 3.0 && r.rep.chart[0].counts.area_uv == 4.0);
    }
  }
  /* K7: every UV at one point */
  {
    UvTestMesh z;
    test::uvc::grid(z, 2, 2);
    uvs_from_positions(z, [](const double3 &, uint32_t) { return float2(0.5f, 0.5f); });
    Measured<C> r(z, ChartMode::Islands);
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      UT_CHECK(non_finite_outputs(r.rep) == 0);
      const uv::ChartMetrics &cm = r.rep.chart[0];
      UT_CHECK(cm.counts.zero_uv == 8 && cm.counts.no_norm == 8 && cm.norm_scale == 0.0 && cm.texel_density == 0.0);
      UT_CHECK(cm.stat[int(Metric::Arap)].count == 0 && cm.injective == 0);
      Measured<C> raw(z, ChartMode::Islands, with_norm(Normalization::Raw));
      UT_CHECK(raw.ok && raw.rep.chart[0].stat[int(Metric::Arap)].count == 8);
      UT_CHECK(raw.rep.chart[0].stat[int(Metric::Arap)].max == 2.0 && raw.rep.chart[0].stat[int(Metric::Angle)].count == 0);
    }
  }
}

template <geom::CoordType C> void test_pins()
{
  for (const uint32_t npins : {1u, 2u}) {
    UvTestMesh m = affine_grid(2, 1, 0, 0, 1);
    UvTestLayout &l = m.layouts[0];
    l.pin.resize(int(m.corner_count()));
    for (uint32_t c = 0; c < m.corner_count(); c++) {
      const uint32_t v = m.corner_vert[int(c)];
      l.pin[int(c)] = v == 0 || (npins == 2 && v == 8);
    }
    Measured<C> r(m, ChartMode::Islands);
    UT_CHECK(r.ok);
    if (!r.ok) {
      continue;
    }
    UT_CHECK(r.rep.chart[0].pins == npins && r.rep.chart[0].pin_residual == 0.0);
    /* two pins fix the scale: Default leaves the chart raw */
    UT_CHECK(r.rep.chart[0].normalized == (npins < 2));
    for (float2 &u : r.uv) {
      u[0] += 0.25f;
    }
    /* position 8's UV unset: pinned only with two pins */
    for (uint32_t u = 0; u < r.cs.uv_count(); u++) {
      if (r.cs.uv_vert[int(u)] == r.kc.vert(8)) {
        r.uv[int(u)] = uv::unset_uv();
      }
    }
    UT_CHECK(r.remeasure({}));
    UT_CHECK(r.rep.chart[0].pin_residual == 0.25 && r.rep.chart[0].pins_unset == (npins == 2 ? 1u : 0u));
    UT_CHECK(r.rep.layout.pin_residual == 0.25 && r.rep.layout.pins == npins);
  }
}

/* two quads side by side, the middle edge a seam; the right quad's UVs are
 * scaled by s */
UvTestMesh seam_pair(float s)
{
  UvTestMesh m;
  test::uvc::grid(m, 2, 1);
  UvTestLayout &l = test::uvc::seams(m, {{1, 4}});
  for (uint32_t p = 0; p < 2; p++) {
    for (uint32_t k = 0; k < 4; k++) {
      const uint32_t c = m.corner(p, 0, k);
      const double3 &q = m.positions[int(m.corner_vert[int(c)])];
      l.uv[int(c)] = p == 0 ? float2(float(q[0]), float(q[1])) : float2(float(3 + s * (q[0] - 1)), float(s * q[1]));
    }
  }
  return m;
}

template <geom::CoordType C> void test_seams()
{
  for (const ChartMode mode : {ChartMode::Seams, ChartMode::Islands}) {
    Measured<C> r(seam_pair(2.0f), mode);
    UT_CHECK(r.ok && r.cs.chart_count() == 2);
    if (!r.ok) {
      continue;
    }
    UT_CHECK(r.rep.seams.size() == 1 && r.rep.layout.seams == 1);
    if (r.rep.seams.size() == 1) {
      const uv::SeamEdge &s = r.rep.seams[0];
      UT_CHECK(s.flags == 0 && s.chart[0] != s.chart[1]);
      UT_CHECK(std::fabs(s.log2_ratio - 1.0) < 1e-15 && (std::min)(s.len[0], s.len[1]) == 1.0);
    }
    UT_CHECK(std::fabs(r.rep.layout.seam_max - 1.0) < 1e-15);
    /* the charts don't overlap: the right one sits at u >= 3 */
    UT_CHECK(r.rep.overlap.chart_pairs.size() == 0 && r.rep.layout.charts_injective == 2);
  }
  /* a side collapsed to a point */
  Measured<C> z(seam_pair(0.0f), ChartMode::Seams);
  UT_CHECK(z.ok && z.rep.seams.size() == 1 && z.rep.seams[0].flags == uv::seam_flag::ZeroLength);
  UT_CHECK(z.rep.layout.seams_flagged == 1 && non_finite_outputs(z.rep) == 0);
}

template <geom::CoordType C> void test_reference()
{
  const UvTestMesh m = affine_grid(4, 1, 0, 0, 1);
  Measured<C> r(m, ChartMode::Islands);
  UT_CHECK(r.ok);
  if (!r.ok) {
    return;
  }
  util::Vector<float2> ref = r.uv;
  /* a similarity of the reference: rotated, scaled by 2, moved */
  for (float2 &u : r.uv) {
    u = float2(-2.0f * u[1] + 7.0f, 2.0f * u[0] - 1.0f);
  }
  util::Vector<uv::RefCompare> out;
  uv::compare_to_reference(r.cs, r.uvs(), std::span<const float2>(ref.data(), size_t(ref.size())), out);
  UT_CHECK(out.size() == 1 && out[0].ok && out[0].verts == 25 && out[0].rms_rel < 1e-12 &&
           std::fabs(out[0].scale - 0.5) < 1e-12);
  /* not a similarity */
  for (float2 &u : r.uv) {
    u[0] *= 3.0f;
  }
  uv::compare_to_reference(r.cs, r.uvs(), std::span<const float2>(ref.data(), size_t(ref.size())), out);
  UT_CHECK(out[0].ok && out[0].rms_rel > 0.05);
  r.uv[3] = uv::unset_uv();
  uv::compare_to_reference(r.cs, r.uvs(), std::span<const float2>(ref.data(), size_t(ref.size())), out);
  UT_CHECK(!out[0].ok && out[0].rms_rel == 0.0);
}

/* a 4 by 4 grid of triangle pairs with UV (x, y), except vertex (2, 2),
 * which is pulled right across (3, 2), folding the triangles about it; @p
 * mirror negates u */
UvTestMesh folded_grid(bool mirror)
{
  UvTestMesh m;
  const uint32_t n = 4;
  for (uint32_t y = 0; y <= n; y++) {
    for (uint32_t x = 0; x <= n; x++) {
      m.vertex(double(x), double(y), 0.0);
    }
  }
  auto v = [&](uint32_t x, uint32_t y) { return y * (n + 1) + x; };
  for (uint32_t y = 0; y < n; y++) {
    for (uint32_t x = 0; x < n; x++) {
      m.polygon({{v(x, y), v(x + 1, y), v(x + 1, y + 1)}});
      m.polygon({{v(x, y), v(x + 1, y + 1), v(x, y + 1)}});
    }
  }
  UvTestLayout &l = m.layout("main");
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    const double3 &p = m.positions[int(m.corner_vert[int(c)])];
    double u = p[0], w = p[1];
    if (p[0] == 2.0 && p[1] == 2.0) {
      u = 3.5;
      w = 2.25;
    }
    l.uv[int(c)] = float2(float(mirror ? -u : u), float(w));
  }
  return m;
}

template <geom::CoordType C> void test_mirrored()
{
  /* a few flips inside a positive chart, and the same chart mirrored: the
   * same triangles count as flipped, by the opposite sign */
  uint32_t neg = 0;
  for (const bool mirror : {false, true}) {
    Measured<C> r(folded_grid(mirror), ChartMode::Islands);
    UT_CHECK(r.ok && r.cs.chart_count() == 1 && r.rep.tri.size() == 32);
    if (!r.ok) {
      continue;
    }
    const uv::TriMetrics &T = r.rep.tri;
    uint32_t below = 0, above = 0, flipped = 0;
    for (uint32_t t = 0; t < T.size(); t++) {
      below += T.area_uv[int(t)] < 0.0;
      above += T.area_uv[int(t)] > 0.0;
      const bool against = mirror ? T.area_uv[int(t)] > 0.0 : T.area_uv[int(t)] < 0.0;
      UT_CHECK(((T.flags[int(t)] & tf::Flipped) != 0) == against);
      flipped += (T.flags[int(t)] & tf::Flipped) != 0;
    }
    const uint32_t few = mirror ? above : below;
    UT_CHECK(few > 0 && few < 8 && below + above == 32);
    if (!mirror) {
      neg = below;
    }
    else {
      UT_CHECK(above == neg); /* u -> -u negates every area exactly */
    }
    const uv::ChartMetrics &cm = r.rep.chart[0];
    UT_CHECK(cm.mirrored == uint8_t(mirror) && (cm.area_uv_signed < 0.0) == mirror);
    UT_CHECK(cm.counts.flipped == few && flipped == few && cm.injective == 0);
    UT_CHECK(r.rep.layout.charts_mirrored == (mirror ? 1u : 0u) && r.rep.layout.counts.flipped == few);
    /* mirrored_charts applies the same rule to the same sums */
    util::Vector<uint8_t> mc;
    uv::mirrored_charts(r.cs, r.uvs(), mc);
    UT_CHECK(mc.size() == 1 && mc[0] == cm.mirrored);
  }
  /* two triangles with opposite signed UV areas of the same size: the sum is
   * exactly 0, so the chart isn't mirrored and the negative one is flipped */
  {
    UvTestMesh m;
    const uint32_t a = m.vertex(0, 0, 0), b = m.vertex(1, 0, 0), c = m.vertex(1, 1, 0), d = m.vertex(0, 1, 0);
    m.polygon({{a, b, c}});
    m.polygon({{a, c, d}});
    UvTestLayout &l = m.layout("main");
    const float2 at[4] = {float2(0, 0), float2(1, 0), float2(1, 1), float2(2, 1)};
    for (uint32_t k = 0; k < m.corner_count(); k++) {
      l.uv[int(k)] = at[int(m.corner_vert[int(k)])];
    }
    Measured<C> r(m, ChartMode::Islands);
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      const uv::ChartMetrics &cm = r.rep.chart[0];
      UT_CHECK(cm.area_uv_signed == 0.0 && cm.mirrored == 0 && cm.counts.flipped == 1);
      UT_CHECK(r.rep.layout.charts_mirrored == 0);
    }
  }
  UT_CHECK(uv::mirrored_rule(-1.0, 1.0) && !uv::mirrored_rule(0.0, 1.0) && !uv::mirrored_rule(0.0, 0.0) &&
           !uv::mirrored_rule(-0x1p-21, 1.0) && !uv::mirrored_rule(1.0, 1.0));
}

template <geom::CoordType C> void run()
{
  test_mirrored<C>();
  test_affine<C>();
  test_percentiles<C>();
  test_cylinder<C>();
  test_conformal<C>();
  test_needles<C>();
  test_flags<C>();
  test_pins<C>();
  test_seams<C>();
  test_reference<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  return ut_test_end();
}
