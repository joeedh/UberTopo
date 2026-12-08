/* Packing (plan 2026-12-03-uv-phase3 W16; docs/plans/2026-12-08-uv-w16-packing.md),
 * on small inputs:
 *  - coverage: a square and a triangle at known phases, edges that only
 *    touch a pixel don't cover it, the half-texel growth; dilation;
 *  - the minimum-area rectangle of a turned rectangle;
 *  - equal squares (Shape and Skyline): no padding violation, one page;
 *  - a chart too large for a page at a fixed density is Shrunk; a page limit
 *    lowers the density; padding that can't fit gives Overflow and leaves
 *    the placed charts' padding intact;
 *  - a chart of zero UV area is refused and doesn't move the others;
 *  - a pinned chart (P8) is only translated, or kept in place;
 *  - groups (K6) take disjoint pages; plain pages and lightmap mode;
 *  - two runs give the same bytes.
 *
 * Usage: test_uv_pack [-v] */

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/uv_mesh.h"
#include "support/uv_pack_input.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/pack/pack.h"
#include "ubertopo/uv/pack/place.h"
#include "ubertopo/uv/pack/raster.h"
#include "ubertopo/uv/seam_pipeline.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double2;
using litestl::math::float2;
namespace uvcases = test::uvcases;
namespace util = litestl::util;
namespace pk = uv::packing;

