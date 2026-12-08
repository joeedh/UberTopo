/* Cuts, feedback and the seam pipeline (plan 2026-12-03-uv-phase3 W14;
 * docs/plans/2026-12-07-uv-w14-cuts-feedback.md), on small meshes:
 *  - ChartOptions::added_seams equals marking the same seams in the layout;
 *  - plan_cut: a cube and a tetrahedron (Path), a torus and a torus with a
 *    hole (CutGraph), a Moebius strip (Orient); each ends a disk (or a disk
 *    with holes) after at most kMaxCutPasses rebuilds;
 *  - feedback with a stub requested method (LSCM whose report rejects
 *    charts of more than k faces OverBound): the chart is split until its
 *    pieces are accepted at step 1; with k = 0 the rounds run out and the
 *    pieces take step 4;
 *  - an Overlaps split on a real case (T9 kind 0: the slit's sides touch);
 *  - per chart: a chart accepted in round 0 keeps its UVs bit for bit when a
 *    sibling chart is cut or split, equal to a run on its faces alone;
 *  - with cuts and feedback off, the pipeline's layout is parameterize()'s;
 *  - write_added_seams: the layout's own seams then give the final set;
 *  - every run: UVs finite, consistent and covered.
 *
 * Usage: test_uv_cuts [-v] */

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "gen/uv_cases/shapes.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/chart/cut.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/chain.h"
#include "ubertopo/uv/param/methods.h"
#include "ubertopo/uv/seam_pipeline.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double3;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace util = litestl::util;
using uv::ChainStep;
using uv::ChartClass;
using uv::MethodStatus;

