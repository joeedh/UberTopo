/* Boundary self-intersection and overlap between charts (plan
 * 2026-12-02-uv-generation §5.2, W3), for double, float and Lattice:
 *  - two charts that cross, touch at a corner, touch along an edge, miss by
 *    one float step, lie one inside the other, or coincide;
 *  - one chart wrapped past a full turn (crossing), short of one (injective),
 *    and exactly one with its ends on top of each other (touching); a chart
 *    folded back over itself; one triangle collapsed onto a line, whose only
 *    touches are between neighbouring boundary segments (W19, mutant M28);
 *  - the even-odd point test with a hole, and segments with unset ends;
 *  - the report doesn't depend on the thread count;
 *  - stacked charts: the hit cap per chunk truncates deterministically. */

#include <cmath>

#include "litestl/util/task.h"
#include "support/splitmix64.h"
#include "support/uv_metrics_check.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvm;
using litestl::test::SplitMix64;
using test::UvTestLayout;
using test::UvTestMesh;
using uv::ChartMode;
namespace ok = uv::overlap_kind;

namespace {

constexpr double kPi = 3.14159265358979323846;

/* two unit quads apart in 3-D; quad A has UV (x, y), quad B the UV of A's
 * corners moved by @p f */
template <typename F> UvTestMesh pair(F &&f)
{
  UvTestMesh m;
  for (int q = 0; q < 2; q++) {
    const double x = q * 3.0;
    const uint32_t a = m.vertex(x, 0, 0), b = m.vertex(x + 1, 0, 0), c = m.vertex(x + 1, 1, 0),
                   d = m.vertex(x, 1, 0);
    m.polygon({{a, b, c, d}});
  }
  uvs_from_positions(m, [&](const double3 &p, uint32_t i) {
    const float2 local(float(p[0] - (i >= 4 ? 3.0 : 0.0)), float(p[1]));
    return i >= 4 ? f(local) : local;
  });
  return m;
}

template <geom::CoordType C> uint32_t pair_kind(const Measured<C> &r)
{
  const auto &cp = r.rep.overlap.chart_pairs;
  if (cp.size() == 0) {
    return 0;
  }
  UT_CHECK(cp.size() == 1 && cp[0].a == 0 && cp[0].b == 1);
  return cp[0].kind;
}

template <geom::CoordType C> void test_pairs()
{
  /* crossing squares: A's top and right edges cross B's left and bottom */
  {
    Measured<C> r(pair([](float2 u) { return float2(u[0] + 0.5f, u[1] + 0.5f); }));
    UT_CHECK(r.ok && r.cs.chart_count() == 2);
    if (r.ok) {
      UT_CHECK(pair_kind(r) == ok::Cross && r.rep.overlap.hits.size() == 2);
      for (const uv::SegmentHit &h : r.rep.overlap.hits) {
        UT_CHECK(h.kind == ok::Cross && r.rep.overlap.seg_flags[int(h.a)] == ok::Cross);
      }
      UT_CHECK(r.rep.layout.pairs_cross == 1 && r.rep.layout.charts_injective == 2);
      /* each chart on its own is fine; between charts is off: nothing */
      uv::MetricOptions o;
      o.overlap.between_charts = false;
      UT_CHECK(r.remeasure(o) && r.rep.overlap.hits.size() == 0 && r.rep.overlap.chart_pairs.size() == 0);
    }
  }
  /* touching at one corner, (1, 1) */
  {
    Measured<C> r(pair([](float2 u) { return float2(u[0] + 1.0f, u[1] + 1.0f); }));
    UT_CHECK(r.ok && pair_kind(r) == ok::Touch && r.rep.layout.pairs_touch == 1);
  }
  /* touching along an edge, x = 1 */
  {
    Measured<C> r(pair([](float2 u) { return float2(u[0] + 1.0f, u[1]); }));
    UT_CHECK(r.ok && pair_kind(r) == ok::Touch);
    bool collinear = false;
    for (const uv::SegmentHit &h : r.rep.overlap.hits) {
      UT_CHECK(h.kind == ok::Touch);
      collinear = true;
    }
    UT_CHECK(collinear);
  }
  /* a T: A's right edge ends inside B's bottom edge, and their top and
   * bottom edges overlap along y = 1 */
  {
    Measured<C> r(pair([](float2 u) { return float2(u[0] + 0.5f, u[1] + 1.0f); }));
    UT_CHECK(r.ok && pair_kind(r) == ok::Touch);
    for (const uv::SegmentHit &h : r.rep.overlap.hits) {
      UT_CHECK(h.kind == ok::Touch);
    }
  }
  /* one float step apart: nothing */
  {
    Measured<C> r(pair([](float2 u) { return float2(u[0] + 1.0f + 0x1p-23f * 2, u[1]); }));
    UT_CHECK(r.ok && pair_kind(r) == 0 && r.rep.overlap.hits.size() == 0 && r.rep.layout.charts_injective == 2);
  }
  /* B inside A, boundaries apart: only containment finds it */
  {
    Measured<C> r(pair([](float2 u) { return float2(0.25f + 0.25f * u[0], 0.25f + 0.25f * u[1]); }));
    UT_CHECK(r.ok && pair_kind(r) == ok::Contain && r.rep.overlap.hits.size() == 0);
    UT_CHECK(r.rep.layout.pairs_contain == 1);
  }
  /* B on top of A */
  {
    Measured<C> r(pair([](float2 u) { return u; }));
    UT_CHECK(r.ok && pair_kind(r) == ok::Touch && r.rep.overlap.hits.size() >= 4);
  }
}

/* a strip of n quads (a grid n by 1) wrapped around the origin by @p turn
 * radians, between radii 1 and 2, counter-clockwise; with @p close_ends the
 * last column takes exactly the first column's UVs */
UvTestMesh wrapped(uint32_t n, double turn, bool close_ends = false)
{
  UvTestMesh m;
  test::uvc::grid(m, n, 1);
  uvs_from_positions(m, [&](const double3 &p, uint32_t) {
    const double i = (close_ends && p[0] == double(n)) ? 0.0 : p[0];
    const double t = turn * i / double(n), r = 2.0 - p[1];
    return float2(float(r * std::cos(t)), float(r * std::sin(t)));
  });
  return m;
}

template <geom::CoordType C> void test_self()
{
  {
    Measured<C> r(wrapped(12, 2.5 * kPi));
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      const uv::ChartMetrics &cm = r.rep.chart[0];
      UT_CHECK(cm.counts.flipped == 0 && cm.self_cross > 0 && cm.injective == 0);
      UT_CHECK(r.rep.layout.self_cross == cm.self_cross && r.rep.overlap.chart_pairs.size() == 0);
    }
  }
  {
    Measured<C> r(wrapped(12, 5.0 * kPi / 3.0));
    UT_CHECK(r.ok && r.rep.chart[0].counts.flipped == 0 && r.rep.chart[0].self_cross == 0 &&
             r.rep.chart[0].self_touch == 0 && r.rep.chart[0].injective == 1);
  }
  {
    Measured<C> r(wrapped(12, 2.0 * kPi, true));
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      const uv::ChartMetrics &cm = r.rep.chart[0];
      UT_CHECK(cm.counts.flipped == 0 && cm.self_cross == 0 && cm.self_touch > 0 && cm.injective == 0);
    }
  }
  /* one triangle collapsed onto u: every pair of its boundary segments are
   * neighbours, and two of them fold back over each other */
  {
    UvTestMesh m;
    m.vertex(0, 0, 0);
    m.vertex(2, 0, 0);
    m.vertex(1, 1, 0);
    m.polygon({{0, 1, 2}});
    uvs_from_positions(m, [](const double3 &p, uint32_t) { return float2(float(p[0]), 0.0f); });
    Measured<C> r(m);
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      const uv::ChartMetrics &cm = r.rep.chart[0];
      UT_CHECK(cm.self_touch > 0 && cm.self_cross == 0 && cm.injective == 0);
    }
  }
  /* folded: the right quad mirrored onto the left one across x = 1 */
  {
    UvTestMesh m;
    test::uvc::grid(m, 2, 1);
    uvs_from_positions(m, [](const double3 &p, uint32_t) { return float2(float(1.0 - std::fabs(p[0] - 1.0)), float(p[1])); });
    Measured<C> r(m);
    UT_CHECK(r.ok && r.cs.chart_count() == 1);
    if (r.ok) {
      const uv::ChartMetrics &cm = r.rep.chart[0];
      UT_CHECK(cm.counts.flipped == 2 && cm.self_touch > 0 && cm.self_cross == 0 && cm.injective == 0);
    }
  }
}

