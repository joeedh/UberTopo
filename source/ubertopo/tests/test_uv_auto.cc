/* Automatic charting on small meshes (plan 2026-12-03-uv-phase3 W15;
 * docs/plans/2026-12-07-uv-w15-auto-charting.md): uv::auto_chart and
 * uv::unwrap_auto.
 *  - a 3 x 3 x 3 voxel cube: six charts, each coplanar, each accepted at
 *    step 1 by the planar fast path;
 *  - a flat grid split in two by a marked seam: Seams and SeamsThenAuto keep
 *    the two halves, Auto ignores the seam (one chart); Seams mode equals
 *    unwrap_seams bit for bit;
 *  - a pinned flat grid doesn't take the planar fast path;
 *  - an open cylinder: every face joined within the angle limit, every face
 *    in one chart, each chart edge-connected (round 0's roots are exactly the
 *    automatic charts);
 *  - a sphere: two runs give the same partition and UVs, byte for byte;
 *  - the pipeline's guarantees on each: UVs finite, inconsistent and
 *    uncovered 0. */

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/shapes.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/seam_pipeline.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double2;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace util = litestl::util;

namespace {

bool verbose = false;

struct Built {
  topo::Complex<double> k;
  topo::TessCache<double> tc;
  test::UvBuildReport br;
  bool ok = false;
};

void build(const test::UvTestMesh &m, Built &b)
{
  b.ok = test::build_complex(m, b.k, b.br);
  if (b.ok) {
    b.tc.build(b.k);
  }
}

void check_result(const uv::SeamResult &r)
{
  UT_CHECK(r.report.inconsistent == 0);
  UT_CHECK(r.report.uncovered == 0);
  UT_CHECK(uint32_t(r.uv.size()) == r.charts.uv_count());
  uint32_t bad = 0;
  for (const float2 &p : r.uv) {
    bad += !uv::finite_uv(p);
  }
  UT_CHECK(bad == 0);
  if (verbose) {
    util::string s;
    uv::format_seam_report(r.report, s);
    printf("%s", s.c_str());
  }
}

bool run(const Built &b, uv::ChartingMode mode, uv::SeamResult &r, uv::AutoChartReport &ar)
{
  uv::AutoOptions o;
  o.mode = mode;
  if (!b.ok || uv::unwrap_auto(b.k, "main", b.tc, o, r, &ar) != uv::ChartBuildCode::Ok) {
    return false;
  }
  check_result(r);
  return true;
}

bool same_uv(const util::Vector<float2> &a, const util::Vector<float2> &b)
{
  return a.size() == b.size() && (a.size() == 0 || memcmp(a.data(), b.data(), sizeof(float2) * a.size()) == 0);
}

/* ---- the cube ---- */

void test_cube()
{
  test::UvTestMesh m;
  util::Vector<std::array<int32_t, 3>> cells;
  for (int32_t z = 0; z < 3; z++) {
    for (int32_t y = 0; y < 3; y++) {
      for (int32_t x = 0; x < 3; x++) {
        cells.append({x, y, z});
      }
    }
  }
  uvcases::voxels(m, std::span<const std::array<int32_t, 3>>(cells.data(), cells.size()), 0.5);
  m.layout("main");
  Built b;
  build(m, b);
  uv::SeamResult r;
  uv::AutoChartReport ar;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r, ar));
  UT_CHECK(ar.base == 1);
  UT_CHECK(ar.charts == 6);
  UT_CHECK(r.report.charted == 6);
  UT_CHECK(r.charts.chart_count() == 6);
  UT_CHECK(r.report.planar == 6);
  UT_CHECK(r.report.piece.size() == 6);
  for (const uv::SeamPiece &p : r.report.piece) {
    UT_CHECK(p.chain.step == uv::ChainStep::Requested && p.chain.status == uv::MethodStatus::Ok);
    UT_CHECK(p.chain.attempts == 1 && std::string_view(p.chain.attempt[0].method) == "plane");
  }
  /* each chart of nine faces: an isometry, so the UV area of every face is its 3-D area (0.25) */
  for (uint32_t c = 0; c < r.charts.chart_count(); c++) {
    UT_CHECK(r.charts.chart_faces(c).size() == 9);
  }
  for (uint32_t t = 0; t < r.charts.judge.size(); t++) {
    const auto &tv = r.charts.judge.verts[int(t)];
    const float2 &p = r.uv[int(tv[0])], &q = r.uv[int(tv[1])], &s = r.uv[int(tv[2])];
    const double a = 0.5 * ((double(q[0]) - p[0]) * (double(s[1]) - p[1]) - (double(q[1]) - p[1]) * (double(s[0]) - p[0]));
    UT_CHECK(std::fabs(a - 0.125) < 1e-6);
  }
}

/* ---- seams and the modes ---- */