namespace {

bool verbose = false;

/* ---- meshes ---- */

test::UvTestMesh grid(uint32_t n, double y0 = 0.0)
{
  test::UvTestMesh m;
  uvcases::flat_grid(m, n, n, 0.0, y0);
  m.layout("main");
  return m;
}

test::UvTestMesh cube()
{
  test::UvTestMesh m;
  const std::array<int32_t, 3> cell[] = {{0, 0, 0}};
  uvcases::voxels(m, cell, 1.0);
  m.layout("main");
  return m;
}

test::UvTestMesh tetra()
{
  test::UvTestMesh m;
  const uint32_t a = m.vertex(0, 0, 0), b = m.vertex(1, 0, 0), c = m.vertex(0, 1, 0), d = m.vertex(0, 0, 1);
  const uint32_t f[4][3] = {{a, c, b}, {a, b, d}, {b, c, d}, {a, d, c}};
  for (const auto &t : f) {
    const uint32_t loop = 3;
    m.polygon(std::span<const uint32_t>(t, 3), std::span<const uint32_t>(&loop, 1));
  }
  m.layout("main");
  return m;
}

test::UvTestMesh torus(bool hole)
{
  test::UvTestMesh m;
  if (hole) {
    uvcases::torus(m, 2.0, 0.6, 8, 6, [](uint32_t i, uint32_t j) { return i == 0 && j == 0; });
  }
  else {
    uvcases::torus(m, 2.0, 0.6, 8, 6);
  }
  m.layout("main");
  return m;
}

test::UvTestMesh moebius(uint32_t n)
{
  test::UvTestMesh m;
  util::Vector<uint32_t> a, b;
  for (uint32_t i = 0; i < n; i++) {
    const double t = 2.0 * 3.14159265358979323846 * double(i) / double(n);
    const double w = 0.4, R = 2.0;
    for (const double s : {w, -w}) {
      const double r = R + s * std::cos(t / 2.0);
      const uint32_t v = m.vertex(r * std::cos(t), r * std::sin(t), s * std::sin(t / 2.0));
      (s > 0 ? a : b).append(v);
    }
  }
  const uint32_t four = 4;
  for (uint32_t i = 0; i < n; i++) {
    uint32_t q[4];
    if (i + 1 < n) {
      q[0] = a[int(i)], q[1] = b[int(i)], q[2] = b[int(i + 1)], q[3] = a[int(i + 1)];
    }
    else {
      q[0] = a[int(i)], q[1] = b[int(i)], q[2] = a[0], q[3] = b[0];
    }
    m.polygon(std::span<const uint32_t>(q, 4), std::span<const uint32_t>(&four, 1));
  }
  m.layout("main");
  return m;
}

/* two meshes side by side in one */
test::UvTestMesh both(const test::UvTestMesh &x, const test::UvTestMesh &y, double dx)
{
  test::UvTestMesh m = x;
  m.layouts.clear(); /* a layout holds one UV per corner: made again below */
  const uint32_t base = uint32_t(m.positions.size());
  for (const double3 &p : y.positions) {
    m.vertex(p[0] + dx, p[1], p[2]);
  }
  for (const test::UvTestPolygon &p : y.polygons) {
    util::Vector<uint32_t> verts, sizes;
    for (uint32_t l = p.first_loop; l < p.first_loop + p.loop_count; l++) {
      sizes.append(y.loop_start[int(l) + 1] - y.loop_start[int(l)]);
      for (uint32_t c = y.loop_start[int(l)]; c < y.loop_start[int(l) + 1]; c++) {
        verts.append(base + y.corner_vert[int(c)]);
      }
    }
    m.polygon(std::span<const uint32_t>(verts.data(), verts.size()), std::span<const uint32_t>(sizes.data(), sizes.size()));
  }
  m.layout("main");
  return m;
}

/* ---- a built mesh ---- */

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

/* the final layout per coedge row (unset where no corner) */
util::Vector<float2> by_coedge(const topo::ComplexBase &k, const uv::ChartSet &cs, std::span<const float2> uv_of_vert)
{
  util::Vector<float2> out;
  out.resize(int(k.coedges.capacity()));
  for (int i = 0; i < out.size(); i++) {
    out[i] = uv::unset_uv();
  }
  for (uint32_t i = 0; i < cs.corner_count(); i++) {
    out[int(cs.corner_coedge[int(i)])] = uv_of_vert[cs.corner_uv[int(i)]];
  }
  return out;
}

bool same_bits(const float2 &a, const float2 &b)
{
  return memcmp(&a, &b, sizeof(float2)) == 0;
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
  uint32_t pieces = 0;
  for (const uv::SeamRoot &x : r.report.root) {
    pieces += x.pieces;
  }
  UT_CHECK(pieces == r.charts.chart_count());
  if (verbose) {
    util::string s;
    uv::format_seam_report(r.report, s);
    printf("%s", s.c_str());
  }
}

bool run(const Built &b, const uv::SeamOptions &o, uv::SeamResult &r, std::span<const uint32_t> faces = {})
{
  if (uv::unwrap_seams(b.k, "main", b.tc, o, r, faces) != uv::ChartBuildCode::Ok) {
    return false;
  }
  check_result(r);
  return true;
}

/* ---- stubs ---- */

/* LSCM, with every chart of more than k faces rejected OverBound */
class StubBound final : public uv::Method {
public:
  uint32_t k = 4;
  const char *name() const override
  {
    return "stub-bound";
  }
  const char *description() const override
  {
    return "LSCM; charts of more than k faces rejected OverBound";
  }
  uv::MethodTraits traits() const override
  {
    uv::MethodTraits t;
    t.param = true;
    return t;
  }
  void run(const uv::MethodInput &in, uv::MethodOutput &out) const override
  {
    uv::find_method("lscm")->run(in, out);
    for (uint32_t c = 0; c < in.cs->chart_count(); c++) {
      if (out.chart[int(c)].status == MethodStatus::Ok && in.cs->chart(c).face_count() > k) {
        out.report[int(c)].accept = uv::AcceptCode::OverBound;
        out.chart[int(c)] = {MethodStatus::Failed, "stub: over the bound"};
      }
    }
  }
};

/* ---- tests ---- */

void test_added_seams()
{
  /* a 3 x 3 grid with a seam row marked, against the unmarked grid with the same edges added */
  test::UvTestMesh marked = grid(3);
  for (uint32_t x = 0; x < 3; x++) {
    marked.layouts[0].seams.append({uint32_t(1 * 4 + x), uint32_t(1 * 4 + x + 1)});
  }
  Built a, b;
  build(marked, a);
  build(grid(3), b);
  UT_CHECK(a.ok && b.ok);
  const uv::LayoutView va = uv::LayoutView::of(a.k, "main");
  util::Vector<uint8_t> add;
  add.resize(int(b.k.edges.capacity()));
  uint32_t n = 0;
  for (uint32_t e = 0; e < b.k.edges.capacity(); e++) {
    add[int(e)] = va.is_seam(e);
    n += add[int(e)];
  }
  UT_CHECK(n == 3);
  uv::ChartOptions co;
  uv::ChartSet ca, cb, cc;
  UT_CHECK(uv::build_chart_set(a.k, "main", co, ca, {}, &a.tc) == uv::ChartBuildCode::Ok);
  co.added_seams = std::span<const uint8_t>(add.data(), add.size());
  UT_CHECK(uv::build_chart_set(b.k, "main", co, cb, {}, &b.tc) == uv::ChartBuildCode::Ok);
  UT_CHECK(ca.same_as(cb));
  /* an empty span is the layout's seams alone */
  uv::ChartOptions plain;
  UT_CHECK(uv::build_chart_set(b.k, "main", plain, cc, {}, &b.tc) == uv::ChartBuildCode::Ok);
  UT_CHECK(cc.chart_count() == 1 && !cc.same_as(cb));
}

/* cut until every chart is a disk or a disk with holes; returns the kinds seen */
void cut_to_disks(const Built &b, ChartClass start, uv::CutKind first, const char *what)
{
  const uv::LayoutView view = uv::LayoutView::of(b.k, "main");
  util::Vector<uint8_t> added;
  added.resize(int(b.k.edges.capacity()));
  uv::ChartOptions co;
  co.added_seams = std::span<const uint8_t>(added.data(), added.size());
  uv::ChartSet cs;
  UT_CHECK(uv::build_chart_set(b.k, "main", co, cs, {}, &b.tc) == uv::ChartBuildCode::Ok);
  UT_CHECK(cs.chart_count() == 1);
  UT_CHECK(cs.info[0].cls == start);
  bool disks = false;
  for (int pass = 0; pass <= uv::kMaxCutPasses && !disks; pass++) {
    disks = true;
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      util::Vector<uint32_t> edges;
      const uv::CutKind kind = uv::plan_cut(b.k, view, co.added_seams, cs, c, edges);
      if (pass == 0) {
        UT_CHECK(kind == first);
      }
      if (kind != uv::CutKind::None) {
        disks = false;
        UT_CHECK(edges.size() > 0);
      }
      for (const uint32_t e : edges) {
        added[int(e)] = 1;
      }
    }
    if (!disks) {
      cs = uv::ChartSet();
      UT_CHECK(uv::build_chart_set(b.k, "main", co, cs, {}, &b.tc) == uv::ChartBuildCode::Ok);
    }
  }
  UT_CHECK(disks);
  for (uint32_t c = 0; c < cs.chart_count(); c++) {
    const ChartClass cls = cs.info[int(c)].cls;
    UT_CHECK(cls == ChartClass::Disk || cls == ChartClass::DiskWithHoles);
    if (verbose) {
      printf("%s: chart %u %s, chi %d, b %u\n", what, c, uv::chart_class_name(cls), cs.info[int(c)].chi,
             cs.info[int(c)].b);
    }
  }
}

