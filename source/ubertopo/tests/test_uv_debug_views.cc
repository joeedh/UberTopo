/* The UV debug views (plan 2026-12-02-uv-generation §6.3, W4), on two small
 * cases built from exact inputs (so the images are the same on every
 * platform):
 *  - "prism": an octagonal prism unrolled along one ruling (Islands mode),
 *    isometric, with its seam;
 *  - "warped": a grid of triangles in two charts, the right one sheared,
 *    shifted to overlap the left, with a flipped fan, a triangle zero in UV
 *    and a pinned corner;
 *  - "mirrored": "warped" with u negated, so both charts are mirrored as a
 *    whole, the left one with its flipped fan inside.
 * Tests:
 *  - golden hashes of every view and overlay (LITESTL_PRINT_GOLDENS=1 prints
 *    them), and of one view's PNG bytes;
 *  - the same images for 1, 2, 3, 8 and 16 bands;
 *  - a missing value is hatched, flips are magenta, a zero-UV triangle is
 *    outlined in black, an injective layout has no overlap, two overlapping
 *    charts do; the legend's clamp markers, which rounding at a range end
 *    doesn't light;
 *  - a mirrored chart isn't magenta, only the triangles against it are; the
 *    Charts and Flags views outline it in teal, with or without the
 *    metrics; the checker is the same with and without them;
 *  - fit_rect, udim_rect and the error codes.
 * UBERTOPO_UV_DEBUG_DIR=<dir> writes every view at 256 x 256 as PNG there,
 * for inspection. */

#include <cinttypes>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "litestl/util/task.h"
#include "support/uv_metrics_check.h"
#include "ubertopo/uv/debug/views.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvm;
using namespace ubertopo::uv::debug;
using litestl::hash::Hash128;
using test::UvTestLayout;
using test::UvTestMesh;

