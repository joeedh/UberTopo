/* Cases K (packing) and Z (size and speed), plan 2026-12-02-uv-generation
 * §7.2. Packing is W16: the K cases are its input meshes, and the packing
 * settings they name (densities, page sizes, padding) are parameters here
 * for W16 to read. */

#include <cmath>

#include "shapes.h"

namespace ubertopo::test::uvcases {

namespace {

using uv::ChartClass;

/* every grid line of g a seam */
void grid_lines(const GridIdx &g, UvTestLayout &l)
{
  for (uint32_t y = 0; y <= g.ny; y++) {
    for (uint32_t x = 0; x < g.nx; x++) {
      l.seams.append({g.v(x, y), g.v(x + 1, y)});
    }
  }
  for (uint32_t x = 0; x <= g.nx; x++) {
    for (uint32_t y = 0; y < g.ny; y++) {
      l.seams.append({g.v(x, y), g.v(x, y + 1)});
    }
  }
}

/* ---- K1: n^2 charts of two triangles each ---- */
void gen_k1(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t n = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, n, n, 0.0, 0.0, 1.0, Tri::Diag);
  grid_lines(g, m.layout("main"));
  ChartExpect &e = expect_charts(o, 0, int32_t(n * n));
  e.every_set = true;
  e.every = disk(0);
}

/* ---- K2: one large chart (a 32 x 32 grid, 8 m across) and many tiny
 * ones (triangles 2^-10 m across) ---- */
void gen_k2(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t count = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  flat_grid(m, 32, 32, 0.0, 0.0, 0.25);
  const double s = std::ldexp(1.0, -10);
  for (uint32_t k = 0; k < count; k++) {
    const double x = 10.0 + 0.25 * (k % 32), y = 0.25 * (k / 32);
    m.polygon({{m.vertex(x, y, 0), m.vertex(x + s, y, 0), m.vertex(x, y + s, 0)}});
  }
  m.layout("main");
  ChartExpect &e = expect_charts(o, 0, int32_t(1 + count));
  e.topo.append(disk(0));
  e.every_set = true;
  e.every = disk(0);
}

/* ---- K3: charts of aspect 1, 10, 100, 1000 and 10^4 ----
 * Strips 1/16 m wide and a / 16 m long, in min(a, 64) cells each. */
void gen_k3(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const double w = 0.0625;
  uint32_t k = 0;
  for (const uint32_t a : {1u, 10u, 100u, 1000u, 10000u}) {
    const uint32_t cells = a < 64 ? a : 64;
    const double len = a * w, y0 = 0.25 * k++;
    grid(m, cells, 1, [&](uint32_t x, uint32_t y) { return double3(len * x / cells, y0 + w * y, 0.0); });
  }
  m.layout("main");
  ChartExpect &e = expect_charts(o, 0, 5);
  e.every_set = true;
  e.every = disk(0);
}

/* ---- K4: charts that overflow a page at a fixed density ----
 * 64 separate 2 m x 2 m charts (2 x 2 quads each). At `density` texels a
 * metre a chart is (2 density)^2 texels, so a page of `page`^2 texels holds
 * (page / (2 density))^2 of them: 4 at the defaults, so the rest spill to
 * UDIM 1002 and on. The density is 1000, not 1024, so that two 2000-texel
 * charts and the padding between them fit a 4096 row (plan §15, item 14). */
void gen_k4(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t charts = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  for (uint32_t c = 0; c < charts; c++) {
    flat_grid(m, 2, 2, 3.0 * (c % 8), 3.0 * (c / 8), 1.0);
  }
  m.layout("main");
  ChartExpect &e = expect_charts(o, 0, int32_t(charts));
  e.every_set = true;
  e.every = disk(0);
}

/* ---- K5: a lightmap of res^2 texels with pad texels of padding ----
 * The massing model with a seam on every edge between faces of different
 * directions: 11 planar charts. The roof is an annulus around the tower. */
void gen_k5(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  util::Vector<uint8_t> dir;
  massing(m, &dir);
  util::Vector<uint32_t> label;
  uint32_t roof = kNone;
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    label.append(dir[int(p)]);
    if (roof == kNone && dir[int(p)] == 4 && centroid(m, p)[2] == 3.0) {
      roof = p;
    }
  }
  UvTestLayout &l = m.layout("main");
  seams_between(m, l, std::span<const uint32_t>(label.data(), label.size()));
  ChartExpect &e = expect_charts(o, 0, 11);
  e.topo.append(holed(roof, 1));
  e.every_set = true;
  e.every = disk(0);
}

