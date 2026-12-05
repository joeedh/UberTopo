/* ABF++ beyond the table (uv/param/abf.h, plan 2026-12-03-uv-phase3 W11):
 *  - a planar regular hexagon fan is solved exactly, with one interior
 *    vertex's constraints;
 *  - a hexagonal pyramid's angle stage converges to equilateral triangles
 *    (the apex angles must sum to 2 pi, and symmetry splits every angle);
 *  - abf_frame: the law-of-sines frame at the 3-D area, and its refusals;
 *  - on T11's open boxes ABF's constrained minimum lies at an angle of 0, so
 *    the angle stage drives an angle toward 0 with every step cut short by
 *    the angle guard. By default it stops once an angle collapses below the
 *    near-degenerate threshold (W11b), long before its budget, and the chart
 *    is rejected NotConverged with that reason; its UVs stay finite (the
 *    reconstruction's fallback frames);
 *  - with that stop turned off, a near-singular reduced matrix triggers the
 *    regularization and is reported: the wheel rows' cotangents grow without
 *    bound, and the reduced matrix becomes singular to working precision.
 *    The chart is rejected NotConverged as guard-bound, with the
 *    regularizations counted;
 *  - the guard-bound rule on its own (W11b): D2's sphere with a hole of
 *    radius 0.01, in float, ends its budget still decreasing, which W11
 *    accepted as converged; every step was guarded, so it is NotConverged. */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/uv_expect_eval.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/param/abf.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double3;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

constexpr double kPi = 3.14159265358979311600;

/* A fan of six triangles around (0, 0, h) over the unit hexagon at z = 0. */
test::UvTestMesh hexagon_fan(double h)
{
  test::UvTestMesh m;
  m.positions.append(double3(0.0, 0.0, h));
  for (int i = 0; i < 6; i++) {
    const double a = kPi / 3.0 * i;
    m.positions.append(double3(std::cos(a), std::sin(a), 0.0));
  }
  for (uint32_t i = 0; i < 6; i++) {
    m.polygon({{0u, 1 + i, 1 + (i + 1) % 6}});
  }
  m.layout("main");
  return m;
}

struct FanRun {
  uv::ChartSet cs;
  uv::MethodOutput mo;
};

bool run_fan(double h, FanRun &out)
{
  const test::UvTestMesh m = hexagon_fan(h);
  topo::Complex<double> k;
  test::UvBuildReport br;
  if (!test::build_complex(m, k, br)) {
    return false;
  }
  topo::TessCache<double> tc;
  tc.build(k);
  const uv::AbfMethod method;
  if (uv::build_method_chart_set(method, k, "main", tc, out.cs) != uv::ChartBuildCode::Ok) {
    return false;
  }
  uv::MethodInput in;
  in.k = &k;
  in.layout = "main";
  in.cs = &out.cs;
  uv::run_method(method, in, out.mo);
  return true;
}

/* The largest ratio between two UV edge lengths of the judge triangles,
 * each divided by its expected length (1 for every edge with @p unit, else
 * its 3-D length): 1 for a similarity of the expected shape. */
double edge_ratio_spread(const uv::ChartSet &cs, const util::Vector<float2> &uv, bool unit)
{
  double lo = 1e300, hi = 0.0;
  for (uint32_t t = 0; t < cs.judge.size(); t++) {
    const auto &v = cs.judge.verts[int(t)];
    for (int k = 0; k < 3; k++) {
      const uint32_t a = v[k], b = v[(k + 1) % 3];
      const double du = double(uv[int(b)][0]) - uv[int(a)][0], dv = double(uv[int(b)][1]) - uv[int(a)][1];
      const double3 &pa = cs.uv_pos[int(a)], &pb = cs.uv_pos[int(b)];
      const double dx = pb[0] - pa[0], dy = pb[1] - pa[1], dz = pb[2] - pa[2];
      const double l3 = unit ? 1.0 : std::sqrt(dx * dx + dy * dy + dz * dz);
      const double r = std::sqrt(du * du + dv * dv) / l3;
      lo = std::fmin(lo, r);
      hi = std::fmax(hi, r);
    }
  }
  return hi / lo;
}

void test_planar_fan()
{
  printf("regular hexagon, planar\n");
  FanRun r;
  UT_CHECK(run_fan(0.0, r));
  UT_CHECK(r.cs.chart_count() == 1);
  const uv::ChartReport &rep = r.mo.report[0];
  printf("  regularizations %d, iterations %d, accept %s\n", rep.regularizations, rep.iterations,
         uv::accept_code_name(rep.accept));
  UT_CHECK(rep.accept == uv::AcceptCode::Ok && rep.within_budget());
  const double spread = edge_ratio_spread(r.cs, r.mo.uv, false);
  printf("  edge ratio spread %.3g\n", spread - 1.0);
  UT_CHECK(spread - 1.0 < 0x1p-18);
}