void test_cuts()
{
  Built b;
  build(cube(), b);
  cut_to_disks(b, ChartClass::Closed, uv::CutKind::Path, "cube");
  Built t;
  build(tetra(), t);
  cut_to_disks(t, ChartClass::Closed, uv::CutKind::Path, "tetrahedron");
  Built to;
  build(torus(false), to);
  cut_to_disks(to, ChartClass::Handles, uv::CutKind::CutGraph, "torus");
  Built th;
  build(torus(true), th);
  cut_to_disks(th, ChartClass::Handles, uv::CutKind::CutGraph, "torus with a hole");
  Built mb;
  build(moebius(8), mb);
  cut_to_disks(mb, ChartClass::NonOrientable, uv::CutKind::Orient, "moebius");
}

void test_pipeline_cuts()
{
  /* the pipeline cuts a closed tetrahedron and lays it out; LSCM requested */
  Built t;
  build(tetra(), t);
  uv::SeamOptions o;
  o.chain.requested = uv::find_method("lscm");
  uv::SeamResult r;
  UT_CHECK(run(t, o, r));
  UT_CHECK(r.report.root.size() == 1);
  UT_CHECK(r.report.root[0].cut == uv::CutKind::Path);
  UT_CHECK(r.cut_edges.size() >= 2);
  UT_CHECK(r.report.root[0].step != ChainStep::None);
}