namespace {

/* an octagonal prism with exact vertices, two rows of quads, UV = (arc
 * length along the octagon, z): sides alternate sqrt 2 and 2 */
UvTestMesh prism()
{
  UvTestMesh m;
  const double oct[8][2] = {{2, 1}, {1, 2}, {-1, 2}, {-2, 1}, {-2, -1}, {-1, -2}, {1, -2}, {2, -1}};
  const uint32_t rows = 2;
  for (uint32_t j = 0; j <= rows; j++) {
    for (const auto &p : oct) {
      m.vertex(p[0], p[1], double(j));
    }
  }
  double u[9] = {0};
  for (int i = 0; i < 8; i++) {
    const double dx = oct[(i + 1) % 8][0] - oct[i][0], dy = oct[(i + 1) % 8][1] - oct[i][1];
    u[i + 1] = u[i] + std::sqrt(dx * dx + dy * dy);
  }
  auto v = [](uint32_t i, uint32_t j) { return j * 8 + i % 8; };
  util::Vector<std::array<float2, 4>> quv;
  for (uint32_t j = 0; j < rows; j++) {
    for (uint32_t i = 0; i < 8; i++) {
      m.polygon({{v(i, j), v(i + 1, j), v(i + 1, j + 1), v(i, j + 1)}});
      const float u0 = float(u[i]), u1 = float(u[i + 1]), z0 = float(j), z1 = float(j + 1);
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

constexpr uint32_t kWarpNx = 6, kWarpNy = 4;
/* polygon of the second triangle of cell (0, 3): far from the distortions */
constexpr uint32_t kWarpProbePoly = (3 * kWarpNx + 0) * 2 + 1;

/* a kWarpNx by kWarpNy grid of unit cells, each two triangles; the right
 * half's UVs are sheared and shifted left by 0.75 (two islands that
 * overlap); vertex (1, 2) is pulled right over its neighbours (flips);
 * vertex (6, 1) is put on the line v = 0 of its right chart's corners (a
 * triangle zero in UV); vertex (0, 0) is pinned */
UvTestMesh warped()
{
  UvTestMesh m;
  for (uint32_t y = 0; y <= kWarpNy; y++) {
    for (uint32_t x = 0; x <= kWarpNx; x++) {
      m.vertex(double(x), double(y), 0.0);
    }
  }
  auto vid = [](uint32_t x, uint32_t y) { return y * (kWarpNx + 1) + x; };
  util::Vector<uint32_t> cell_of;
  for (uint32_t j = 0; j < kWarpNy; j++) {
    for (uint32_t i = 0; i < kWarpNx; i++) {
      const uint32_t a = vid(i, j), b = vid(i + 1, j), c = vid(i + 1, j + 1), d = vid(i, j + 1);
      m.polygon({{a, b, c}});
      m.polygon({{a, c, d}});
      cell_of.append(i);
      cell_of.append(i);
    }
  }
  UvTestLayout &l = m.layout("main");
  l.pin.resize(int(m.corner_count()));
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    const bool right = cell_of[int(p)] >= kWarpNx / 2;
    for (uint32_t k = 0; k < 3; k++) {
      const uint32_t c = m.corner(p, 0, k);
      const uint32_t pos = m.corner_vert[int(c)];
      const uint32_t x = pos % (kWarpNx + 1), y = pos / (kWarpNx + 1);
      float2 uv = float2(float(x), float(y));
      if (right) {
        uv = float2(float(x) - 0.75f, float(y) * (1.0f + 0.125f * (float(x) - float(kWarpNx / 2))));
        if (x == 6 && y == 1) {
          uv = float2(5.75f, 0.0f);
        }
      }
      else if (x == 1 && y == 2) {
        uv = float2(2.625f, 1.75f);
      }
      l.uv[int(c)] = uv;
      l.pin[int(c)] = uint8_t(x == 0 && y == 0);
    }
  }
  return m;
}

/* @p m with u negated in every layout: each chart mirrored as a whole */
UvTestMesh mirror_u(UvTestMesh m)
{
  for (UvTestLayout &l : m.layouts) {
    for (float2 &u : l.uv) {
      if (uv::uv_state(u) == uv::UvState::Set) {
        u[0] = -u[0];
      }
    }
  }
  return m;
}

struct Golden {
  const char *name;
  Hash128 h;
};

/* Pinned render hashes (the determinism contract of §6, P1). Changing them is
 * a change to the renders: do it deliberately, in the same commit.
 * LITESTL_PRINT_GOLDENS=1 prints the current values. */
const Golden kGoldens[] = {
    {"prism-metric-angle", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-mips", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-angle_error", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-area", {0x7095aa6d8ee0c808ULL, 0xb84db2d46c29f2c9ULL}},
    {"prism-metric-log_sigma", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-stretch_l2", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-stretch_linf", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-arap", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-metric-sym_dirichlet", {0x104e124e87c5408dULL, 0xd89b5ed0603006b2ULL}},
    {"prism-charts", {0x6c9d98da79f98512ULL, 0xc80fe25e0385d5d9ULL}},
    {"prism-flags", {0x068297175f3b0da1ULL, 0x6c84cc33de484595ULL}},
    {"prism-overlap", {0x0df056ae08b3eb3dULL, 0x0d5640b641ee3931ULL}},
    {"prism-checker", {0x8a04a8625e7a67abULL, 0x6807c3abc5761aa4ULL}},
    {"prism-charts-bare", {0x8ae8db1d917900deULL, 0xcd9a6140f5451f88ULL}},
    {"prism-udim", {0x7ec753e2cc7096efULL, 0x75f109b3385be52fULL}},
    {"warped-metric-angle", {0xa6be3149a24f09e4ULL, 0xe7af669dda2a1bf3ULL}},
    {"warped-metric-mips", {0x8144c40ba5dc373cULL, 0xca3dd350b2130eb9ULL}},
    {"warped-metric-angle_error", {0x6c65604895fc4851ULL, 0x85667b4eac44bfc6ULL}},
    {"warped-metric-area", {0xf5bf53f037ec4935ULL, 0x05f0da8c594ccb44ULL}},
    {"warped-metric-log_sigma", {0x190e971e4c8726a2ULL, 0xfd5b00c3f591fa99ULL}},
    {"warped-metric-stretch_l2", {0x6f07c2a3f84fa866ULL, 0x2ae1ad168f654feaULL}},
    {"warped-metric-stretch_linf", {0x265428e82ba6fa35ULL, 0xe34170db9463f4ebULL}},
    {"warped-metric-arap", {0x29bc30a7a6a15ed8ULL, 0xa47e02b8fac43beeULL}},
    {"warped-metric-sym_dirichlet", {0xa4e8eeb583d1fc94ULL, 0xb5105c9d157c00abULL}},
    {"warped-charts", {0x7726c9bec0ab5ef3ULL, 0x133a0a03feb9e2fbULL}},
    {"warped-flags", {0x10f643fb8c9a3f2fULL, 0x479a959f07de49b2ULL}},
    {"warped-overlap", {0xe8f2c10bdc8219b0ULL, 0x0db138ed7d5a51f5ULL}},
    {"warped-checker", {0xed651d240ee2b9c4ULL, 0xac1d96bbc7d03329ULL}},
    {"warped-charts-bare", {0xc312241dd51f2178ULL, 0x9e94b38af59298d6ULL}},
    {"warped-udim", {0x9c3579eb84d133a0ULL, 0x1b7a2661c41a0f7dULL}},
    {"mirrored-metric-angle", {0x1022ca86b4682cf5ULL, 0x1b3d08dc8a9476cbULL}},
    {"mirrored-metric-mips", {0x0254642cc7666a03ULL, 0x8c7b022467ae33c4ULL}},
    {"mirrored-metric-angle_error", {0x4da298e8d095a79bULL, 0xe8881fc9b457c26cULL}},
    {"mirrored-metric-area", {0x53e06bb75dbafb54ULL, 0x1f3b04a7e7661757ULL}},
    {"mirrored-metric-log_sigma", {0x766339ddd1d6fcccULL, 0x4b501442b28c1cacULL}},
    {"mirrored-metric-stretch_l2", {0xfeae387d595a718cULL, 0x537bf448aeab22edULL}},
    {"mirrored-metric-stretch_linf", {0x5347544be15d0f96ULL, 0x5071052451a36556ULL}},
    {"mirrored-metric-arap", {0xb32b9418dda6d046ULL, 0xeb199ab15a889dacULL}},
    {"mirrored-metric-sym_dirichlet", {0x884319f0a127600cULL, 0x975ef7fd56b3f6e8ULL}},
    {"mirrored-charts", {0x43b550a8006570f8ULL, 0x7f8afe7d424e78ffULL}},
    {"mirrored-flags", {0x3788b276f9e02bd9ULL, 0x4b18d6780d14ee3aULL}},
    {"mirrored-overlap", {0x67262e4d2498c81cULL, 0x8b5fc4475867665dULL}},
    {"mirrored-checker", {0x537bc1fb4cd55262ULL, 0xed92e30469022fe1ULL}},
    {"mirrored-charts-bare", {0x72e08202f692aac8ULL, 0xd71fbe23a4ff8cb3ULL}},
    {"mirrored-udim", {0x7fa5667bb3a3246cULL, 0xce7eccbcc9f7433eULL}},
    {"png-prism-charts-24x16", {0x607e93e250eeb067ULL, 0xbfe4e80359963459ULL}},
};

const Hash128 *golden(const char *name)
{
  for (const Golden &g : kGoldens) {
    if (strcmp(g.name, name) == 0) {
      return &g.h;
    }
  }
  return nullptr;
}

bool print_goldens()
{
  return getenv("LITESTL_PRINT_GOLDENS") != nullptr;
}

void check_golden(const char *name, const Hash128 &h)
{
  if (print_goldens()) {
    printf("    {\"%s\", {0x%016" PRIx64 "ULL, 0x%016" PRIx64 "ULL}},\n", name, h.lo, h.hi);
    return;
  }
  const Hash128 *g = golden(name);
  UT_CHECK(g != nullptr);
  if (g && !(*g == h)) {
    UT_CHECK(*g == h);
    fprintf(stderr, "golden %s changed: {0x%016" PRIx64 "ULL, 0x%016" PRIx64 "ULL}\n", name, h.lo, h.hi);
  }
}

struct NamedView {
  char name[48];
  ViewOptions opt;
};

/* every view of a case, with its overlays */
util::Vector<NamedView> all_views(const char *case_name, bool udim)
{
  util::Vector<NamedView> out;
  auto add = [&](const char *view, const ViewOptions &o) {
    NamedView v;
    snprintf(v.name, sizeof(v.name), "%s-%s", case_name, view);
    v.opt = o;
    out.append(v);
  };
  ViewOptions base;
  base.overlays.seams = true;
  for (int m = 0; m < uv::kMetricCount; m++) {
    ViewOptions o = base;
    o.kind = ViewKind::Metric;
    o.metric = uv::Metric(m);
    char view[40];
    snprintf(view, sizeof(view), "metric-%s", uv::metric_name(uv::Metric(m)));
    add(view, o);
  }
  for (const ViewKind k : {ViewKind::Charts, ViewKind::Flags, ViewKind::Overlap, ViewKind::Checker}) {
    ViewOptions o = base;
    o.kind = k;
    add(view_kind_name(k), o);
  }
  ViewOptions bare;
  bare.kind = ViewKind::Charts;
  bare.overlays = Overlays{false, false, false, false, false, false, false, false};
  add("charts-bare", bare);
  ViewOptions tiles = base;
  tiles.kind = ViewKind::Charts;
  tiles.overlays.tiles = true;
  if (udim) {
    tiles.fit = false;
    tiles.rect = udim_rect(1001, 1066);
  }
  add("udim", tiles);
  return out;
}

struct Fixture {
  const char *name;
  Measured<double> r;
  util::Vector<CutSegment> cuts;

  Fixture(const char *n, const UvTestMesh &m) : name(n), r(m, uv::ChartMode::Islands) {}

  RenderInput input() const
  {
    RenderInput in;
    in.cs = &r.cs;
    in.uv = r.uvs();
    in.metrics = &r.rep;
    in.complex = &r.kc.k;
    in.cuts = std::span<const CutSegment>(cuts.data(), size_t(cuts.size()));
    return in;
  }
};

Image render_ok(const RenderInput &in, ViewOptions o, int w, int h)
{
  o.width = w;
  o.height = h;
  Image img;
  const RenderCode rc = render(in, o, img);
  UT_CHECK(rc == RenderCode::Ok);
  if (rc != RenderCode::Ok) {
    fprintf(stderr, "render: %s\n", render_code_name(rc));
  }
  return img;
}

void test_goldens(const Fixture &f, bool udim)
{
  const RenderInput in = f.input();
  const char *dir = getenv("UBERTOPO_UV_DEBUG_DIR");
  for (const NamedView &v : all_views(f.name, udim)) {
    const Image img = render_ok(in, v.opt, 64, 64);
    UT_CHECK(img.width == 64 && img.height == 64 + (v.opt.kind == ViewKind::Metric ? v.opt.legend_height : 0));
    check_golden(v.name, img.hash());
    if (dir) {
      const Image big = render_ok(in, v.opt, 256, 256);
      char path[1024];
      snprintf(path, sizeof(path), "%s/%s.png", dir, v.name);
      UT_CHECK(write_png(big, path));
    }
  }
}

void test_bands(const Fixture &f, bool udim)
{
  const RenderInput in = f.input();
  for (const NamedView &v : all_views(f.name, udim)) {
    Hash128 ref;
    for (const int bands : {1, 2, 3, 8, 16}) {
      litestl::task::ScopedBandCount sb(bands);
      const Hash128 h = render_ok(in, v.opt, 160, 120).hash();
      if (bands == 1) {
        ref = h;
      }
      else if (!(h == ref)) {
        UT_CHECK(h == ref);
        fprintf(stderr, "%s differs at %d bands\n", v.name, bands);
      }
    }
  }
}

uint32_t count_pixels(const Image &img, Rgba c)
{
  uint32_t n = 0;
  for (int y = 0; y < img.height; y++) {
    for (int x = 0; x < img.width; x++) {
      n += img.at(x, y) == c;
    }
  }
  return n;
}

const Overlays kNoOverlays{false, false, false, false, false, false, false, false};

void test_reserved(const Fixture &w, const Fixture &p)
{
  /* the warped case has flips, a zero-UV triangle and overlapping charts
   * (their boundaries touch) */
  const uv::LayoutMetrics &L = w.r.rep.layout;
  UT_CHECK(w.r.cs.chart_count() == 2 && L.counts.flipped > 0 && L.counts.zero_uv == 1 &&
           L.pairs_cross + L.pairs_touch > 0);

  ViewOptions o;
  o.kind = ViewKind::Metric;
  o.metric = uv::Metric::Angle;
  o.supersample = 1;
  o.overlays = kNoOverlays;
  const Image plain = render_ok(w.input(), o, 96, 96);
  UT_CHECK(count_pixels(plain, colour::kFlipped) > 0);
  /* a triangle zero in UV covers no sample: only its black outline shows
   * it, which only darkens pixels */
  UT_CHECK(count_pixels(plain, colour::kZeroUv) == 0);
  o.overlays.degenerate = true;
  const Image outlined = render_ok(w.input(), o, 96, 96);
  o.overlays.degenerate = false;
  uint32_t darker = 0, other = 0;
  for (int y = 0; y < 96; y++) {
    for (int x = 0; x < 96; x++) {
      const Rgba p0 = plain.at(x, y), p1 = outlined.at(x, y);
      if (!(p0 == p1)) {
        const bool dk = p1.r <= p0.r && p1.g <= p0.g && p1.b <= p0.b;
        darker += dk;
        other += !dk;
      }
    }
  }
  UT_CHECK(darker > 0 && other == 0);

  /* a missing value is hatched: clear one triangle's Angle */
  uint32_t probe = kNoTri;
  const uint32_t face = w.r.kc.face(kWarpProbePoly);
  for (uint32_t t = 0; t < w.r.cs.judge.size(); t++) {
    probe = w.r.cs.judge.face[int(t)] == face ? t : probe;
  }
  UT_CHECK(probe != kNoTri);
  if (probe == kNoTri) {
    return;
  }
  const auto &tv = w.r.cs.judge.verts[int(probe)];
  const float2 a = w.r.uv[int(tv[0])], b = w.r.uv[int(tv[1])], c = w.r.uv[int(tv[2])];
  const double cu = (double(a[0]) + double(b[0]) + double(c[0])) / 3.0;
  const double cv = (double(a[1]) + double(b[1]) + double(c[1])) / 3.0;
  const UvRect rect = fit_rect(w.r.cs, w.r.uvs(), 96, 96);
  const Fixed2 fx = Viewport(rect, 96, 96).to_fixed(cu, cv);
  const int px = int(floor_div(fx.x, kSub)), py = int(floor_div(fx.y, kSub));
  const Rgba before = plain.at(px, py);
  UT_CHECK(!(before == colour::kMissingLight) && !(before == colour::kMissingDark) && !(before == colour::kFlipped));
  uv::MetricsReport rep = w.r.rep;
  rep.tri.valid[int(probe)] &= uint16_t(~(1u << int(uv::Metric::Angle)));
  rep.tri.value[size_t(uv::Metric::Angle)][int(probe)] = 0.0;
  RenderInput in = w.input();
  in.metrics = &rep;
  const Image hatched = render_ok(in, o, 96, 96);
  const Rgba after = hatched.at(px, py);
  UT_CHECK(after == colour::kMissingLight || after == colour::kMissingDark);
  /* both hatch colours appear */
  UT_CHECK(count_pixels(hatched, colour::kMissingLight) > 0 && count_pixels(hatched, colour::kMissingDark) > 0);

  /* overlap: the warped charts overlap; the prism is injective, and its
   * shared edges are covered once */
  ViewOptions ov;
  ov.kind = ViewKind::Overlap;
  ov.supersample = 1;
  ov.overlays = kNoOverlays;
  const Image wo = render_ok(w.input(), ov, 96, 96);
  UT_CHECK(count_pixels(wo, colour::kCover2) > 0);
  const Image po = render_ok(p.input(), ov, 96, 96);
  UT_CHECK(count_pixels(po, colour::kCover1) > 0);
  UT_CHECK(count_pixels(po, colour::kCover1) + count_pixels(po, colour::kBackground) == 96 * 96);
  UT_CHECK(p.r.rep.layout.charts_injective == 1);
  /* the red outline of the crossing boundaries */
  ov.overlays.overlaps = true;
  UT_CHECK(count_pixels(render_ok(w.input(), ov, 96, 96), colour::kOverlap) > 0);
  /* pins */
  ov.overlays = kNoOverlays;
  ov.overlays.pins = true;
  UT_CHECK(count_pixels(render_ok(w.input(), ov, 96, 96), colour::kPinHard) > 0);
}

void test_mirrored(const Fixture &w, const Fixture &m)
{
  const uv::LayoutMetrics &W = w.r.rep.layout, &M = m.r.rep.layout;
  /* the same triangles are flipped: against the chart, not by sign */
  UT_CHECK(W.charts_mirrored == 0 && M.charts_mirrored == 2 && M.counts.flipped == W.counts.flipped &&
           M.counts.flipped > 0);
  ViewOptions o;
  o.supersample = 1;
  o.overlays = kNoOverlays;
  o.overlays.boundaries = true;
  o.overlays.mirrored = true;
  RenderInput bare = m.input();
  bare.metrics = nullptr;
  for (const ViewKind k : {ViewKind::Charts, ViewKind::Flags}) {
    o.kind = k;
    const Image a = render_ok(w.input(), o, 96, 96), b = render_ok(m.input(), o, 96, 96);
    UT_CHECK(count_pixels(a, colour::kMirrored) == 0 && count_pixels(b, colour::kMirrored) > 0);
    if (k == ViewKind::Flags) {
      /* the flipped fan is still magenta in the mirrored chart */
      UT_CHECK(count_pixels(b, colour::kFlipped) > 0);
    }
    else {
      /* without metrics the Charts view finds the mirrored charts itself */
      UT_CHECK(render_ok(bare, o, 96, 96).hash() == b.hash());
    }
    o.overlays.mirrored = false;
    UT_CHECK(count_pixels(render_ok(m.input(), o, 96, 96), colour::kMirrored) == 0);
    o.overlays.mirrored = true;
  }
  /* the checker's magenta comes from the same rule with and without metrics */
  o.kind = ViewKind::Checker;
  for (const Fixture *f : {&w, &m}) {
    RenderInput none = f->input();
    none.metrics = nullptr;
    UT_CHECK(render_ok(f->input(), o, 96, 96).hash() == render_ok(none, o, 96, 96).hash());
  }
  /* a chart mirrored with no fold: nothing magenta at all */
  Fixture pm("prism-mirrored", mirror_u(prism()));
  UT_CHECK(pm.r.ok && pm.r.rep.layout.charts_mirrored == 1 && pm.r.rep.layout.counts.flipped == 0 &&
           pm.r.rep.layout.charts_injective == 1);
  for (const ViewKind k : {ViewKind::Metric, ViewKind::Flags, ViewKind::Checker}) {
    o.kind = k;
    UT_CHECK(count_pixels(render_ok(pm.input(), o, 96, 96), colour::kFlipped) == 0);
  }
}

void test_legend(const Fixture &f)
{
  ViewOptions o;
  o.kind = ViewKind::Metric;
  o.metric = uv::Metric::Arap;
  o.overlays = kNoOverlays;
  o.custom_range = true;
  const int W = 64, H = 64;
  /* the marker interiors: side legend_height - 4, at x = 2 and W - 2 - side */
  const int side = o.legend_height - 4;
  const int my = H + 2 + side / 2;
  /* every value above a tiny range: the high marker is filled */
  o.range = MetricRange{-2.0, -1.0, false};
  Image img = render_ok(f.input(), o, W, H);
  UT_CHECK(img.height == H + o.legend_height);
  UT_CHECK(img.at(W - 2 - side / 2 - 1, my) == viridis(255) && img.at(2 + side / 2, my) == colour::kBackground);
  /* every value below: the low marker */
  o.range = MetricRange{1e6, 2e6, false};
  img = render_ok(f.input(), o, W, H);
  UT_CHECK(img.at(2 + side / 2, my) == viridis(0) && img.at(W - 2 - side / 2 - 1, my) == colour::kBackground);
  /* the bar runs from entry 0 to 255 */
  UT_CHECK(img.at(2 * 2 + side, my) == viridis(0) && img.at(W - 2 * 2 - side - 1, my) == viridis(255));
  /* diverging */
  o.range = MetricRange{-1.0, 1.0, true};
  img = render_ok(f.input(), o, W, H);
  UT_CHECK(img.at(2 * 2 + side, my) == coolwarm(0));
  o.legend_height = 0;
  UT_CHECK(render_ok(f.input(), o, W, H).height == H);
}

/* Rounding at a range end doesn't light a marker (plan §15 item 18): the
 * isometric prism has StretchL2 values just below 1, its range's low end,
 * and its low marker stays empty. */
void test_legend_rounding(const Fixture &p)
{
  const uv::TriMetrics &t = p.r.rep.tri;
  uint32_t below = 0;
  for (uint32_t i = 0; i < t.size(); i++) {
    if (t.has(uv::Metric::StretchL2, i)) {
      const double v = t.value[int(uv::Metric::StretchL2)][int(i)];
      UT_CHECK(v >= 1.0 - kClampMarkerTol * 3.0);
      below += v < 1.0;
    }
  }
  UT_CHECK(below > 0); /* the case still exercises the rounding */
  ViewOptions o;
  o.kind = ViewKind::Metric;
  o.metric = uv::Metric::StretchL2;
  o.overlays = kNoOverlays;
  const int W = 64, H = 64;
  const int side = o.legend_height - 4;
  const int my = H + 2 + side / 2;
  const Image img = render_ok(p.input(), o, W, H);
  UT_CHECK(img.at(2 + side / 2, my) == colour::kBackground);
  UT_CHECK(img.at(W - 2 - side / 2 - 1, my) == colour::kBackground);
}

void test_png(const Fixture &f)
{
  ViewOptions o;
  o.kind = ViewKind::Charts;
  const Image img = render_ok(f.input(), o, 24, 16);
  util::Vector<uint8_t> bytes;
  UT_CHECK(encode_png(img, bytes));
  /* signature, IHDR, one IDAT of a stored-block zlib stream, IEND */
  const int raw = 16 * (24 * 4 + 1);
  UT_CHECK(bytes.size() == 8 + 25 + 12 + (2 + 5 + raw + 4) + 12);
  check_golden("png-prism-charts-24x16", litestl::hash::hash128(bytes.data(), size_t(bytes.size())));
}

void test_api(const Fixture &f)
{
  const RenderInput in = f.input();
  Image img;
  ViewOptions o;
  RenderInput bad = in;
  bad.cs = nullptr;
  UT_CHECK(render(bad, o, img) == RenderCode::NoChartSet && img.width == 0);
  bad = in;
  bad.uv = bad.uv.subspan(1);
  UT_CHECK(render(bad, o, img) == RenderCode::BadUvCount);
  bad = in;
  bad.metrics = nullptr;
  o.kind = ViewKind::Metric;
  UT_CHECK(render(bad, o, img) == RenderCode::NoMetrics);
  o.kind = ViewKind::Flags;
  UT_CHECK(render(bad, o, img) == RenderCode::NoMetrics);
  for (const ViewKind k : {ViewKind::Charts, ViewKind::Overlap, ViewKind::Checker}) {
    o.kind = k;
    UT_CHECK(render(bad, o, img) == RenderCode::Ok);
  }
  o.kind = ViewKind::Charts;
  o.supersample = 3;
  UT_CHECK(render(in, o, img) == RenderCode::BadSize);
  o.supersample = 4;
  UT_CHECK(render(in, o, img) == RenderCode::Ok && img.width == 256);
  o.width = 0;
  UT_CHECK(render(in, o, img) == RenderCode::BadSize);
  o.width = 5000;
  UT_CHECK(render(in, o, img) == RenderCode::BadSize);
  o.width = 32;
  o.fit = false;
  o.rect = UvRect{1, 0, 1, 1};
  UT_CHECK(render(in, o, img) == RenderCode::BadRect);
  /* tile borders where 1.0 is below an ulp: skipped, not looped forever */
  o.rect = UvRect{1e17, 0, 1e17 + 64, 1};
  o.overlays.tiles = true;
  UT_CHECK(render(in, o, img) == RenderCode::Ok);

  /* rectangles */
  const UvRect u1 = udim_rect(1001, 1001);
  UT_CHECK(u1.u0 == 0 && u1.v0 == 0 && u1.u1 == 1 && u1.v1 == 1);
  const UvRect u2 = udim_rect(1023, 1012);
  UT_CHECK(u2.u0 == 1 && u2.v0 == 1 && u2.u1 == 3 && u2.v1 == 3);
  const UvRect u3 = udim_rect(7, 1002);
  UT_CHECK(u3.u0 == 0 && u3.u1 == 2 && u3.v1 == 1);
  const UvRect fr = fit_rect(f.r.cs, f.r.uvs(), 200, 100, 0.0);
  /* the prism spans [0, 8 + 4 sqrt 2] x [0, 2], grown to 2:1 about its centre */
  const double uext = 8.0 + 4.0 * std::sqrt(2.0);
  UT_CHECK(std::fabs(fr.u0) < 1e-5 && std::fabs(fr.u1 - uext) < 1e-5 && std::fabs((fr.v1 - fr.v0) - uext / 2) < 1e-5 &&
           std::fabs(fr.v0 + fr.v1 - 2.0) < 1e-12);
  /* every UV at one point: a box one unit wide */
  util::Vector<float2> same;
  for (uint32_t u = 0; u < f.r.cs.uv_count(); u++) {
    same.append(float2(3.0f, 4.0f));
  }
  const UvRect pt = fit_rect(f.r.cs, std::span<const float2>(same.data(), size_t(same.size())), 10, 10, 0.0);
  UT_CHECK(pt.valid() && pt.u1 - pt.u0 == 1.0 && pt.v1 - pt.v0 == 1.0 && pt.u0 == 2.5);
  /* no set UV: the unit square, and nothing drawn but the background */
  util::Vector<float2> unset;
  for (uint32_t u = 0; u < f.r.cs.uv_count(); u++) {
    unset.append(uv::unset_uv());
  }
  const std::span<const float2> us(unset.data(), size_t(unset.size()));
  const UvRect ur = fit_rect(f.r.cs, us, 10, 10);
  UT_CHECK(ur.u0 == 0 && ur.u1 == 1 && ur.v0 == 0 && ur.v1 == 1);
  RenderInput none = in;
  none.uv = us;
  none.metrics = nullptr;
  ViewOptions c;
  c.kind = ViewKind::Checker;
  const Image blank = render_ok(none, c, 16, 16);
  UT_CHECK(count_pixels(blank, colour::kBackground) == 16 * 16);
}

} // namespace

int main()
{
  Fixture p("prism", prism());
  Fixture w("warped", warped());
  Fixture m("mirrored", mirror_u(warped()));
  UT_CHECK(p.r.ok && w.r.ok && m.r.ok);
  if (!p.r.ok || !w.r.ok || !m.r.ok) {
    return ut_test_end();
  }
  UT_CHECK(p.r.cs.chart_count() == 1 && p.r.cs.info[0].cls == uv::ChartClass::Disk);
  /* a dashed cut across the warped left chart */
  const std::span<const uint32_t> l0 = w.r.cs.loop(0);
  w.cuts.append(CutSegment{l0[0], l0[l0.size() / 2]});
  m.cuts = w.cuts;

  test_goldens(p, false);
  test_goldens(w, true);
  test_goldens(m, false);
  test_png(p);
  if (print_goldens()) {
    return ut_test_end();
  }
  test_bands(p, false);
  test_bands(w, true);
  test_bands(m, false);
  test_reserved(w, p);
  test_mirrored(w, m);
  test_legend(w);
  test_legend_rounding(p);
  test_api(p);
  return ut_test_end();
}