test::UvTestMesh split_grid(bool pin = false)
{
  test::UvTestMesh m;
  const uvcases::GridIdx g = uvcases::flat_grid(m, 4, 4);
  test::UvTestLayout &l = m.layout("main");
  for (uint32_t y = 0; y < 4; y++) {
    l.seams.append({g.v(2, y), g.v(2, y + 1)});
  }
  if (pin) {
    l.pin.resize(l.uv.size());
    l.uv[0] = float2(0.0f, 0.0f);
    l.pin[0] = 1;
  }
  return m;
}

void test_modes()
{
  Built b;
  build(split_grid(), b);
  uv::SeamResult rs, rt, ra;
  uv::AutoChartReport ars, art, ara;
  UT_CHECK(run(b, uv::ChartingMode::Seams, rs, ars));
  UT_CHECK(run(b, uv::ChartingMode::SeamsThenAuto, rt, art));
  UT_CHECK(run(b, uv::ChartingMode::Auto, ra, ara));
  UT_CHECK(rs.charts.chart_count() == 2);
  UT_CHECK(art.base == 2 && art.charts == 2 && rt.charts.chart_count() == 2);
  UT_CHECK(ara.base == 1 && ara.charts == 1 && ra.charts.chart_count() == 1);
  UT_CHECK(ra.report.planar == 1 && rt.report.planar == 2);
  /* Seams mode is unwrap_seams, bit for bit */
  uv::SeamResult w14;
  UT_CHECK(uv::unwrap_seams(b.k, "main", b.tc, uv::SeamOptions(), w14) == uv::ChartBuildCode::Ok);
  UT_CHECK(w14.charts.same_as(rs.charts) && same_uv(w14.uv, rs.uv));
  UT_CHECK(rs.report.planar == 0 && rs.auto_edges.size() == 0);
}

void test_pinned()
{
  Built b;
  build(split_grid(true), b);
  uv::SeamResult r;
  uv::AutoChartReport ar;
  UT_CHECK(run(b, uv::ChartingMode::SeamsThenAuto, r, ar));
  UT_CHECK(r.report.planar == 1); /* the unpinned half only */
  uint32_t plane = 0;
  for (const uv::SeamPiece &p : r.report.piece) {
    plane += std::string_view(p.chain.attempt[0].method) == "plane";
  }
  UT_CHECK(plane == 1);
}

/* ---- curved meshes ---- */

void test_cylinder()
{
  test::UvTestMesh m;
  const double2 prof[] = {{1, 0}, {1, 1}, {1, 2}};
  uvcases::revolve(m, prof, 16);
  m.layout("main");
  Built b;
  build(m, b);
  uv::SeamResult r;
  uv::AutoChartReport ar;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r, ar));
  UT_CHECK(ar.charts >= 2);
  UT_CHECK(ar.worst_join_dot >= std::cos(uv::defaults::kChartMaxAngle) - 1e-12);
  uint32_t unlabeled = 0;
  b.k.faces.for_each_live([&](uint32_t f) { unlabeled += ar.chart_of_face[int(f)] == topo::NONE; });
  UT_CHECK(unlabeled == 0);
  /* each automatic chart is one root: edge-connected */
  UT_CHECK(uint32_t(r.report.root.size()) == ar.charts);
  UT_CHECK(r.auto_edges.size() == ar.edges);
  if (verbose) {
    printf("cylinder: %u charts, worst join %.1f deg\n", ar.charts, std::acos(ar.worst_join_dot) * 57.29577951308232);
  }
}

void test_sphere_deterministic()
{
  test::UvTestMesh m;
  util::Vector<double2> prof;
  uvcases::sphere_profile(8, 1.0, prof);
  uvcases::revolve(m, std::span<const double2>(prof.data(), prof.size()), 16);
  m.layout("main");
  Built b;
  build(m, b);
  uv::SeamResult r1, r2;
  uv::AutoChartReport a1, a2;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r1, a1));
  UT_CHECK(run(b, uv::ChartingMode::Auto, r2, a2));
  UT_CHECK(a1.charts == a2.charts && a1.chart_of_face.size() == a2.chart_of_face.size());
  bool same = true;
  for (int i = 0; i < a1.chart_of_face.size(); i++) {
    same = same && a1.chart_of_face[i] == a2.chart_of_face[i];
  }
  UT_CHECK(same);
  UT_CHECK(r1.charts.same_as(r2.charts) && same_uv(r1.uv, r2.uv));
  UT_CHECK(uint32_t(r1.report.root.size()) == a1.charts);
  if (verbose) {
    printf("sphere: %u charts (first %u), final %u\n", a1.charts, a1.seeds_first, r1.charts.chart_count());
  }
}

} // namespace

int main(int argc, char **argv)
{
  topo::register_column_types();
  for (int i = 1; i < argc; i++) {
    verbose |= std::string_view(argv[i]) == "-v";
  }
  test_cube();
  test_modes();
  test_pinned();
  test_cylinder();
  test_sphere_deterministic();
  return ut_test_end();
}