namespace {

bool verbose = false;

/* a built mesh, its chart set and isometric or input UVs */
struct Built {
  topo::Complex<double> k;
  topo::TessCache<double> tc;
  uv::ChartSet cs;
  util::Vector<float2> uv;
  util::Vector<uint32_t> group;
};

bool build(const test::UvTestMesh &m, Built &b, bool input_uvs = false, uv::ChartMode mode = uv::ChartMode::Seams)
{
  test::UvBuildReport br;
  if (!test::build_complex(m, b.k, br)) {
    return false;
  }
  b.tc.build(b.k);
  uv::ChartOptions co;
  co.mode = mode;
  if (uv::build_chart_set(b.k, "main", co, b.cs, {}, &b.tc) != uv::ChartBuildCode::Ok) {
    return false;
  }
  if (input_uvs) {
    test::layout_uvs(b.k, "main", b.cs, b.uv);
  }
  else {
    test::iso_uvs(b.cs, b.uv);
  }
  test::front_groups(b.k, b.group);
  return true;
}

bool build_case(const char *id, uint32_t point, Built &b, bool input_uvs, uv::ChartMode mode = uv::ChartMode::Seams)
{
  uvcases::CaseRun run;
  run.def = uvcases::find_case(id);
  run.point = point;
  uvcases::CaseOut o;
  return run.def && uvcases::generate(run, o) && build(o.mesh, b, input_uvs, mode);
}

/* n separate squares of side s, in a row */
test::UvTestMesh squares(uint32_t n, double s)
{
  test::UvTestMesh m;
  for (uint32_t i = 0; i < n; i++) {
    const double x = 2.0 * s * i;
    m.polygon({{m.vertex(x, 0, 0), m.vertex(x + s, 0, 0), m.vertex(x + s, s, 0), m.vertex(x, s, 0)}});
  }
  m.layout("main");
  return m;
}

uv::PackCheck check(const Built &b, const uv::PackOptions &o, const uv::PackResult &r)
{
  uv::PackCheck c;
  uv::measure_pack(b.cs, std::span<const float2>(b.uv.data(), b.uv.size()), o, r, c);
  if (verbose) {
    util::string s;
    uv::format_pack_report(r.report, s);
    printf("%s  check: pages %u, violations %u, min gap %d, waste %.4f, mixed %u, pinned rescaled %u\n", s.c_str(),
           c.pages, c.padding_violations, c.min_gap, c.waste, c.mixed_pages, c.pinned_rescaled);
  }
  return c;
}

void run(const Built &b, const uv::PackOptions &o, uv::PackResult &r)
{
  uv::pack(b.cs, std::span<const float2>(b.uv.data(), b.uv.size()), o, r);
}

bool all_finite(const uv::PackResult &r)
{
  for (const float2 &q : r.uv) {
    if (!uv::finite_uv(q)) {
      return false;
    }
  }
  return true;
}

void test_raster()
{
  const double2 sq[] = {double2(0, 0), double2(2, 0), double2(2, 2), double2(0, 2)};
  const std::array<uint32_t, 3> st[] = {{0, 1, 2}, {0, 2, 3}};
  pk::Mask m;
  pk::raster_tris(sq, st, 0.0, m);
  UT_CHECK(m.pixels == 4 && m.y0 == 0 && m.h() == 2 && m.xmin == 0 && m.xmax == 2);
  pk::raster_tris(sq, st, 0.5, m);
  UT_CHECK(m.pixels == 16 && m.y0 == -1 && m.xmin == -1 && m.xmax == 3);
  /* a triangle (0,0) (4,0) (0,4): pixel (i, j) covered iff i + j < 4 (the hypotenuse x + y = 4 only touches
   * the corner of pixel i + j = 3's neighbour) */
  const double2 tr[] = {double2(0, 0), double2(4, 0), double2(0, 4)};
  const std::array<uint32_t, 3> tt[] = {{0, 1, 2}};
  pk::raster_tris(tr, tt, 0.0, m);
  UT_CHECK(m.pixels == 10);
  /* off-grid phase: a unit square at (0.5, 0.5) covers 4 pixels */
  const double2 sh[] = {double2(0.5, 0.5), double2(1.5, 0.5), double2(1.5, 1.5), double2(0.5, 1.5)};
  pk::raster_tris(sh, st, 0.0, m);
  UT_CHECK(m.pixels == 4);
  pk::Mask d;
  pk::raster_tris(sq, st, 0.0, m);
  pk::dilate(m, 1, d);
  UT_CHECK(d.pixels == 16 && d.y0 == -1 && d.xmin == -1 && d.xmax == 3);
  pk::dilate(m, 0, d);
  UT_CHECK(d.same_as(m));
}

void test_rect()
{
  /* a 4 x 1 rectangle turned by (3, 4) / 5 */
  const double c = 0.6, s = 0.8;
  util::Vector<double2> p;
  for (const double2 q : {double2(0, 0), double2(4, 0), double2(4, 1), double2(0, 1), double2(2, 0.5)}) {
    p.append(double2(c * q[0] - s * q[1], s * q[0] + c * q[1]));
  }
  const double2 d = pk::min_area_rect_dir(std::span<const double2>(p.data(), p.size()));
  double ulo = 1e9, uhi = -1e9, vlo = 1e9, vhi = -1e9;
  for (const double2 &q : p) {
    const double u = d[0] * q[0] + d[1] * q[1], v = -d[1] * q[0] + d[0] * q[1];
    ulo = std::min(ulo, u);
    uhi = std::max(uhi, u);
    vlo = std::min(vlo, v);
    vhi = std::max(vhi, v);
  }
  UT_CHECK(std::fabs((uhi - ulo) * (vhi - vlo) - 4.0) < 1e-12);
}

void test_squares()
{
  Built b;
  UT_CHECK(build(squares(100, 1.0), b));
  for (const uv::Placement pl : {uv::Placement::Shape, uv::Placement::Skyline}) {
    uv::PackOptions o;
    o.resolution = 512;
    o.placement = pl;
    uv::PackResult r;
    run(b, o, r);
    const uv::PackCheck c = check(b, o, r);
    UT_CHECK(r.report.placed == 100 && r.report.page.size() == 1);
    UT_CHECK(c.pages == 1 && c.padding_violations == 0 && c.mixed_pages == 0);
    UT_CHECK(c.min_gap < 0 || c.min_gap >= 4);
    UT_CHECK(c.waste < 0.5);
    UT_CHECK(all_finite(r));
    UT_CHECK(r.report.texel_cv < 1e-6);
    /* determinism */
    uv::PackResult r2;
    run(b, o, r2);
    UT_CHECK(r2.uv.size() == r.uv.size() && memcmp(r2.uv.data(), r.uv.data(), r.uv.size() * sizeof(float2)) == 0);
  }
}

void test_density_and_overflow()
{
  Built b;
  UT_CHECK(build(squares(8, 1.0), b));
  {
    /* fixed density, no limit: 200 texels a metre on 256 pages: one chart a page */
    uv::PackOptions o;
    o.resolution = 256;
    o.density_mode = uv::DensityMode::Fixed;
    o.density = 200.0;
    uv::PackResult r;
    run(b, o, r);
    const uv::PackCheck c = check(b, o, r);
    UT_CHECK(r.report.page.size() == 8 && c.pages == 8 && c.padding_violations == 0);
    UT_CHECK(r.report.page[1].udim == 1002);
    /* with a limit of 2 pages, the density drops */
    o.max_pages = 2;
    run(b, o, r);
    const uv::PackCheck c2 = check(b, o, r);
    UT_CHECK(r.report.page.size() == 2 && c2.padding_violations == 0 && r.report.density < 200.0 &&
             r.report.placed == 8);
  }
  {
    /* too large: 1000 texels a metre on a 256 page */
    uv::PackOptions o;
    o.resolution = 256;
    o.density_mode = uv::DensityMode::Fixed;
    o.density = 1000.0;
    uv::PackResult r;
    run(b, o, r);
    const uv::PackCheck c = check(b, o, r);
    UT_CHECK(r.report.shrunk == 8 && c.padding_violations == 0 && r.report.page.size() == 8);
  }
  {
    /* 8 charts on a 16-texel page with 6 texels of padding can't all fit */
    uv::PackOptions o;
    o.resolution = 16;
    o.padding = 6.0;
    uv::PackResult r;
    run(b, o, r);
    const uv::PackCheck c = check(b, o, r);
    UT_CHECK(r.report.overflow > 0 && r.report.placed + r.report.overflow == 8);
    UT_CHECK(c.padding_violations == 0 && all_finite(r));
  }
}

/* four unit squares and a half one (the last chart, and the last placed) */
test::UvTestMesh four_and_half()
{
  test::UvTestMesh m;
  for (uint32_t i = 0; i < 5; i++) {
    const double x = 2.0 * i, s = i < 4 ? 1.0 : 0.5;
    m.polygon({{m.vertex(x, 0, 0), m.vertex(x + s, 0, 0), m.vertex(x + s, s, 0), m.vertex(x, s, 0)}});
  }
  m.layout("main");
  return m;
}

void test_zero_area()
{
  Built b, z;
  UT_CHECK(build(four_and_half(), b) && build(four_and_half(), z));
  const uint32_t zc = 4;
  /* a fixed density: Fit's density is shared, so dropping a chart may raise it (pack.h) */
  uv::PackOptions o;
  o.resolution = 256;
  o.density_mode = uv::DensityMode::Fixed;
  o.density = 50.0;
  uv::PackResult r0, r1;
  run(b, o, r0);
  for (uint32_t u = z.cs.uv_off[zc]; u < z.cs.uv_off[zc + 1]; u++) {
    z.uv[int(u)] = float2(0.25f, 0.25f);
  }
  run(z, o, r1);
  UT_CHECK(r1.report.chart[zc].status == uv::PackStatus::ZeroArea && r1.report.zero_area == 1);
  for (uint32_t u = z.cs.uv_off[zc]; u < z.cs.uv_off[zc + 1]; u++) {
    UT_CHECK(r1.uv[int(u)][0] == 0.25f && r1.uv[int(u)][1] == 0.25f);
  }
  /* the others are bit for bit where they were */
  UT_CHECK(memcmp(r0.uv.data(), r1.uv.data(), z.cs.uv_off[zc] * sizeof(float2)) == 0);
  UT_CHECK(check(z, o, r1).padding_violations == 0);
}

void test_pinned()
{
  Built b;
  UT_CHECK(build_case("P8", 0, b, true));
  uv::PackOptions o;
  uv::PackResult r;
  run(b, o, r);
  const uv::PackCheck c = check(b, o, r);
  UT_CHECK(r.report.pinned == 1 && c.pinned_rescaled == 0 && c.padding_violations == 0);
  bool any_pinned = false;
  for (const uv::PackChart &pc : r.report.chart) {
    any_pinned = any_pinned || pc.status == uv::PackStatus::PinnedPlaced;
  }
  UT_CHECK(any_pinned);
  o.keep_pinned_in_place = true;
  run(b, o, r);
  const uv::PackCheck k = check(b, o, r);
  UT_CHECK(k.pinned_rescaled == 0 && k.padding_violations == 0);
  for (uint32_t ch = 0; ch < b.cs.chart_count(); ch++) {
    if (r.report.chart[int(ch)].status != uv::PackStatus::PinnedKept) {
      continue;
    }
    for (uint32_t u = b.cs.uv_off[int(ch)]; u < b.cs.uv_off[int(ch) + 1]; u++) {
      UT_CHECK(r.uv[int(u)][0] == b.uv[int(u)][0] && r.uv[int(u)][1] == b.uv[int(u)][1]);
    }
  }
}

void test_groups_and_modes()
{
  Built b;
  UT_CHECK(build_case("K6", 0, b, false));
  UT_CHECK(b.group.size() != 0);
  uv::PackOptions o;
  o.face_group = std::span<const uint32_t>(b.group.data(), b.group.size());
  uv::PackResult r;
  run(b, o, r);
  const uv::PackCheck c = check(b, o, r);
  UT_CHECK(r.report.page.size() == 2 && c.pages == 2 && c.mixed_pages == 0 && c.padding_violations == 0);
  UT_CHECK(r.report.page[0].group != r.report.page[1].group);
  /* without groups both charts share a page */
  uv::PackOptions one;
  run(b, one, r);
  UT_CHECK(r.report.page.size() == 1);
  /* plain pages: UVs in [0, 1] */
  o.pages = uv::PageKind::Plain;
  run(b, o, r);
  bool unit = true;
  for (const float2 &q : r.uv) {
    unit = unit && q[0] >= 0.0f && q[0] <= 1.0f && q[1] >= 0.0f && q[1] <= 1.0f;
  }
  UT_CHECK(unit && check(b, o, r).padding_violations == 0);
  /* lightmap: K5 at 64 texels, padding 2, unwrapped (the massing model isn't flat) */
  Built l;
  UT_CHECK(build_case("K5", 0, l, false));
  uv::SeamResult sr;
  UT_CHECK(uv::unwrap_seams(l.k, "main", l.tc, uv::SeamOptions(), sr) == uv::ChartBuildCode::Ok);
  l.cs = std::move(sr.charts);
  l.uv = std::move(sr.uv);
  uv::PackOptions lm;
  lm.mode = uv::PackMode::Lightmap;
  lm.resolution = 64;
  uv::PackResult lr;
  run(l, lm, lr);
  const uv::PackCheck lc = check(l, lm, lr);
  UT_CHECK(lr.report.page.size() == 1 && lc.padding_violations == 0 && lr.report.placed == 11);
}

} // namespace

int main(int argc, char **argv)
{
  for (int i = 1; i < argc; i++) {
    verbose |= std::string_view(argv[i]) == "-v";
  }
  topo::register_column_types();
  test_raster();
  test_rect();
  test_squares();
  test_density_and_overflow();
  test_zero_area();
  test_pinned();
  test_groups_and_modes();
  return ut_test_end();
}
