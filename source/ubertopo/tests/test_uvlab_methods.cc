/* The UV method interface and the two baselines (plan
 * 2026-12-02-uv-generation W6; uv/param/method.h, baseline.h):
 *  - run_method's contract on a few cases, for both baselines: one UV per
 *    UV vertex and one outcome per chart, the tallies and the run status
 *    agree with the charts, every Ok chart's UVs are finite, and running
 *    again gives the same bytes;
 *  - run_method repairs a method that breaks the contract (a non-finite UV
 *    in an Ok chart, a resized output);
 *  - reference reproduces the stored UVs bit for bit (including -0 and a
 *    subnormal), refuses a layout without UVs as no_input, and refuses the
 *    charts with unset UVs without crashing;
 *  - planar is exact on a planar chart in a tilted plane (every distance
 *    kept), folds a three-quarter cylinder (flips, not injective), refuses a
 *    closed tube (its area-weighted normal vanishes), and its basis is
 *    orthonormal with e1 = x, e2 = y for n = +z. */

#include <cmath>
#include <cstdio>
#include <cstring>

#include "gen/uv_cases/registry.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/metrics/metrics.h"
#include "ubertopo/uv/param/baseline.h"
#include "ubertopo/uv/param/method.h"
#include "ut_test.h"

using namespace ubertopo;
namespace util = litestl::util;
using litestl::math::double3;
using litestl::math::float2;
using test::UvBuildReport;
using test::UvTestMesh;
using C = double;

namespace {

/* a built mesh and one ChartSet of its first layout */
struct Built {
  topo::Complex<C> k;
  topo::TessCache<C> tc;
  uv::ChartSet cs;
  util::string layout;
};

bool build(const UvTestMesh &m, uv::ChartMode mode, Built &b, const geom::TileFrame &frame = {})
{
  UvBuildReport rep;
  if (!test::build_complex<C>(m, b.k, rep, frame)) {
    fprintf(stderr, "build_complex failed\n");
    return false;
  }
  b.tc.build(b.k);
  b.layout = m.layouts[0].name;
  uv::ChartOptions opt;
  opt.mode = mode;
  return uv::build_chart_set(b.k, std::string_view(b.layout), opt, b.cs, {}, &b.tc) == uv::ChartBuildCode::Ok;
}

void run(const uv::Method &m, const Built &b, uv::MethodOutput &out)
{
  uv::MethodInput in;
  in.k = &b.k;
  in.layout = std::string_view(b.layout);
  in.cs = &b.cs;
  uv::run_method(m, in, out);
}

void measure(const Built &b, const uv::MethodOutput &mo, bool between, uv::MetricsReport &rep)
{
  uv::MetricOptions opt;
  opt.overlap.between_charts = between;
  uv::measure(b.k, b.cs, std::span<const float2>(mo.uv.data(), mo.uv.size()), opt, rep);
}

bool same_bits(const float2 &a, const float2 &b)
{
  return memcmp(&a, &b, sizeof(float2)) == 0;
}

/* The contract run_method promises, checked on its output. */
void check_contract(const uv::ChartSet &cs, const uv::MethodOutput &mo)
{
  UT_CHECK(uint32_t(mo.uv.size()) == cs.uv_count());
  UT_CHECK(uint32_t(mo.chart.size()) == cs.chart_count());
  uint32_t n[3] = {0, 0, 0};
  for (uint32_t c = 0; c < uint32_t(mo.chart.size()); c++) {
    const uv::ChartOutcome &o = mo.chart[int(c)];
    n[int(o.status)]++;
    if (o.status != uv::MethodStatus::Ok) {
      UT_CHECK(o.reason != nullptr);
      continue;
    }
    for (uint32_t u = cs.uv_off[int(c)]; u < cs.uv_off[int(c) + 1]; u++) {
      UT_CHECK(uv::finite_uv(mo.uv[int(u)]));
    }
  }
  UT_CHECK(n[0] == mo.charts_ok && n[1] == mo.charts_refused && n[2] == mo.charts_failed);
  const uv::MethodStatus want = mo.charts_failed ? uv::MethodStatus::Failed
                                : (mo.charts_refused || mo.no_input) ? uv::MethodStatus::Refused
                                                                     : uv::MethodStatus::Ok;
  UT_CHECK(mo.status == want);
  UT_CHECK((mo.status == uv::MethodStatus::Ok) == (mo.reason == nullptr));
}

/* ---- the contract over cases ---- */

void test_contract_over_cases()
{
  const char *ids[] = {"S1", "P1", "P7", "T1", "F1", "C3", "D2", "G2"};
  uint32_t runs = 0;
  for (const char *id : ids) {
    const test::uvcases::CaseDef *def = test::uvcases::find_case(id);
    UT_CHECK(def != nullptr);
    if (!def) {
      continue;
    }
    test::uvcases::CaseRun cr{def, 0, def->seeded ? test::uvcases::kSeeds[0] : 0};
    test::uvcases::CaseOut co;
    UT_CHECK(test::uvcases::generate(cr, co));
    for (const uv::Method *m : uv::baseline_methods()) {
      Built b;
      if (!build(co.mesh, m->traits().charts, b)) {
        UT_CHECK(!"build");
        continue;
      }
      uv::MethodOutput a, again;
      run(*m, b, a);
      run(*m, b, again);
      check_contract(b.cs, a);
      UT_CHECK(a.uv.size() == again.uv.size() &&
               memcmp(a.uv.data(), again.uv.data(), sizeof(float2) * size_t(a.uv.size())) == 0);
      UT_CHECK(a.status == again.status && a.charts_ok == again.charts_ok);
      runs++;
    }
  }
  printf("contract: %u runs\n", runs);
}

/* ---- run_method repairs broken methods ---- */

class NanMethod final : public uv::Method {
public:
  const char *name() const override
  {
    return "nan";
  }
  const char *description() const override
  {
    return "leaves every UV unset and claims success";
  }
  uv::MethodTraits traits() const override
  {
    return {};
  }
  void run(const uv::MethodInput &, uv::MethodOutput &) const override {}
};

class ShrinkMethod final : public uv::Method {
public:
  const char *name() const override
  {
    return "shrink";
  }
  const char *description() const override
  {
    return "drops its output";
  }
  uv::MethodTraits traits() const override
  {
    return {};
  }
  void run(const uv::MethodInput &, uv::MethodOutput &out) const override
  {
    out.uv.clear();
    out.chart.clear();
  }
};

UvTestMesh grid(uint32_t n, double3 o, double3 a, double3 b)
{
  UvTestMesh m;
  for (uint32_t j = 0; j <= n; j++) {
    for (uint32_t i = 0; i <= n; i++) {
      const double x = double(i) / double(n), y = double(j) / double(n);
      m.vertex(o + a * x + b * y);
    }
  }
  for (uint32_t j = 0; j < n; j++) {
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t v = j * (n + 1) + i;
      m.polygon({{v, v + 1, v + n + 2}});
      m.polygon({{v, v + n + 2, v + n + 1}});
    }
  }
  m.layout("main");
  return m;
}

