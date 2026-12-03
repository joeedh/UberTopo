/* ChartSet, continued (plan 2026-12-02-uv-generation §4.4a, W3a), for
 * double, float and Lattice:
 *  - islands of input UVs: -0 joins +0; a different, unset or faulty UV
 *    doesn't join, and unset and faulty corners are reported; seams are not
 *    read;
 *  - excluded faces (Virtual, Aperture unless included, NoTess), a
 *    non-manifold edge made a seam and reported, and an explicit scope with
 *    repeats and dead rows;
 *  - the result doesn't depend on the thread count, on a grid with random
 *    seams and fronts and on 400 one-quad charts (case K1's shape); with or
 *    without the caller's cache. */

#include <bit>
#include <cmath>
#include <limits>

#include "litestl/util/task.h"
#include "support/splitmix64.h"
#include "support/uv_chart_check.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvc;
using litestl::test::SplitMix64;
using test::UvTestLayout;
using test::UvTestMesh;
using uv::ChartMode;
using uv::ExcludeCode;

namespace {

constexpr float kInf = std::numeric_limits<float>::infinity();

/* ---- islands ---- */

/* two unit quads side by side, UV = (x, y) at every corner; corners: quad 0
 * is 0..3 from (0, 0) counter-clockwise, quad 1 is 4..7 from (1, 0). The
 * shared edge runs (1, 0)-(1, 1): corners 1, 2 on quad 0 and 4, 7 on quad 1 */
UvTestMesh island_pair()
{
  UvTestMesh m;
  grid(m, 2, 1);
  UvTestLayout &l = m.layout("main");
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    const double3 &p = m.positions[int(m.corner_vert[int(c)])];
    l.uv[int(c)] = float2(float(p[0]), float(p[1]));
  }
  return m;
}

template <geom::CoordType C> uint32_t islands(const Case<C> &kc, ChartSet &cs)
{
  UT_CHECK(kc.ok);
  uv::ChartOptions opt;
  opt.mode = ChartMode::Islands;
  UT_CHECK(kc.charts(cs, opt) == uv::ChartBuildCode::Ok);
  UT_CHECK(checked(kc, cs));
  return cs.chart_count();
}

template <geom::CoordType C> void test_islands()
{
  ChartSet cs;
  /* continuous */
  {
    const UvTestMesh m = island_pair();
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 1 && cs.uv_count() == 6 && cs.uv_issues.size() == 0);
    UT_CHECK(cs.mode == ChartMode::Islands);
  }
  /* -0 equals +0 */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].uv[4] = float2(1.0f, -0.0f);
    UT_CHECK(std::bit_cast<uint32_t>(m.layouts[0].uv[4][1]) != std::bit_cast<uint32_t>(m.layouts[0].uv[1][1]));
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 1 && cs.uv_count() == 6);
  }
  /* a different UV at one end: the edge doesn't join */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].uv[7] = float2(1.5f, 1.0f);
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 2 && cs.uv_count() == 8 && cs.uv_issues.size() == 0);
  }
  /* unset on the shared edge: no join, reported */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].uv[7] = uv::unset_uv();
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 2);
    UT_CHECK(cs.uv_issues.size() == 1 && cs.uv_issues[0].coedge == kc.rep.coedge_of[7] &&
             cs.uv_issues[0].state == uv::UvState::Unset);
  }
  /* a fault away from the shared edge: still one island, reported */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].uv[0] = float2(kInf, 0.0f);
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 1);
    UT_CHECK(cs.uv_issues.size() == 1 && cs.uv_issues[0].coedge == kc.rep.coedge_of[0] &&
             cs.uv_issues[0].state == uv::UvState::Fault);
  }
  /* the same fault on both sides: faults agree with nothing */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].uv[2] = float2(kInf, 1.0f);
    m.layouts[0].uv[7] = float2(kInf, 1.0f);
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 2 && cs.uv_issues.size() == 2);
  }
  /* NaN pairs with equal payloads don't agree either */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].uv[2] = uv::unset_uv();
    m.layouts[0].uv[7] = uv::unset_uv();
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 2 && cs.uv_issues.size() == 2);
  }
  /* seams aren't read in Islands mode, and are in Seams mode */
  {
    UvTestMesh m = island_pair();
    m.layouts[0].seams.append({1, 4});
    const Case<C> kc(m);
    UT_CHECK(islands(kc, cs) == 1);
    ChartSet sm;
    UT_CHECK(kc.charts(sm) == uv::ChartBuildCode::Ok && sm.chart_count() == 2);
  }
  /* an island's UV vertices carry one UV each (classes join only equal UVs) */
  {
    UvTestMesh m;
    grid(m, 4, 4);
    UvTestLayout &l = m.layout("main");
    SplitMix64 rng(7);
    for (uint32_t c = 0; c < m.corner_count(); c++) {
      const double3 &p = m.positions[int(m.corner_vert[int(c)])];
      /* a few corners moved: tears the islands */
      l.uv[int(c)] = rng.below(8) == 0 ? float2(float(p[0]) + 0.25f, float(p[1])) : float2(float(p[0]), float(p[1]));
    }
    const Case<C> kc(m);
    islands(kc, cs);
    const uv::LayoutView view = uv::LayoutView::of(kc.k, "main");
    for (uint32_t u = 0; u < cs.uv_count(); u++) {
      const auto cos = cs.coedges_of_uv(u);
      for (const uint32_t co : cos) {
        UT_CHECK(view.uv(co)[0] == view.uv(cos[0])[0] && view.uv(co)[1] == view.uv(cos[0])[1]);
      }
    }
  }
}