/* ---- K6: grouped texture sets ----
 * A 4 x 4 grid: the left half has front material 1, the right half front
 * 2 and back 3, with a seam between the halves. */
void gen_k6(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 4, 4);
  util::Vector<uint32_t> label;
  for (uint32_t j = 0; j < 4; j++) {
    for (uint32_t i = 0; i < 4; i++) {
      UvTestPolygon &p = m.polygons[int(g.cell(i, j))];
      p.material[0] = i < 2 ? 1 : 2;
      p.material[1] = i < 2 ? 0 : 3;
    }
  }
  for (const UvTestPolygon &p : m.polygons) {
    label.append(p.material[0]);
  }
  UvTestLayout &l = m.layout("main");
  seams_between(m, l, std::span<const uint32_t>(label.data(), label.size()));
  ChartExpect &e = expect_charts(o, 0, 2);
  e.topo.append(disk(g.cell(0, 0)));
  e.topo.append(disk(g.cell(3, 0)));
}

/* ---- K7: a chart whose input UVs have zero area ----
 * A 4 x 4 grid with every UV at one point (kind 0) or on the line v = 1/2
 * (kind 1). The corners agree, so the islands are one disk. */
void gen_k7(const Point &pt, uint64_t, CaseOut &o)
{
  const bool line = pt.v[0] != 0;
  UvTestMesh &m = o.mesh;
  flat_grid(m, 4, 4);
  m.layout("main");
  set_uvs(m, 0, [&](const double3 &p) { return float2(line ? float(p[0] / 8.0) : 0.5f, 0.5f); });
  expect_one_chart(o, disk(0));
  ChartExpect &isl = expect_charts(o, 0, 1, uv::ChartMode::Islands);
  isl.topo.append(disk(0));
  isl.uv_issues = 0;
}

/* ---- Z1: a grid (0) or a sphere cut pole to pole (1) of about `tris`
 * triangles in T(f) ----
 * The grid is n x n unit quads (2 n^2 triangles); the sphere has nv bands
 * and 2 nv segments (4 nv (nv - 1) triangles) and radius 64 m, so the cells
 * by its poles stay well above the lattice quantum at 10^6. */
void gen_z1(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]), tris = uint32_t(pt.v[1]);
  UvTestMesh &m = o.mesh;
  if (kind == 0) {
    const uint32_t n = tris <= 1000 ? 22 : tris <= 10000 ? 71 : tris <= 100000 ? 224 : 707;
    flat_grid(m, n, n);
    m.layout("main");
  }
  else {
    const uint32_t nv = tris <= 1000 ? 16 : tris <= 10000 ? 50 : tris <= 100000 ? 158 : 500;
    util::Vector<double2> prof;
    sphere_profile(nv, 64.0, prof);
    const RevIdx r = revolve(m, std::span<const double2>(prof.data(), prof.size()), 2 * nv);
    meridian_seam(r, m.layout("main"), 0, r.rings() - 1);
  }
  expect_one_chart(o, disk(0));
}

/* ---- Z2: about `faces` faces of mixed n-gons ----
 * A grid of 2 x 2 blocks of unit cells, each at random (seeded): four
 * quads, eight triangles, two hexagons (cells merged in pairs, with the
 * midpoints of their long sides) or one octagon (the whole block, with its
 * side midpoints). Every block has all its side midpoints, so blocks meet
 * without T-junctions. About 3.75 faces a block. */