void test_repairs()
{
  Built b;
  if (!build(grid(2, double3(0, 0, 0), double3(1, 0, 0), double3(0, 1, 0)), uv::ChartMode::Seams, b)) {
    UT_CHECK(!"build");
    return;
  }
  uv::MethodOutput mo;
  run(NanMethod(), b, mo);
  check_contract(b.cs, mo);
  UT_CHECK(mo.status == uv::MethodStatus::Failed);
  UT_CHECK(mo.reason && !strcmp(mo.reason, "non-finite output"));

  run(ShrinkMethod(), b, mo);
  check_contract(b.cs, mo);
  UT_CHECK(mo.status == uv::MethodStatus::Failed && mo.charts_failed == b.cs.chart_count());
  UT_CHECK(mo.reason && !strcmp(mo.reason, "the method resized its output"));
}

/* ---- reference ---- */

void test_reference()
{
  const uv::Method *ref = uv::find_baseline("reference");
  UT_CHECK(ref != nullptr);
  if (!ref) {
    return;
  }
  /* stored UVs, odd values included: every corner's own bits come back */
  UvTestMesh m = grid(3, double3(0, 0, 0), double3(1, 0, 0), double3(0, 1, 0));
  test::UvTestLayout &l = m.layouts[0];
  l.uv.resize(m.corner_count());
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    const double3 &p = m.positions[int(m.corner_vert[int(c)])];
    l.uv[int(c)] = float2(float(p[0]) * 0.75f + 0.1f, float(p[1]) * 0.5f);
  }
  /* -0 and a subnormal, on every corner of position 0 */
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    if (m.corner_vert[int(c)] == 0) {
      l.uv[int(c)] = float2(-0.0f, 1e-40f);
    }
  }
  Built b;
  if (!build(m, uv::ChartMode::Islands, b)) {
    UT_CHECK(!"build");
    return;
  }
  uv::MethodOutput mo;
  run(*ref, b, mo);
  check_contract(b.cs, mo);
  UT_CHECK(mo.status == uv::MethodStatus::Ok && !mo.no_input);
  const auto *coord = uv::find<"coord">(b.k, std::string_view(b.layout));
  UT_CHECK(coord != nullptr);
  uint32_t compared = 0, mismatched = 0;
  for (uint32_t u = 0; coord && u < b.cs.uv_count(); u++) {
    for (const uint32_t ce : b.cs.coedges_of_uv(u)) {
      const float2 stored = (*coord)[ce];
      mismatched += !same_bits(stored, mo.uv[int(u)]);
      compared++;
    }
  }
  UT_CHECK(compared == m.corner_count());
  UT_CHECK(mismatched == 0);
  bool saw_neg_zero = false;
  for (const float2 &v : mo.uv) {
    saw_neg_zero = saw_neg_zero || (v[0] == 0.0f && std::signbit(v[0]) && v[1] == 1e-40f);
  }
  UT_CHECK(saw_neg_zero);

  /* no UVs at all: refused as no_input */
  Built e;
  if (build(grid(2, double3(0, 0, 0), double3(1, 0, 0), double3(0, 1, 0)), uv::ChartMode::Islands, e)) {
    run(*ref, e, mo);
    check_contract(e.cs, mo);
    UT_CHECK(mo.no_input && mo.status == uv::MethodStatus::Refused);
  }
  else {
    UT_CHECK(!"build");
  }

  /* some corners unset: their charts are refused, the rest kept */
  UvTestMesh h = m;
  for (uint32_t c = 0; c < 3; c++) {
    h.layouts[0].uv[int(c)] = uv::unset_uv();
  }
  Built hb;
  if (build(h, uv::ChartMode::Islands, hb)) {
    run(*ref, hb, mo);
    check_contract(hb.cs, mo);
    UT_CHECK(!mo.no_input && mo.charts_refused > 0);
    UT_CHECK(mo.reason && !strcmp(mo.reason, "input UVs unset or faulty"));
  }
  else {
    UT_CHECK(!"build");
  }
}