template <geom::CoordType C> void test_point_in_chart()
{
  /* a ring: a 3 by 3 grid without its middle cell */
  UvTestMesh m;
  test::uvc::grid(m, 3, 3, [](uint32_t i, uint32_t j) { return i == 1 && j == 1; });
  uvs_from_positions(m, [](const double3 &p, uint32_t) { return float2(float(p[0]), float(p[1])); });
  Measured<C> r(m);
  UT_CHECK(r.ok && r.cs.chart_count() == 1 && r.cs.info[0].cls == uv::ChartClass::DiskWithHoles);
  if (!r.ok) {
    return;
  }
  UT_CHECK(uv::point_in_chart(r.cs, r.uvs(), 0, float2(1.5f, 1.5f)) == 0);
  UT_CHECK(uv::point_in_chart(r.cs, r.uvs(), 0, float2(0.5f, 0.5f)) == 1);
  UT_CHECK(uv::point_in_chart(r.cs, r.uvs(), 0, float2(2.5f, 1.5f)) == 1);
  UT_CHECK(uv::point_in_chart(r.cs, r.uvs(), 0, float2(0.0f, 0.5f)) == -1);
  UT_CHECK(uv::point_in_chart(r.cs, r.uvs(), 0, float2(1.0f, 1.5f)) == -1);
  UT_CHECK(uv::point_in_chart(r.cs, r.uvs(), 0, float2(5.0f, 0.0f)) == 0);
  UT_CHECK(r.rep.chart[0].injective == 1 && r.rep.overlap.hits.size() == 0);
  /* a boundary vertex unset: its two segments are skipped */
  r.uv[0] = uv::unset_uv();
  UT_CHECK(r.remeasure({}));
  UT_CHECK(r.rep.overlap.skipped_segments == 2 && r.rep.layout.skipped_segments == 2);
  UT_CHECK(non_finite_outputs(r.rep) == 0);
}