void test_pyramid()
{
  printf("hexagonal pyramid\n");
  FanRun r;
  UT_CHECK(run_fan(0.5, r));
  UT_CHECK(r.cs.chart_count() == 1);

  /* the angle stage: every apex angle pi / 3, the triangles equilateral */
  util::Vector<uv::TriClass> op_cls;
  uv::classify_tris(r.cs, r.cs.op, op_cls);
  uv::AbfAngles ang;
  UT_CHECK(uv::abf_angles(r.cs, 0, std::span<const uv::TriClass>(op_cls.data(), op_cls.size()), uv::AbfOptions(),
                          ang));
  printf("  angle stage: iterations %d, regularizations %d, converged %d, violation %.3g\n", ang.iterations,
         ang.regularizations, int(ang.converged), ang.violation);
  UT_CHECK(ang.converged && ang.interior == 1);
  double err = 0.0;
  for (const double a : ang.alpha) {
    err = std::fmax(err, std::fabs(a - kPi / 3.0));
  }
  printf("  max |alpha - pi/3| %.3g\n", err);
  UT_CHECK(err < 1e-9);

  const uv::ChartReport &rep = r.mo.report[0];
  printf("  chart: regularizations %d, iterations %d of %d, accept %s\n", rep.regularizations, rep.iterations,
         rep.budget_iterations, uv::accept_code_name(rep.accept));
  UT_CHECK(rep.within_budget() && rep.accept == uv::AcceptCode::Ok);
  const double spread = edge_ratio_spread(r.cs, r.mo.uv, true);
  printf("  equilateral spread %.3g\n", spread - 1.0);
  UT_CHECK(spread - 1.0 < 0x1p-18);
}

void test_frame()
{
  printf("abf_frame\n");
  uv::TriFrame f;
  /* a right isosceles triangle, right angle at corner 1, legs 1 */
  UT_CHECK(uv::abf_frame(kPi / 4.0, kPi / 2.0, kPi / 4.0, 1.0, f));
  UT_CHECK(std::fabs(f.x1 - 1.0) < 1e-15 && std::fabs(f.x2 - 1.0) < 1e-15 && std::fabs(f.y2 - 1.0) < 1e-15);
  /* scaled to the given area */
  UT_CHECK(uv::abf_frame(kPi / 3.0, kPi / 3.0, kPi / 3.0, 2.0, f));
  UT_CHECK(std::fabs(f.x1 * f.y2 - 2.0) < 1e-14);
  UT_CHECK(std::fabs(f.x2 - 0.5 * f.x1) < 1e-14);
  /* refused: an angle out of (0, pi), a near-degenerate shape, no area */
  const uv::TriFrame keep = f;
  UT_CHECK(!uv::abf_frame(0.0, kPi / 2.0, kPi / 2.0, 1.0, f));
  UT_CHECK(!uv::abf_frame(-0.1, kPi / 2.0, kPi / 2.0 + 0.1, 1.0, f));
  UT_CHECK(!uv::abf_frame(1e-7, kPi / 2.0, kPi / 2.0 - 1e-7, 1.0, f));
  UT_CHECK(!uv::abf_frame(kPi / 3.0, kPi / 3.0, kPi / 3.0, 0.0, f));
  UT_CHECK(f.x1 == keep.x1 && f.x2 == keep.x2 && f.y2 == keep.y2);
  /* a thin shape that isn't near-degenerate is kept */
  UT_CHECK(uv::abf_frame(1e-4, kPi / 2.0, kPi / 2.0 - 1e-4, 1.0, f));
}

bool same_reason(const char *a, const char *b)
{
  return a && b && std::strcmp(a, b) == 0;
}

/* The chart's angle stage, rerun with @p opt for its details. */
uv::AbfAngles rerun_angles(const ue::CaseKeep &keep, int c, const uv::AbfOptions &opt)
{
  util::Vector<uv::TriClass> op_cls;
  uv::classify_tris(keep.cs, keep.cs.op, op_cls);
  uv::AbfAngles ang;
  UT_CHECK(uv::abf_angles(keep.cs, uint32_t(c), std::span<const uv::TriClass>(op_cls.data(), op_cls.size()), opt,
                          ang));
  double amin = kPi;
  bool finite = true;
  for (const double a : ang.alpha) {
    amin = std::fmin(amin, a);
    finite = finite && a > 0.0 && a < kPi;
  }
  printf("  angle stage: converged %d, stop %d, iterations %d, factorizations %d, steps %d (guarded %d), "
         "smallest angle %.3g, violation %.3g\n",
         int(ang.converged), int(ang.stop), ang.iterations, ang.factorizations, ang.steps, ang.guarded_steps, amin,
         ang.violation);
  UT_CHECK(finite && amin < 1e-6);
  return ang;
}

/* T11 point 0 in double, solved by @p m; checks charts 0 and 2 (the two
 * boxes) reject NotConverged with @p stop's reason and finite UVs, and the
 * wall between them, one planar quad, is accepted. */