/* ---- planar ---- */

void test_planar_basis()
{
  double3 e1, e2;
  UT_CHECK(uv::planar_basis(double3(0, 0, 5), e1, e2));
  UT_CHECK(e1[0] == 1.0 && e1[1] == 0.0 && e1[2] == 0.0);
  UT_CHECK(e2[0] == 0.0 && e2[1] == 1.0 && e2[2] == 0.0);
  UT_CHECK(!uv::planar_basis(double3(0, 0, 0), e1, e2));
  const double3 ns[] = {double3(1, 2, 3), double3(-3, 0.5, 0.25), double3(0, -1, 0), double3(1, 1, 1)};
  for (const double3 &n : ns) {
    UT_CHECK(uv::planar_basis(n, e1, e2));
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    auto dot = [](const double3 &a, const double3 &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
    UT_CHECK(std::fabs(dot(e1, e1) - 1.0) < 1e-15 && std::fabs(dot(e2, e2) - 1.0) < 1e-15);
    UT_CHECK(std::fabs(dot(e1, e2)) < 1e-15 && std::fabs(dot(e1, n)) < 1e-14 * l &&
             std::fabs(dot(e2, n)) < 1e-14 * l);
    /* right-handed: e1 x e2 along n */
    const double3 x(e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]);
    UT_CHECK(dot(x, n) > 0.0);
  }
}