/* K1's shape, 400 one-quad charts scattered so many overlap: the same report
 * for any thread count */
template <geom::CoordType C> void test_thread_counts()
{
  UvTestMesh m;
  const test::uvc::Grid g = test::uvc::grid(m, 20, 20);
  UvTestLayout &l = m.layout("main");
  for (uint32_t y = 0; y <= 20; y++) {
    for (uint32_t x = 0; x < 20; x++) {
      l.seams.append({g.v(x, y), g.v(x + 1, y)});
      l.seams.append({g.v(y, x), g.v(y, x + 1)});
    }
  }
  SplitMix64 rng(0x0e71a9u);
  /* each quad's corners, counter-clockwise from (i, j), at a random place
   * and size */
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    const float ox = float(rng.below(64)) / 8.0f, oy = float(rng.below(64)) / 8.0f;
    const float s = 0.25f + float(rng.below(8)) / 8.0f;
    for (uint32_t k = 0; k < 4; k++) {
      const uint32_t c = m.corner(p, 0, k);
      const float u = (k == 1 || k == 2) ? s : 0.0f, v = (k >= 2) ? s : 0.0f;
      l.uv[int(c)] = float2(ox + u, oy + v);
    }
  }
  util::Vector<MetricsReport> reps;
  for (const int bands : {1, 2, 3, 8, 16}) {
    litestl::task::ScopedBandCount sb(bands);
    Measured<C> r(m, ChartMode::Seams);
    UT_CHECK(r.ok && r.cs.chart_count() == 400);
    if (!r.ok) {
      return;
    }
    UT_CHECK(r.rep.overlap.chart_pairs.size() > 0);
    reps.append(std::move(r.rep));
  }
  for (int i = 1; i < reps.size(); i++) {
    UT_CHECK(reps[i].same_as(reps[0]));
  }
}

