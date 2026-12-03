/* Cases G (thin and nearly degenerate geometry) and N (numeric range), plan
 * 2026-12-02-uv-generation §7.2.
 *
 * The G cases put their thin feature at the origin, so a float coordinate
 * holds it as well as a double does: 1e-12 is a fine float, 1 + 1e-12 is
 * not. A feature below the lattice quantum (2^-13 m) would round away, so
 * those points leave Lattice out. */

#include "litestl/math/detmath.h"
#include "shapes.h"

namespace ubertopo::test::uvcases {

namespace {

namespace detmath = litestl::math::detmath;

/* ---- G1, G4: a triangle with its apex near its base, in a planar strip ----
 *
 * Base P = (-1/2, 0), Q = (1/2, 0) (L = 1) and apex M = (mx, h): the sliver
 * PQM sits in the bottom edge of a strip of three cells; the middle cell is
 * the pentagon P M Q T2 T1, reflex at M. Returns the sliver's polygon. */
uint32_t sliver_strip(UvTestMesh &m, double mx, double h)
{
  Pts P(m);
  const uint32_t b0 = P(-1.5, 0), p = P(-0.5, 0), q = P(0.5, 0), b3 = P(1.5, 0);
  const uint32_t t0 = P(-1.5, 1), t1 = P(-0.5, 1), t2 = P(0.5, 1), t3 = P(1.5, 1);
  const uint32_t apex = P(mx, h);
  m.polygon({{b0, p, t1, t0}});
  m.polygon({{p, apex, q, t2, t1}});
  const uint32_t sliver = m.polygon({{p, q, apex}});
  m.polygon({{q, b3, t3, t2}});
  m.layout("main");
  return sliver;
}

void gen_g1(const Point &pt, uint64_t, CaseOut &o)
{
  const double h = pt.v[0];
  /* the apex over a quarter of the base: asymmetric, unlike G4's cap */
  sliver_strip(o.mesh, -0.25, h);
  expect_one_chart(o, disk(0));
  only_if(o, h < 1e-2, kDouble | kFloat);
}

void gen_g4(const Point &pt, uint64_t, CaseOut &o)
{
  /* the apex angle is pi - eps: h = (L / 2) tan(eps / 2) */
  const double eps = pt.v[0];
  double s, c;
  detmath::sincos(0.5 * eps, &s, &c);
  const double h = 0.5 * (s / c);
  sliver_strip(o.mesh, 0.0, h);
  expect_one_chart(o, disk(0));
  only_if(o, eps < 1e-2, kDouble | kFloat);
}

/* ---- G2: two vertices d apart, not joined ----
 *
 * A ring of eight unit cells around a 1 x 1 hole, broken in its bottom row:
 * the bottom-left cell ends at x = 0 and the next starts at x = d, so
 * (0, 0) and (d, 0), and (0, 1) and (d, 1), are d apart and share no edge.
 * The chart is a C: a disk. */
void gen_g2(const Point &pt, uint64_t, CaseOut &o)
{
  const double d = pt.v[0], e = 1.0 + d, f = 2.0 + d;
  UvTestMesh &m = o.mesh;
  Pts P(m);
  auto cell = [&](double x0, double y0, double x1, double y1) {
    return m.polygon({{P(x0, y0), P(x1, y0), P(x1, y1), P(x0, y1)}});
  };
  const uint32_t a = cell(-1, 0, 0, 1); /* bottom left */
  cell(-1, 1, 0, 2);
  cell(-1, 2, 0, 3);
  cell(0, 2, e, 3); /* top middle */
  cell(e, 2, f, 3);
  cell(e, 1, f, 2);
  cell(e, 0, f, 1);
  cell(d, 0, e, 1); /* bottom middle, d right of the bottom left */
  m.layout("main");
  expect_one_chart(o, disk(a));
  only_if(o, d < 1e-3, kDouble | kFloat);
}

/* ---- G3: a needle, its short edge s at the origin ----
 *
 * Apex B = (0, 0), short edge T = (0, 1) to T' = (s, 1); a cell on either
 * side. */
void gen_g3(const Point &pt, uint64_t, CaseOut &o)
{
  const double s = pt.v[0];
  UvTestMesh &m = o.mesh;
  Pts P(m);
  const uint32_t b = P(0, 0), t = P(0, 1), t2 = P(s, 1);
  m.polygon({{P(-1, 0), b, t, P(-1, 1)}});
  const uint32_t needle = m.polygon({{b, t2, t}});
  m.polygon({{b, P(1, 0), P(1, 1), t2}});
  m.layout("main");
  expect_one_chart(o, disk(needle));
  only_if(o, s < 1e-2, kDouble | kFloat);
}

/* ---- G5: a fan of n thin triangles around the origin ---- */
void gen_g5(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t n = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  const uint32_t c = m.vertex(0, 0, 0);
  const uint32_t first = uint32_t(m.positions.size());
  for (uint32_t i = 0; i < n; i++) {
    double s, co;
    turn(i, n, s, co);
    m.vertex(co, s, 0.0);
  }
  for (uint32_t i = 0; i < n; i++) {
    m.polygon({{c, first + i, first + (i + 1) % n}});
  }
  m.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- G6: a grid with random near-degenerate triangles (5 %, seeded) ----
 *
 * A 16 x 16 grid of unit quads. A cell picked at random (5 %) becomes four
 * triangles around an extra point m near its diagonal a-c: either a sliver
 * (m beside the diagonal's midpoint, eps off it) or a needle (m eps from a).
 * eps = 2^-k with k from 10 to 40, so every position is exact in double. */
void gen_g6(const Point &, uint64_t seed, CaseOut &o)
{
  const uint32_t n = 16;
  UvTestMesh &m = o.mesh;
  SplitMix64 rng(seed);
  GridIdx g;
  g.nx = g.ny = n;
  for (uint32_t y = 0; y <= n; y++) {
    for (uint32_t x = 0; x <= n; x++) {
      m.vertex(double(x), double(y), 0.0);
    }
  }
  uint32_t picked = 0;
  for (uint32_t j = 0; j < n; j++) {
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t a = g.v(i, j), b = g.v(i + 1, j), c = g.v(i + 1, j + 1), d = g.v(i, j + 1);
      if (rng.below(100) >= 5) {
        m.polygon({{a, b, c, d}});
        continue;
      }
      picked++;
      const double eps = std::ldexp(1.0, -int(rng.range(10, 40)));
      uint32_t mid;
      if (rng.coin()) {
        mid = m.vertex(i + 0.5 + eps, j + 0.5 - eps, 0.0); /* a sliver a-m-c */
      }
      else {
        mid = m.vertex(i + 2.0 * eps, j + eps, 0.0); /* needles at a */
      }
      m.polygon({{a, b, mid}});
      m.polygon({{b, c, mid}});
      m.polygon({{a, mid, c}});
      m.polygon({{a, c, d}});
    }
  }
  m.layout("main");
  expect_one_chart(o, disk(0));
  o.note = picked == 0 ? "no cell picked" : nullptr;
}

/* ---- N1, N2: a well-shaped chart, moved and scaled ----
 *
 * An 8 x 8 grid, spacing 1/4, on the paraboloid z = (i^2 + j^2) / 64,
 * triangulated, so each face is planar and every value is a short dyadic
 * number. */
void paraboloid(UvTestMesh &m, double scale, double shift)
{
  grid(
      m, 8, 8,
      [&](uint32_t i, uint32_t j) {
        return double3(shift + scale * (i / 4.0), shift + scale * (j / 4.0),
                       shift + scale * ((i * i + j * j) / 64.0));
      },
      Tri::Diag);
  m.layout("main");
}

void gen_n1(const Point &pt, uint64_t, CaseOut &o)
{
  const int k = int(pt.v[0]);
  const double t = std::ldexp(1.0, k);
  paraboloid(o.mesh, 1.0, t);
  expect_one_chart(o, disk(0));
  /* the lattice holds the chart in a tile whose origin is the translation */
  o.lattice_frame.origin = double3(t, t, t);
  /* 2^10 plus 1/64 steps needs 17 bits: a float holds it; 2^20 doesn't */
  only_if(o, k > 10, kDouble | kLattice);
}

void gen_n2(const Point &pt, uint64_t, CaseOut &o)
{
  const int k = int(pt.v[0]);
  paraboloid(o.mesh, std::ldexp(1.0, k), 0.0);
  expect_one_chart(o, disk(0));
  /* the same lattice points, with the quantum scaled with the chart */
  o.lattice_frame.quantum_log2 = -13 + k;
}

/* ---- N3: edge lengths from 1e-6 to 1e3 in one chart ----
 *
 * A planar disk graded in rings: a 16-gon of radius 2^-20 at the centre,
 * then rings of quads out to radius 2^10, each ring twice the last. */
void gen_n3(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t seg = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  const int r0 = -20, r1 = 10;
  util::Vector<double, 64> sn, cs;
  for (uint32_t i = 0; i < seg; i++) {
    double s, c;
    turn(i, seg, s, c);
    sn.append(s);
    cs.append(c);
  }
  const uint32_t base = uint32_t(m.positions.size());
  for (int k = r0; k <= r1; k++) {
    const double r = std::ldexp(1.0, k);
    for (uint32_t i = 0; i < seg; i++) {
      m.vertex(r * cs[int(i)], r * sn[int(i)], 0.0);
    }
  }
  auto v = [&](int k, uint32_t i) { return base + uint32_t(k - r0) * seg + i % seg; };
  util::Vector<uint32_t, 64> centre;
  for (uint32_t i = 0; i < seg; i++) {
    centre.append(v(r0, i));
  }
  const uint32_t sizes[1] = {seg};
  m.polygon(std::span<const uint32_t>(centre.data(), centre.size()), std::span<const uint32_t>(sizes, 1));
  for (int k = r0; k < r1; k++) {
    for (uint32_t i = 0; i < seg; i++) {
      m.polygon({{v(k, i), v(k + 1, i), v(k + 1, i + 1), v(k, i + 1)}});
    }
  }
  m.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- N4: input UVs at a high UDIM tile ----
 *
 * An 8 x 8 grid of unit quads with input UVs filling the middle half of
 * UDIM tile t (u0 = t mod 10, v0 = t div 10, so tile 99 is UDIM 1100): at a
 * texture of res texels a texel is 1 / res, and a float at 9.x has an ulp
 * of 2^-20, so at 8 k a texel is 128 ulps. */
void gen_n4(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t tile = uint32_t(pt.v[0]);
  const double u0 = double(tile % 10), v0 = double(tile / 10);
  UvTestMesh &m = o.mesh;
  flat_grid(m, 8, 8);
  m.layout("main");
  set_uvs(m, 0, [&](const double3 &p) {
    return float2(float(u0 + 0.25 + p[0] / 16.0), float(v0 + 0.25 + p[1] / 16.0));
  });
  expect_one_chart(o, disk(0));
  ChartExpect &isl = expect_charts(o, 0, 1, uv::ChartMode::Islands);
  isl.topo.append(disk(0));
  isl.uv_issues = 0;
}

const Point kG1[] = {{{1e-1}}, {{1e-2}}, {{1e-4}}, {{1e-6}}, {{1e-8}}, {{1e-10}}, {{1e-12}}};
const Point kG2[] = {{{1e-3}}, {{1e-4}}, {{1e-6}}, {{1e-8}}, {{1e-10}}, {{1e-12}}};
const Point kG5[] = {{{10}}, {{100}}, {{1000}}, {{10000}}};
const Point kOne[] = {{{0}}};
const Point kN1[] = {{{10}}, {{20}}, {{24}}};
const Point kN2[] = {{{-40}}, {{-20}}, {{-10}}, {{0}}, {{10}}, {{20}}, {{40}}};
const Point kN3[] = {{{16}}};
const Point kN4[] = {{{0, 8192}}, {{11, 8192}}, {{99, 8192}}};

const char *const kF32 = "Blender stores positions as float32 (P4)";

const CaseDef kG[] = {
    {.id = "G1", .group = Group::G, .title = "near-collinear triangle in a planar strip, apex height h L",
     .params = {"h"}, .sweep = kG1, .coords = kAllCoords, .gen = gen_g1},
    {.id = "G2", .group = Group::G, .title = "two vertices d apart, not joined (a ring broken by a gap d)",
     .params = {"d"}, .sweep = kG2, .coords = kAllCoords, .gen = gen_g2},
    {.id = "G3", .group = Group::G, .title = "needle: a short edge of s L", .params = {"s"}, .sweep = kG1,
     .coords = kAllCoords, .blender = Blender::NotApplicable, .blender_note = kF32, .gen = gen_g3},
    {.id = "G4", .group = Group::G, .title = "cap: an angle of pi - eps", .params = {"eps"}, .sweep = kG1,
     .coords = kAllCoords, .blender = Blender::NotApplicable, .blender_note = kF32, .gen = gen_g4},
    {.id = "G5", .group = Group::G, .title = "fan of n thin triangles around one vertex", .params = {"n"},
     .sweep = kG5, .coords = kAllCoords, .gen = gen_g5},
    {.id = "G6", .group = Group::G, .title = "grid with random near-degenerate triangles (5 %)",
     .sweep = kOne, .coords = kDouble, .seeded = true, .gen = gen_g6},
};

const CaseDef kN[] = {
    {.id = "N1", .group = Group::N, .title = "well-shaped chart translated by 2^k on every axis", .params = {"k"},
     .sweep = kN1, .coords = kAllCoords, .blender = Blender::NotApplicable, .blender_note = kF32, .gen = gen_n1},
    {.id = "N2", .group = Group::N, .title = "well-shaped chart scaled by 2^k", .params = {"k"}, .sweep = kN2,
     .coords = kAllCoords, .blender = Blender::NotApplicable, .blender_note = kF32, .gen = gen_n2},
    {.id = "N3", .group = Group::N, .title = "graded planar disk: edges from 4e-7 to 5e2 in one chart",
     .params = {"segments"}, .sweep = kN3, .coords = kDouble | kFloat, .blender = Blender::NotApplicable,
     .blender_note = kF32, .gen = gen_n3},
    {.id = "N4", .group = Group::N, .title = "input UVs at UDIM tile t at res texels (tile 99: 128 ulps a texel)",
     .params = {"tile", "res"}, .sweep = kN4, .coords = kAllCoords, .gen = gen_n4},
};

} // namespace

std::span<const CaseDef> cases_g()
{
  return kG;
}
std::span<const CaseDef> cases_n()
{
  return kN;
}

} // namespace ubertopo::test::uvcases