/* ---- excluded faces, forced seams and the scope ---- */

template <geom::CoordType C> void test_excluded()
{
  UvTestMesh m;
  grid(m, 2, 1); /* polygons 0, 1 */
  auto quad = [&](double x, uint8_t flags) {
    const uint32_t a = m.vertex(x, 0, 0), b = m.vertex(x + 1, 0, 0), c = m.vertex(x + 1, 1, 0),
                   d = m.vertex(x, 1, 0);
    return m.polygon({{a, b, c, d}}, flags);
  };
  const uint32_t pv = quad(4, topo::face_flags::Virtual);   /* 2 */
  const uint32_t pa = quad(6, topo::face_flags::Aperture);  /* 3 */
  /* a pentagram: the builder accepts it, T(f) doesn't exist (NotProjectable) */
  uint32_t star[5];
  const double sx[5] = {0, 0.59, -0.95, 0.95, -0.59}, sy[5] = {1, -0.81, 0.31, 0.31, -0.81};
  for (int i = 0; i < 5; i++) {
    star[i] = m.vertex(10 + sx[i], sy[i], 0);
  }
  const uint32_t ps = m.polygon({{star[0], star[1], star[2], star[3], star[4]}}); /* 4 */
  /* three triangles on one edge */
  const uint32_t p = m.vertex(20, 0, 0), q = m.vertex(20, 1, 0);
  const uint32_t a1 = m.vertex(21, 0.5, 0), a2 = m.vertex(19, 0.5, 0), a3 = m.vertex(20, 0.5, 1);
  const uint32_t t0 = m.polygon({{p, q, a1}}), t1 = m.polygon({{q, p, a2}}), t2 = m.polygon({{p, q, a3}});
  m.layout("main");
  Case<C> kc(m);
  UT_CHECK(kc.ok);
  if (!kc.ok) {
    return;
  }
  UT_CHECK(kc.tc.status(kc.face(ps)) == topo::TessFaceStatus::NoTess);
  topo::EdgeRef pq;
  kc.k.for_each_edge_at(topo::VertRef(kc.vert(p)), [&](topo::EdgeRef e) {
    const auto vs = kc.k.edge_verts(e);
    if (vs[0].i == kc.vert(q) || vs[1].i == kc.vert(q)) {
      pq = e;
    }
  });

  ChartSet cs;
  UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
  /* the quads, and each triangle on its own */
  UT_CHECK(cs.chart_count() == 4);
  UT_CHECK(cs.forced_seams.size() == 1 && cs.forced_seams[0] == pq.i);
  UT_CHECK(cs.excluded.size() == 3);
  auto excluded_as = [&](const ChartSet &s, uint32_t f, ExcludeCode code) {
    for (const uv::ExcludedFace &x : s.excluded) {
      if (x.face == f) {
        return x.code == code;
      }
    }
    return false;
  };
  UT_CHECK(excluded_as(cs, kc.face(pv), ExcludeCode::Virtual));
  UT_CHECK(excluded_as(cs, kc.face(pa), ExcludeCode::Aperture));
  UT_CHECK(excluded_as(cs, kc.face(ps), ExcludeCode::NoTess));
  for (const uv::ExcludedFace &x : cs.excluded) {
    UT_CHECK(cs.chart_of_face[int(x.face)] == topo::NONE);
    if (x.code == ExcludeCode::NoTess) {
      UT_CHECK(x.reason == topo::TessStatus::NotProjectable);
    }
  }
  for (int i = 1; i < cs.excluded.size(); i++) {
    UT_CHECK(cs.excluded[i - 1].face < cs.excluded[i].face);
  }
  for (const uint32_t t : {t0, t1, t2}) {
    UT_CHECK(cs.chart(cs.chart_of_face[int(kc.face(t))]).uv_count() == 3);
  }

  /* apertures included */
  uv::ChartOptions inc;
  inc.include_apertures = true;
  UT_CHECK(kc.charts(cs, inc) == uv::ChartBuildCode::Ok && checked(kc, cs));
  UT_CHECK(cs.chart_count() == 5 && cs.excluded.size() == 2 && !excluded_as(cs, kc.face(pa), ExcludeCode::Aperture));

  /* an explicit scope: repeats ignored, dead rows reported, faces outside it
   * are boundary */
  {
    const uint32_t scope[] = {kc.face(1), kc.face(0), kc.face(0), kc.face(pv), 9999u};
    UT_CHECK(kc.charts(cs, {}, scope) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1 && cs.faces.size() == 2 && cs.uv_count() == 6);
    UT_CHECK(cs.excluded.size() == 2 && excluded_as(cs, 9999u, ExcludeCode::NotLive) &&
             excluded_as(cs, kc.face(pv), ExcludeCode::Virtual));
    const uint32_t one[] = {kc.face(0)};
    UT_CHECK(kc.charts(cs, {}, one) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1 && cs.uv_count() == 4 && cs.excluded.size() == 0);
  }
  /* the non-manifold edge is listed while two of its faces are in scope */
  {
    const uint32_t two[] = {kc.face(t0), kc.face(t1)};
    UT_CHECK(kc.charts(cs, {}, two) == uv::ChartBuildCode::Ok && cs.chart_count() == 2 &&
             cs.forced_seams.size() == 1);
    const uint32_t lone[] = {kc.face(t2)};
    UT_CHECK(kc.charts(cs, {}, lone) == uv::ChartBuildCode::Ok && cs.chart_count() == 1 &&
             cs.forced_seams.size() == 0);
  }
  /* Islands mode without UVs: every corner is unset and reported */
  {
    uv::ChartOptions isl;
    isl.mode = ChartMode::Islands;
    const uint32_t q0[] = {kc.face(0), kc.face(1)};
    UT_CHECK(kc.charts(cs, isl, q0) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 2 && cs.uv_issues.size() == 8);
  }
}