/* Stacked charts: every quad of a grid, each its own chart, mapped to the
 * same unit square, so every pair of charts touches and the hits grow
 * quadratically. A chunk stops at max_hits_per_chunk; the truncated report is
 * a subset of the full one, skips containment, and is the same for any
 * thread count. */
template <geom::CoordType C> void test_stacked()
{
  UvTestMesh m;
  const uint32_t n = 6;
  const test::uvc::Grid g = test::uvc::grid(m, n, n);
  UvTestLayout &l = m.layout("main");
  for (uint32_t y = 0; y <= n; y++) {
    for (uint32_t x = 0; x < n; x++) {
      l.seams.append({g.v(x, y), g.v(x + 1, y)});
      l.seams.append({g.v(y, x), g.v(y, x + 1)});
    }
  }
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    for (uint32_t k = 0; k < 4; k++) {
      l.uv[int(m.corner(p, 0, k))] = float2((k == 1 || k == 2) ? 1.0f : 0.0f, k >= 2 ? 1.0f : 0.0f);
    }
  }
  Measured<C> full(m, ChartMode::Seams);
  UT_CHECK(full.ok && full.cs.chart_count() == n * n);
  if (!full.ok) {
    return;
  }
  const uv::OverlapReport &f = full.rep.overlap;
  UT_CHECK(f.truncated_chunks == 0 && full.rep.layout.overlap_truncated == 0);
  UT_CHECK(f.chart_pairs.size() == n * n * (n * n - 1) / 2); /* every pair touches */
  UT_CHECK(full.rep.layout.segment_hits == uint32_t(f.hits.size()));
  uv::MetricOptions o;
  o.overlap.max_hits_per_chunk = 16;
  util::Vector<uv::OverlapReport> reps;
  for (const int bands : {1, 3, 16}) {
    litestl::task::ScopedBandCount sb(bands);
    Measured<C> r(m, ChartMode::Seams, o);
    UT_CHECK(r.ok);
    if (!r.ok) {
      return;
    }
    const uv::OverlapReport &t = r.rep.overlap;
    UT_CHECK(t.truncated_chunks > 0 && r.rep.layout.overlap_truncated == t.truncated_chunks);
    UT_CHECK(t.hits.size() > 0 && t.hits.size() < f.hits.size());
    UT_CHECK(r.rep.layout.pairs_contain == 0);
    /* a subset: every truncated hit is a hit of the full report */
    int j = 0;
    for (const uv::SegmentHit &h : t.hits) {
      while (j < f.hits.size() && (f.hits[j].a < h.a || (f.hits[j].a == h.a && f.hits[j].b < h.b))) {
        j++;
      }
      UT_CHECK(j < f.hits.size() && f.hits[j].a == h.a && f.hits[j].b == h.b && f.hits[j].kind == h.kind);
    }
    reps.append(t);
  }
  for (int i = 1; i < reps.size(); i++) {
    UT_CHECK(reps[i].same_as(reps[0]));
  }
}

template <geom::CoordType C> void run()
{
  test_pairs<C>();
  test_self<C>();
  test_point_in_chart<C>();
  test_thread_counts<C>();
  test_stacked<C>();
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