void test_feedback()
{
  Built g;
  build(grid(4), g);
  StubBound stub;
  stub.k = 4;
  uv::SeamOptions o;
  o.chain.requested = &stub;
  uv::SeamResult r;
  UT_CHECK(run(g, o, r));
  const uv::SeamRoot &root = r.report.root[0];
  UT_CHECK(root.splits >= 1);
  UT_CHECK(root.step == ChainStep::Requested);
  UT_CHECK(root.status == MethodStatus::Ok);
  UT_CHECK(root.pieces >= 4 && root.pieces <= 16);
  UT_CHECK(r.report.ended_at[4] == 0 && r.report.ended_at[5] == 0);
  UT_CHECK(r.split_edges.size() > 0 && r.face_edges.size() == 0);
  for (const uv::SeamPiece &p : r.report.piece) {
    UT_CHECK(p.faces <= 4);
  }

  /* k = 0: every split piece is rejected until the rounds run out, then step 4 */
  stub.k = 0;
  uv::SeamResult r0;
  UT_CHECK(run(g, o, r0));
  UT_CHECK(r0.report.root[0].rounds == r0.report.root[0].limit);
  UT_CHECK(r0.report.root[0].limit == 4); /* ceil(log2 16) */
  UT_CHECK(r0.report.ended_at[1] == 0);
  UT_CHECK(r0.report.exhausted > 0);
  UT_CHECK(r0.report.root[0].pieces == 16);
  UT_CHECK(r0.report.root[0].step >= ChainStep::Faces);
}

void test_per_chart()
{
  /* a strip accepted at step 1 beside a chart that is split (stub) and a cube that is cut */
  test::UvTestMesh strip;
  uvcases::flat_grid(strip, 2, 1);
  strip.layout("main");
  const test::UvTestMesh m = both(both(strip, grid(4), 5.0), cube(), 12.0);
  Built b;
  build(m, b);
  StubBound stub;
  stub.k = 4;
  uv::SeamOptions o;
  o.chain.requested = &stub;
  o.chain.lscm = uv::find_method("lscm");
  uv::SeamResult r;
  UT_CHECK(run(b, o, r));
  UT_CHECK(r.report.root.size() == 3);
  /* roots are numbered by their smallest face row: find them by size */
  const uv::SeamRoot *rs = nullptr, *rg = nullptr, *rc = nullptr;
  for (const uv::SeamRoot &x : r.report.root) {
    (x.faces == 2 ? rs : x.faces == 16 ? rg : rc) = &x;
  }
  UT_CHECK(rs && rg && rc);
  UT_CHECK(rg->splits >= 1);
  UT_CHECK(rc->cls == ChartClass::Closed && rc->cuts >= 1);
  const util::Vector<float2> all = by_coedge(b.k, r.charts, std::span<const float2>(r.uv.data(), r.uv.size()));

  /* the strip's faces alone */
  util::Vector<uint32_t> strip_faces;
  for (uint32_t p = 0; p < 2; p++) {
    strip_faces.append(b.br.face_of[int(p)]);
  }
  uv::SeamResult ra;
  UT_CHECK(run(b, o, ra, std::span<const uint32_t>(strip_faces.data(), strip_faces.size())));
  const util::Vector<float2> alone = by_coedge(b.k, ra.charts, std::span<const float2>(ra.uv.data(), ra.uv.size()));
  uint32_t compared = 0, differ = 0;
  for (uint32_t i = 0; i < ra.charts.corner_count(); i++) {
    const uint32_t co = ra.charts.corner_coedge[int(i)];
    compared++;
    differ += !same_bits(all[int(co)], alone[int(co)]);
  }
  UT_CHECK(compared == 8 && differ == 0);
  UT_CHECK(rs->step == ChainStep::Requested && rs->pieces == 1);
}