void run_open_box(const uv::AbfMethod &m, uv::AbfStop stop, ue::CaseKeep &keep)
{
  uvcases::CaseRun run;
  run.def = uvcases::find_case("T11");
  run.point = 0;
  ue::EvalResult r;
  UT_CHECK(ue::run_case(run, uvcases::Coord::Double, m, expect::kAbf, r, nullptr, &keep));
  UT_CHECK(keep.mo.report.size() == 3);
  for (const int c : {0, 2}) {
    const uv::ChartReport &rep = keep.mo.report[c];
    const char *why = keep.mo.chart[c].reason;
    printf("  chart %d: %s, iterations %d of %d, regularizations %d\n", c, why ? why : "?", rep.iterations,
           rep.budget_iterations, rep.regularizations);
    UT_CHECK(rep.solved && rep.accept == uv::AcceptCode::NotConverged && rep.within_budget());
    UT_CHECK(same_reason(why, uv::abf_stop_reason(stop)));
    for (uint32_t u = keep.cs.uv_off[c]; u < keep.cs.uv_off[c + 1]; u++) {
      UT_CHECK(std::isfinite(keep.mo.uv[int(u)][0]) && std::isfinite(keep.mo.uv[int(u)][1]));
    }
  }
  UT_CHECK(keep.mo.report[1].accept == uv::AcceptCode::Ok && keep.mo.report[1].regularizations == 0);
}

void test_collapsed_open_box()
{
  printf("T11: an angle collapses, stopped early\n");
  const uv::AbfMethod m;
  ue::CaseKeep keep;
  run_open_box(m, uv::AbfStop::Collapsed, keep);
  for (const int c : {0, 2}) {
    const uv::AbfAngles ang = rerun_angles(keep, c, m.opt);
    UT_CHECK(!ang.converged && ang.stop == uv::AbfStop::Collapsed);
    /* stopped long before the budget, every step guarded; W11 used 27-30
     * iterations and 42-50 factorizations here */
    UT_CHECK(ang.steps > 0 && ang.guarded_steps == ang.steps && ang.iterations <= 15);
    UT_CHECK(ang.factorizations == ang.iterations && ang.regularizations == 0);
    /* the collapse: a triangle whose solved angles abf_frame refuses */
    bool refused = false;
    uv::TriFrame f;
    for (int32_t t = 0; 3 * t < int32_t(ang.alpha.size()); t++) {
      refused = refused || !uv::abf_frame(ang.alpha[3 * t], ang.alpha[3 * t + 1], ang.alpha[3 * t + 2], 1.0, f);
    }
    UT_CHECK(refused);
  }
}

void test_regularized_open_box()
{
  printf("T11 without the collapse stop: regularized, guard-bound\n");
  uv::AbfMethod m;
  m.opt.stop_on_collapse = false;
  ue::CaseKeep keep;
  run_open_box(m, uv::AbfStop::GuardBound, keep);
  for (const int c : {0, 2}) {
    UT_CHECK(keep.mo.report[c].regularizations > 0);
    const uv::AbfAngles ang = rerun_angles(keep, c, m.opt);
    UT_CHECK(!ang.converged && ang.stop == uv::AbfStop::GuardBound);
    UT_CHECK(ang.steps > 0 && ang.guarded_steps == ang.steps);
    UT_CHECK(ang.regularizations == keep.mo.report[c].regularizations);
  }
}

void test_guard_bound_sphere()
{
  printf("D2 r=0.01 [float] without the collapse stop: guard-bound, still decreasing\n");
  uv::AbfMethod m;
  m.opt.stop_on_collapse = false;
  bool found = false;
  for (const uvcases::CaseRun &run : uvcases::enumerate(uvcases::Sweep::Default)) {
    if (std::string_view(uvcases::label(run).c_str()) != "D2 r=0.01") {
      continue;
    }
    found = true;
    ue::EvalResult r;
    ue::CaseKeep keep;
    UT_CHECK(ue::run_case(run, uvcases::Coord::Float, m, expect::kAbf, r, nullptr, &keep));
    UT_CHECK(keep.mo.report.size() == 1);
    const char *why = keep.mo.chart[0].reason;
    printf("  chart 0: %s\n", why ? why : "?");
    UT_CHECK(keep.mo.report[0].accept == uv::AcceptCode::NotConverged);
    UT_CHECK(same_reason(why, uv::abf_stop_reason(uv::AbfStop::GuardBound)));
    /* W11 took this run as converged: it used its whole budget, still decreasing */
    const uv::AbfAngles ang = rerun_angles(keep, 0, m.opt);
    UT_CHECK(!ang.converged && ang.stop == uv::AbfStop::GuardBound);
    UT_CHECK(ang.iterations == m.opt.budget.iterations && ang.guarded_steps == ang.steps && ang.steps > 0);
  }
  UT_CHECK(found);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_planar_fan();
  test_pyramid();
  test_frame();
  test_collapsed_open_box();
  test_regularized_open_box();
  test_guard_bound_sphere();
  return ut_test_end();
}
