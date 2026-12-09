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
 *  - two quads folded along their shared edge: one chart when the normals
 *    are 50 degrees apart (within the 75 degree limit), two at 80 (W19,
 *    mutant M16);
 *  - a sphere: two runs give the same partition and UVs, byte for byte;
 *  - the merge pass (W15b, docs/plans/2026-12-07-uv-w15b-chart-merge.md):
 *    the cube's sides never merge (each candidate is a fold of two planar
 *    charts); a capped cylinder merges to fewer charts, each accepted at
 *    step 1 with no split; merging off equals a pass with no attempt
 *    allowed, bit for bit; a bound below every layout's (-1) rejects every
 *    merge that acceptance passes (W19, mutant M17); a pinned chart takes no
 *    part;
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

bool run(const Built &b, uv::ChartingMode mode, uv::SeamResult &r, uv::AutoChartReport &ar,
         const uv::MergeOptions &merge = uv::MergeOptions())
{
  uv::AutoOptions o;
  o.mode = mode;
  o.merge = merge;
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
  /* the merge pass tried each pair of sides and rejected it as a fold */
  UT_CHECK(ar.merge.ran == 1 && ar.merge.merges == 0 && ar.merge.attempts == 12 && ar.merge.rejected_fold == 12);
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
  /* with merging the strips join; the whole tube (an annulus) is rejected */
  UT_CHECK(ar.merge.ran == 1 && ar.merge.merges > 0);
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

/* two unit quads sharing the edge x = 1, the second turned up by @p deg */
void test_fold_at(double deg, uint32_t expect)
{
  const double a = deg * 3.14159265358979323846 / 180.0;
  test::UvTestMesh m;
  m.vertex(0, 0, 0);
  m.vertex(1, 0, 0);
  m.vertex(1, 1, 0);
  m.vertex(0, 1, 0);
  m.vertex(1 + std::cos(a), 0, std::sin(a));
  m.vertex(1 + std::cos(a), 1, std::sin(a));
  m.polygon({{0, 1, 2, 3}});
  m.polygon({{1, 4, 5, 2}});
  m.layout("main");
  Built b;
  build(m, b);
  /* only the angle test decides: no compactness or boundary cost, no merge */
  uv::AutoOptions o;
  o.charting.w_compact = 0.0;
  o.charting.w_boundary = 0.0;
  o.merge.enabled = false;
  uv::SeamResult r;
  uv::AutoChartReport ar;
  UT_CHECK(b.ok && uv::unwrap_auto(b.k, "main", b.tc, o, r, &ar) == uv::ChartBuildCode::Ok);
  if (ar.charts != expect) {
    printf("FAIL fold %.0f deg: %u charts, expected %u\n", deg, ar.charts, expect);
  }
  UT_CHECK(ar.charts == expect);
}

void test_fold()
{
  test_fold_at(50.0, 1);
  test_fold_at(80.0, 2);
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

/* ---- the merge pass (W15b) ---- */

test::UvTestMesh capped_cylinder(bool pin)
{
  test::UvTestMesh m;
  const double2 prof[] = {{0, 0}, {1, 0}, {1, 1}, {1, 2}, {0, 2}};
  uvcases::revolve(m, prof, 16);
  test::UvTestLayout &l = m.layout("main");
  if (pin) {
    l.uv[0] = float2(0.0f, 0.0f); /* a pin needs a set UV */
    l.pin.resize(int(m.corner_count()));
    l.pin[0] = 1;
  }
  return m;
}

/* the charts of @p a whose faces are exactly one chart of @p b */
uint32_t kept_charts(const Built &bt, const uv::AutoChartReport &a, const uv::AutoChartReport &b)
{
  uint32_t kept = 0;
  for (uint32_t c = 0; c < a.charts; c++) {
    uint32_t other = topo::NONE;
    bool same = true;
    bt.k.faces.for_each_live([&](uint32_t f) {
      const bool in_a = a.chart_of_face[int(f)] == c;
      if (in_a && other == topo::NONE) {
        other = b.chart_of_face[int(f)];
      }
    });
    bt.k.faces.for_each_live([&](uint32_t f) {
      same = same && (a.chart_of_face[int(f)] == c) == (b.chart_of_face[int(f)] == other);
    });
    kept += same;
  }
  return kept;
}

void test_merge_cylinder()
{
  Built b;
  build(capped_cylinder(false), b);
  uv::SeamResult r, r_off, r_zero;
  uv::AutoChartReport ar, a_off, a_zero;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r, ar));
  uv::MergeOptions off;
  off.enabled = false;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r_off, a_off, off));
  uv::MergeOptions zero;
  zero.attempts_per_chart = 0;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r_zero, a_zero, zero));
  /* a bound below every layout's: acceptance passes merges, the bound rejects them all */
  uv::MergeOptions neg;
  neg.angle_p95 = -1.0;
  uv::SeamResult r_neg;
  uv::AutoChartReport a_neg;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r_neg, a_neg, neg));
  UT_CHECK(a_neg.merge.merges == 0 && a_neg.merge.rejected_merge_bound > 0 && a_neg.charts == a_off.charts);
  /* merging off is W15: no pass; no attempt allowed: the pass changes nothing */
  UT_CHECK(a_off.merge.ran == 0 && a_off.merge.before == a_off.charts && a_off.merge.after == a_off.charts);
  UT_CHECK(a_zero.merge.ran == 1 && a_zero.merge.attempts == 0 && a_zero.merge.out_of_attempts == 1);
  UT_CHECK(a_zero.charts == a_off.charts && a_zero.edges == a_off.edges);
  UT_CHECK(r_zero.charts.same_as(r_off.charts) && same_uv(r_zero.uv, r_off.uv));
  /* merged: fewer charts, each a root, accepted at step 1 with no split */
  UT_CHECK(ar.merge.before == a_off.charts && ar.charts == ar.merge.after);
  UT_CHECK(ar.charts < a_off.charts && ar.merge.merges == a_off.charts - ar.charts);
  UT_CHECK(r.report.charted == ar.charts && uint32_t(r.report.root.size()) == ar.charts);
  UT_CHECK(r.report.splits == 0 && r.report.ended_at[1] == uint32_t(r.report.piece.size()));
  UT_CHECK(r.auto_edges.size() == ar.edges);
  uint32_t unlabeled = 0;
  b.k.faces.for_each_live([&](uint32_t f) { unlabeled += ar.chart_of_face[int(f)] >= ar.charts; });
  UT_CHECK(unlabeled == 0);
  /* deterministic */
  uv::SeamResult r2;
  uv::AutoChartReport a2;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r2, a2));
  UT_CHECK(r.charts.same_as(r2.charts) && same_uv(r.uv, r2.uv) && a2.merge.attempts == ar.merge.attempts);
  if (verbose) {
    printf("capped cylinder: %u -> %u charts, %u attempts\n", ar.merge.before, ar.charts, ar.merge.attempts);
  }
}

void test_merge_pinned()
{
  Built b;
  build(capped_cylinder(true), b);
  uv::SeamResult r, r_off;
  uv::AutoChartReport ar, a_off;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r, ar));
  uv::MergeOptions off;
  off.enabled = false;
  UT_CHECK(run(b, uv::ChartingMode::Auto, r_off, a_off, off));
  /* the pinned chart takes no part: it is a chart of both partitions */
  UT_CHECK(ar.merge.excluded == 1);
  UT_CHECK(kept_charts(b, a_off, ar) >= 1);
  UT_CHECK(ar.charts >= 2);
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
  test_fold();
  test_sphere_deterministic();
  test_merge_cylinder();
  test_merge_pinned();
  return ut_test_end();
}