void gen_z2(const Point &pt, uint64_t seed, CaseOut &o)
{
  const uint32_t faces = uint32_t(pt.v[0]);
  const uint32_t nb = uint32_t(std::sqrt(faces / 3.75) + 0.5);
  UvTestMesh &m = o.mesh;
  SplitMix64 rng(seed);
  util::Map<uint64_t, uint32_t> at;
  auto v = [&](uint32_t x, uint32_t y) {
    const uint64_t key = (uint64_t(x) << 32) | y;
    if (const uint32_t *i = at.lookup_ptr(key)) {
      return *i;
    }
    const uint32_t i = m.vertex(double(x), double(y), 0.0);
    at.add(key, i);
    return i;
  };
  for (uint32_t by = 0; by < nb; by++) {
    for (uint32_t bx = 0; bx < nb; bx++) {
      const uint32_t x = 2 * bx, y = 2 * by;
      switch (rng.below(4)) {
        case 0:
          for (uint32_t j = 0; j < 2; j++) {
            for (uint32_t i = 0; i < 2; i++) {
              m.polygon({{v(x + i, y + j), v(x + i + 1, y + j), v(x + i + 1, y + j + 1), v(x + i, y + j + 1)}});
            }
          }
          break;
        case 1:
          for (uint32_t j = 0; j < 2; j++) {
            for (uint32_t i = 0; i < 2; i++) {
              const uint32_t a = v(x + i, y + j), b = v(x + i + 1, y + j), c = v(x + i + 1, y + j + 1),
                             d = v(x + i, y + j + 1);
              if (rng.coin()) {
                m.polygon({{a, b, c}});
                m.polygon({{a, c, d}});
              }
              else {
                m.polygon({{a, b, d}});
                m.polygon({{b, c, d}});
              }
            }
          }
          break;
        case 2:
          for (uint32_t j = 0; j < 2; j++) {
            m.polygon({{v(x, y + j), v(x + 1, y + j), v(x + 2, y + j), v(x + 2, y + j + 1), v(x + 1, y + j + 1),
                        v(x, y + j + 1)}});
          }
          break;
        default:
          m.polygon({{v(x, y), v(x + 1, y), v(x + 2, y), v(x + 2, y + 1), v(x + 2, y + 2), v(x + 1, y + 2),
                      v(x, y + 2), v(x, y + 1)}});
          break;
      }
    }
  }
  m.layout("main");
  expect_one_chart(o, disk(0));
}

const Point kK1[] = {{{10}}, {{100}}};
const Point kK2[] = {{{50}}, {{500}}};
const Point kOne[] = {{{0}}};
const Point kK4[] = {{{64, 1000, 4096}}};
const Point kK5[] = {{{64, 2}}, {{64, 4}}, {{1024, 2}}, {{1024, 4}}, {{4096, 2}}, {{4096, 4}}};
const Point kKind2[] = {{{0}}, {{1}}};
const Point kZ1[] = {{{0, 1e3}},       {{0, 1e4}},       {{0, 1e5}, true}, {{0, 1e6}, true},
                     {{1, 1e3}},       {{1, 1e4}},       {{1, 1e5}, true}, {{1, 1e6}, true}};
const Point kZ2[] = {{{1e3}}, {{1e4}}, {{1e5}, true}};

const CaseDef kK[] = {
    {.id = "K1", .group = Group::K, .title = "n^2 charts of two triangles each", .params = {"n"}, .sweep = kK1,
     .coords = kAllCoords, .gen = gen_k1},
    {.id = "K2", .group = Group::K, .title = "one large chart with `count` tiny ones", .params = {"count"},
     .sweep = kK2, .coords = kAllCoords, .gen = gen_k2},
    {.id = "K3", .group = Group::K, .title = "charts of aspect 1 to 10^4", .sweep = kOne, .coords = kAllCoords,
     .gen = gen_k3},
    {.id = "K4", .group = Group::K, .title = "charts that overflow a page at a fixed density (UDIM spill)",
     .params = {"charts", "density", "page"}, .sweep = kK4, .coords = kAllCoords, .gen = gen_k4},
    {.id = "K5", .group = Group::K, .title = "lightmap of res^2 texels, pad texels of padding, on a massing model",
     .params = {"res", "pad"}, .sweep = kK5, .coords = kAllCoords, .gen = gen_k5},
    {.id = "K6", .group = Group::K, .title = "grouped texture sets: two front materials, one back", .sweep = kOne,
     .coords = kAllCoords, .gen = gen_k6},
    {.id = "K7", .group = Group::K, .title = "input UVs of zero area: a point (0) or a line (1)",
     .params = {"line"}, .sweep = kKind2, .coords = kAllCoords, .gen = gen_k7},
};

const CaseDef kZ[] = {
    {.id = "Z1", .group = Group::Z, .title = "grid (0) or sphere cut pole to pole (1) of about `tris` triangles",
     .params = {"kind", "tris"}, .sweep = kZ1, .coords = kAllCoords, .gen = gen_z1},
    {.id = "Z2", .group = Group::Z, .title = "about `faces` faces of mixed n-gons", .params = {"faces"},
     .sweep = kZ2, .coords = kAllCoords, .seeded = true, .gen = gen_z2},
};

} // namespace

std::span<const CaseDef> cases_k()
{
  return kK;
}
std::span<const CaseDef> cases_z()
{
  return kZ;
}

} // namespace ubertopo::test::uvcases
