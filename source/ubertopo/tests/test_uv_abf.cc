/* ABF++ beyond the table (uv/param/abf.h, plan 2026-12-03-uv-phase3 W11):
 *  - a planar regular hexagon fan is solved exactly, with one interior
 *    vertex's constraints;
 *  - a hexagonal pyramid's angle stage converges to equilateral triangles
 *    (the apex angles must sum to 2 pi, and symmetry splits every angle);
 *  - abf_frame: the law-of-sines frame at the 3-D area, and its refusals;
 *  - a near-singular reduced matrix triggers the regularization and is
 *    reported: on T11's open boxes ABF's constrained minimum lies at an angle
 *    of 0, so the angle stage drives an angle toward 0, its wheel rows'
 *    cotangents grow without bound, and the reduced matrix becomes singular
 *    to working precision. The chart is reported NotConverged, with the
 *    regularizations counted, and its UVs stay finite (the reconstruction's
 *    fallback frames). */

#include <cmath>
#include <cstdio>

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

void test_regularized_open_box()
{
  printf("T11: regularized, not converged\n");
  uvcases::CaseRun run;
  run.def = uvcases::find_case("T11");
  run.point = 0;
  const uv::AbfMethod m;
  ue::EvalResult r;
  ue::CaseKeep keep;
  UT_CHECK(ue::run_case(run, uvcases::Coord::Double, m, expect::kAbf, r, nullptr, &keep));
  UT_CHECK(keep.mo.report.size() == 3);
  util::Vector<uv::TriClass> op_cls;
  uv::classify_tris(keep.cs, keep.cs.op, op_cls);
  for (const int c : {0, 2}) {
    const uv::ChartReport &rep = keep.mo.report[c];
    printf("  chart %d: %s, iterations %d of %d, regularizations %d\n", c, uv::accept_code_name(rep.accept),
           rep.iterations, rep.budget_iterations, rep.regularizations);
    UT_CHECK(rep.solved && rep.accept == uv::AcceptCode::NotConverged && rep.within_budget());
    UT_CHECK(rep.regularizations > 0);
    for (uint32_t u = keep.cs.uv_off[c]; u < keep.cs.uv_off[c + 1]; u++) {
      UT_CHECK(std::isfinite(keep.mo.uv[int(u)][0]) && std::isfinite(keep.mo.uv[int(u)][1]));
    }
    /* the angle stage itself: an angle on its way to 0 */
    uv::AbfAngles ang;
    UT_CHECK(uv::abf_angles(keep.cs, uint32_t(c), std::span<const uv::TriClass>(op_cls.data(), op_cls.size()),
                            uv::AbfOptions(), ang));
    double amin = kPi;
    for (const double a : ang.alpha) {
      amin = std::fmin(amin, a);
    }
    printf("  angle stage: converged %d, smallest angle %.3g, violation %.3g\n", int(ang.converged), amin,
           ang.violation);
    UT_CHECK(!ang.converged && amin < 1e-6 && ang.regularizations == rep.regularizations);
  }
  /* the wall between them is one planar quad */
  UT_CHECK(keep.mo.report[1].accept == uv::AcceptCode::Ok && keep.mo.report[1].regularizations == 0);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_planar_fan();
  test_pyramid();
  test_frame();
  test_regularized_open_box();
  return ut_test_end();
}