void test_planar_exact()
{
  const uv::Method *planar = uv::find_baseline("planar");
  UT_CHECK(planar != nullptr);
  if (!planar) {
    return;
  }
  /* an orthonormal frame in a tilted plane, normal (-2, 2, 1) / 3 */
  const double3 a = double3(2, 1, 2) * (1.0 / 3.0), b = double3(1, 2, -2) * (1.0 / 3.0);
  Built g;
  if (!build(grid(6, double3(10, -4, 7), a * 3.0, b * 2.0), uv::ChartMode::Seams, g)) {
    UT_CHECK(!"build");
    return;
  }
  uv::MethodOutput mo;
  run(*planar, g, mo);
  check_contract(g.cs, mo);
  UT_CHECK(mo.status == uv::MethodStatus::Ok && g.cs.chart_count() == 1);
  uv::MetricsReport rep;
  measure(g, mo, false, rep);
  const uv::LayoutMetrics &lm = rep.layout;
  UT_CHECK(lm.counts.flipped == 0 && lm.charts_injective == 1);
  UT_CHECK(lm.stat[int(uv::Metric::Angle)].max < 1e-5);
  UT_CHECK(lm.stat[int(uv::Metric::Area)].max < 1e-5);
  UT_CHECK(std::fabs(lm.stretch_l2 - 1.0) < 1e-6);
  /* every edge keeps its length (float UVs: relative 1e-6) */
  double worst = 0.0;
  for (uint32_t u = 0; u < g.cs.uv_count(); u++) {
    for (uint32_t w = u + 1; w < g.cs.uv_count(); w++) {
      const double3 &p = g.cs.uv_pos[int(u)], &q = g.cs.uv_pos[int(w)];
      const double s = std::ldexp(1.0, -g.cs.info[0].scale_log2);
      const double d3 = std::sqrt((p[0] - q[0]) * (p[0] - q[0]) + (p[1] - q[1]) * (p[1] - q[1]) +
                                  (p[2] - q[2]) * (p[2] - q[2])) *
                        s;
      const double du = double(mo.uv[int(u)][0]) - double(mo.uv[int(w)][0]);
      const double dv = double(mo.uv[int(u)][1]) - double(mo.uv[int(w)][1]);
      const double d2 = std::sqrt(du * du + dv * dv);
      worst = (std::max)(worst, std::fabs(d2 - d3) / (std::max)(d3, 1e-30));
    }
  }
  printf("planar on a tilted plane: worst relative distance error %.3g\n", worst);
  UT_CHECK(worst < 1e-6);
}

UvTestMesh arc(uint32_t seg, double degrees, bool closed)
{
  UvTestMesh m;
  const double pi = 3.14159265358979323846;
  const uint32_t cols = closed ? seg : seg + 1;
  for (uint32_t r = 0; r < 3; r++) {
    for (uint32_t i = 0; i < cols; i++) {
      const double t = (-0.5 + double(i) / double(seg)) * degrees * pi / 180.0;
      m.vertex(std::cos(t), std::sin(t), double(r) * 0.5);
    }
  }
  for (uint32_t r = 0; r < 2; r++) {
    for (uint32_t i = 0; i < seg; i++) {
      const uint32_t a = r * cols + i, b = r * cols + (i + 1) % cols, c = a + cols, d = b + cols;
      m.polygon({{a, b, d}});
      m.polygon({{a, d, c}});
    }
  }
  m.layout("main");
  return m;
}

void test_planar_folds()
{
  const uv::Method *planar = uv::find_baseline("planar");
  if (!planar) {
    return;
  }
  /* three quarters of a cylinder: the normal is +x, and the faces past
   * 90 degrees from it fold over */
  Built g;
  if (!build(arc(24, 270.0, false), uv::ChartMode::Seams, g)) {
    UT_CHECK(!"build");
    return;
  }
  uv::MethodOutput mo;
  run(*planar, g, mo);
  check_contract(g.cs, mo);
  UT_CHECK(mo.status == uv::MethodStatus::Ok && g.cs.chart_count() == 1);
  uv::MetricsReport rep;
  measure(g, mo, false, rep);
  printf("planar on 3/4 of a cylinder: %u of %u triangles flipped\n", rep.layout.counts.flipped,
         rep.layout.counts.tris);
  UT_CHECK(rep.layout.counts.flipped > 0);
  UT_CHECK(rep.layout.charts_injective == 0);

  /* a closed tube: the normal vanishes, so the chart is refused */
  Built t;
  if (!build(arc(16, 360.0, true), uv::ChartMode::Seams, t)) {
    UT_CHECK(!"build");
    return;
  }
  run(*planar, t, mo);
  check_contract(t.cs, mo);
  UT_CHECK(mo.status == uv::MethodStatus::Refused && mo.charts_refused == t.cs.chart_count());
  UT_CHECK(mo.reason && !strcmp(mo.reason, "area-weighted normal vanishes"));
  for (const float2 &v : mo.uv) {
    UT_CHECK(uv::is_unset_uv(v));
  }
}

} // namespace

int main()
{
  test_contract_over_cases();
  test_repairs();
  test_reference();
  test_planar_basis();
  test_planar_exact();
  test_planar_folds();
  return ut_test_end();
}