void test_off_is_parameterize()
{
  const test::UvTestMesh meshes[] = {both(grid(3), cube(), 6.0), tetra(), torus(true)};
  for (const test::UvTestMesh &m : meshes) {
    Built b;
    build(m, b);
    uv::SeamOptions o;
    o.cuts = false;
    o.feedback = false;
    uv::SeamResult r;
    UT_CHECK(run(b, o, r));
    uv::ParamResult p;
    UT_CHECK(uv::parameterize(b.k, "main", b.tc, o.chain, p) == uv::ChartBuildCode::Ok);
    const util::Vector<float2> x = by_coedge(b.k, r.charts, std::span<const float2>(r.uv.data(), r.uv.size()));
    uint32_t differ = 0;
    for (uint32_t i = 0; i < p.charts.corner_count(); i++) {
      differ += !same_bits(x[int(p.charts.corner_coedge[int(i)])], p.corner_uv[int(i)]);
    }
    UT_CHECK(differ == 0);
    UT_CHECK(r.cut_edges.size() == 0 && r.split_edges.size() == 0);
  }
}

void test_write_added_seams()
{
  Built b;
  build(both(cube(), torus(false), 6.0), b);
  uv::SeamOptions o;
  o.chain.requested = uv::find_method("lscm");
  uv::SeamResult r;
  UT_CHECK(run(b, o, r));
  const util::Vector<uint32_t> seams = r.added_seams();
  UT_CHECK(seams.size() > 0);
  UT_CHECK(uv::write_added_seams(b.k, "main", std::span<const uint32_t>(seams.data(), seams.size())));
  UT_CHECK(!uv::write_added_seams(b.k, "nosuch", std::span<const uint32_t>(seams.data(), seams.size())));
  uv::ChartOptions co;
  co.exclude_near_degenerate = true;
  uv::ChartSet cs;
  topo::TessCache<double> tc;
  tc.build(b.k);
  UT_CHECK(uv::build_chart_set(b.k, "main", co, cs, {}, &tc) == uv::ChartBuildCode::Ok);
  UT_CHECK(cs.same_as(r.charts));
}

/* a real case: T9 kind 0, a slit from the boundary whose sides touch */
void test_overlap_split()
{
  const uvcases::CaseDef *def = uvcases::find_case("T9");
  UT_CHECK(def != nullptr);
  if (!def) {
    return;
  }
  uvcases::CaseRun run_def;
  run_def.def = def;
  run_def.point = 0;
  uvcases::CaseOut o;
  UT_CHECK(uvcases::generate(run_def, o));
  Built b;
  build(o.mesh, b);
  UT_CHECK(b.ok);
  uv::SeamOptions so;
  uv::SeamResult r;
  const std::string_view layout(o.mesh.layouts[0].name.c_str());
  UT_CHECK(uv::unwrap_seams(b.k, layout, b.tc, so, r) == uv::ChartBuildCode::Ok);
  check_result(r);
  UT_CHECK(r.report.splits >= 1);
  bool overlaps_first = false;
  for (const uv::SeamPiece &p : r.report.piece) {
    overlaps_first |= p.round > 0;
  }
  UT_CHECK(overlaps_first);
}

} // namespace

int main(int argc, char **argv)
{
  for (int i = 1; i < argc; i++) {
    verbose |= std::string_view(argv[i]) == "-v";
  }
  topo::register_column_types();
  test_added_seams();
  test_cuts();
  test_pipeline_cuts();
  test_feedback();
  test_per_chart();
  test_off_is_parameterize();
  test_write_added_seams();
  test_overlap_split();
  return ut_test_end();
}