/* ---- thread counts ---- */

template <geom::CoordType C> void same_for_any_thread_count(const Case<C> &kc, uint32_t min_charts)
{
  ChartSet ref;
  {
    litestl::task::ScopedBandCount one(1);
    UT_CHECK(kc.charts(ref) == uv::ChartBuildCode::Ok);
  }
  UT_CHECK(checked(kc, ref));
  UT_CHECK(ref.chart_count() >= min_charts);
  for (const int bands : {2, 3, 8, 16}) {
    litestl::task::ScopedBandCount sc(bands);
    ChartSet cs;
    UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok);
    UT_CHECK(cs.same_as(ref));
  }
  /* without the caller's cache: a private one, the same result */
  ChartSet own;
  UT_CHECK(uv::build_chart_set(kc.k, "main", {}, own) == uv::ChartBuildCode::Ok);
  UT_CHECK(own.same_as(ref));
}

template <geom::CoordType C> void test_thread_counts()
{
  /* random seams and fronts on a 24 x 24 grid */
  {
    const uint32_t n = 24;
    SplitMix64 rng(99);
    UvTestMesh m;
    Grid g{n, n};
    for (uint32_t y = 0; y <= n; y++) {
      for (uint32_t x = 0; x <= n; x++) {
        m.vertex(double(x), double(y), 0.0);
      }
    }
    for (uint32_t j = 0; j < n; j++) {
      for (uint32_t i = 0; i < n; i++) {
        if (rng.coin()) {
          m.polygon({{g.v(i, j), g.v(i, j + 1), g.v(i + 1, j + 1), g.v(i + 1, j)}});
        }
        else {
          m.polygon({{g.v(i, j), g.v(i + 1, j), g.v(i + 1, j + 1), g.v(i, j + 1)}});
        }
      }
    }
    UvTestLayout &l = m.layout("main");
    for (uint32_t y = 1; y < n; y++) {
      for (uint32_t x = 0; x < n; x++) {
        if (rng.below(100) < 45) {
          l.seams.append({g.v(x, y), g.v(x + 1, y)});
        }
        if (rng.below(100) < 45) {
          l.seams.append({g.v(y, x), g.v(y, x + 1)});
        }
      }
    }
    Case<C> kc(m);
    UT_CHECK(kc.ok);
    if (kc.ok) {
      same_for_any_thread_count(kc, 33);
    }
  }
  /* K1's shape: every edge a seam, 400 charts of one quad */
  {
    UvTestMesh m;
    const Grid g = grid(m, 20, 20);
    UvTestLayout &l = m.layout("main");
    for (uint32_t y = 0; y <= 20; y++) {
      for (uint32_t x = 0; x < 20; x++) {
        l.seams.append({g.v(x, y), g.v(x + 1, y)});
        l.seams.append({g.v(y, x), g.v(y, x + 1)});
      }
    }
    Case<C> kc(m);
    UT_CHECK(kc.ok);
    if (kc.ok) {
      same_for_any_thread_count(kc, 400);
      ChartSet cs;
      UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok && cs.chart_count() == 400 && cs.uv_count() == 1600);
    }
  }
}

template <geom::CoordType C> void run()
{
  test_islands<C>();
  test_excluded<C>();
  test_thread_counts<C>();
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
