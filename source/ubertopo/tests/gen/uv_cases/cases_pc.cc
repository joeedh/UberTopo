/* Cases P (pins and input UVs) and C (charting, seams and editing), plan
 * 2026-12-02-uv-generation §7.2. */

#include <cstring>
#include <limits>

#include "litestl/math/detmath.h"
#include "shapes.h"

namespace ubertopo::test::uvcases {

namespace {

namespace detmath = litestl::math::detmath;
using uv::ChartClass;

float2 iso_uv(const double3 &p)
{
  return float2(float(p[0] / 8.0 + 0.25), float(p[1] / 8.0 + 0.25));
}

/* ---- the pin cases' chart ----
 * A flat 4 x 4 grid of unit quads; every corner's UV is the isometric
 * layout (x, y) / 8 + 1/4 (exact in float). */
GridIdx pin_grid(CaseOut &o, uint32_t n = 4)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, n, n);
  m.layout("main");
  set_uvs(m, 0, [](const double3 &p) { return iso_uv(p); });
  return g;
}

/* sets every corner's UV at position v */
void set_uv_at(UvTestMesh &m, uint32_t v, const float2 &uv)
{
  util::Vector<uint32_t, 8> cs;
  corners_at(m, v, cs);
  for (const uint32_t c : cs) {
    m.layouts[0].uv[int(c)] = uv;
  }
}

ChartTopo pinned_disk(uint32_t hard, uint32_t soft = 0, uint32_t ignored = 0)
{
  ChartTopo t = disk(0);
  t.pins_hard = int32_t(hard);
  t.pins_soft = int32_t(soft);
  t.pins_ignored = int32_t(ignored);
  return t;
}

/* ---- P1: no pin (0), one pin (1), two pins at the same point (2) ---- */
void gen_p1(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]);
  const GridIdx g = pin_grid(o);
  if (kind >= 1) {
    pin_vertex(o.mesh, 0, g.v(0, 0));
  }
  if (kind == 2) {
    /* (4, 4) pinned to (0, 0)'s target */
    set_uv_at(o.mesh, g.v(4, 4), iso_uv(double3(0, 0, 0)));
    pin_vertex(o.mesh, 0, g.v(4, 4));
  }
  expect_one_chart(o, pinned_disk(kind));
}

/* ---- P2: k collinear pins along the bottom row ---- */
void gen_p2(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t k = uint32_t(pt.v[0]);
  const GridIdx g = pin_grid(o);
  for (uint32_t i = 0; i < k; i++) {
    pin_vertex(o.mesh, 0, g.v(i, 0));
  }
  expect_one_chart(o, pinned_disk(k));
}

/* ---- P3: two pins f times as far apart as the isometry puts them ---- */
void gen_p3(const Point &pt, uint64_t, CaseOut &o)
{
  const double f = pt.v[0];
  const GridIdx g = pin_grid(o);
  set_uv_at(o.mesh, g.v(4, 0), float2(float(0.25 + f * 0.5), 0.25f));
  pin_vertex(o.mesh, 0, g.v(0, 0));
  pin_vertex(o.mesh, 0, g.v(4, 0));
  expect_one_chart(o, pinned_disk(2));
}

/* ---- P4: three pins met only by a reflection ----
 * The whole input layout is mirrored, u = 3/4 - x / 8, and three corners
 * of the grid are pinned to it. */
void gen_p4(const Point &, uint64_t, CaseOut &o)
{
  const GridIdx g = pin_grid(o);
  set_uvs(o.mesh, 0, [](const double3 &p) { return float2(float(0.75 - p[0] / 8.0), float(p[1] / 8.0 + 0.25)); });
  for (const uint32_t v : {g.v(0, 0), g.v(4, 0), g.v(0, 4)}) {
    pin_vertex(o.mesh, 0, v);
  }
  expect_one_chart(o, pinned_disk(3));
}

/* ---- P5: interior pins only: (2, 2) (k = 1) or four around it (k = 4) ---- */
void gen_p5(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t k = uint32_t(pt.v[0]);
  const GridIdx g = pin_grid(o);
  if (k == 1) {
    pin_vertex(o.mesh, 0, g.v(2, 2));
  }
  else {
    for (const uint32_t v : {g.v(1, 1), g.v(3, 1), g.v(1, 3), g.v(3, 3)}) {
      pin_vertex(o.mesh, 0, v);
    }
  }
  expect_one_chart(o, pinned_disk(k));
}

/* ---- P6: pinned coedges of one UV vertex with different targets ----
 * The four corners at (2, 2) are pinned; kind 2: two of them moved by a
 * texel, kind 4: all four at different targets. A soft pin (§4.2). */
void gen_p6(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]);
  const GridIdx g = pin_grid(o);
  util::Vector<uint32_t, 8> cs;
  corners_at(o.mesh, g.v(2, 2), cs);
  UvTestLayout &l = o.mesh.layouts[0];
  const uint32_t moved = kind == 2 ? 2 : uint32_t(cs.size());
  for (uint32_t i = 0; i < moved && i < uint32_t(cs.size()); i++) {
    l.uv[int(cs[int(i)])] = float2(0.5f + 0.0625f * float(i + 1), 0.5f);
  }
  pin_vertex(o.mesh, 0, g.v(2, 2));
  expect_one_chart(o, pinned_disk(0, 1));
}

/* ---- P7: non-finite input UVs and pin targets ----
 * A 3 x 3 grid with isometric UVs, except one corner each at:
 *  (1, 1): unset (canonical NaN), pinned;
 *  (2, 2): (+inf, v), a fault, pinned;
 *  (2, 1): a NaN with another payload, a fault;
 *  (1, 2): (u, -inf), a fault.
 * (0, 0) is pinned with a finite target. Seams mode: one hard pin, two
 * pins ignored. Islands mode: four corners reported. */
void gen_p7(const Point &, uint64_t, CaseOut &o)
{
  const GridIdx g = pin_grid(o, 3);
  UvTestMesh &m = o.mesh;
  UvTestLayout &l = m.layouts[0];
  const float inf = std::numeric_limits<float>::infinity();
  float nan_payload;
  const uint32_t bits = 0x7FC00001u;
  memcpy(&nan_payload, &bits, 4);
  util::Vector<uint32_t, 8> cs;
  auto first_corner = [&](uint32_t v) {
    corners_at(m, v, cs);
    return cs[0];
  };
  const uint32_t c_unset = first_corner(g.v(1, 1)), c_inf = first_corner(g.v(2, 2));
  const uint32_t c_nan = first_corner(g.v(2, 1)), c_ninf = first_corner(g.v(1, 2));
  l.uv[int(c_unset)] = uv::unset_uv();
  l.uv[int(c_inf)] = float2(inf, 0.5f);
  l.uv[int(c_nan)] = float2(nan_payload, nan_payload);
  l.uv[int(c_ninf)] = float2(0.5f, -inf);
  l.pin.resize(int(m.corner_count()));
  for (int i = 0; i < l.pin.size(); i++) {
    l.pin[i] = 0;
  }
  l.pin[int(c_unset)] = 1;
  l.pin[int(c_inf)] = 1;
  pin_vertex(m, 0, g.v(0, 0));
  expect_one_chart(o, pinned_disk(1, 0, 2));
  ChartExpect &isl = expect_charts(o, 0, -1, uv::ChartMode::Islands);
  isl.uv_issues = 4;
}

/* ---- P8: a pinned chart going through packing (W16) ----
 * An 8 x 4 grid cut by a seam at x = 4: the left chart has two hard pins,
 * the right none. */
void gen_p8(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 8, 4);
  UvTestLayout &l = m.layout("main");
  for (uint32_t y = 0; y < 4; y++) {
    l.seams.append({g.v(4, y), g.v(4, y + 1)});
  }
  set_uvs(m, 0, [](const double3 &p) { return iso_uv(p); });
  pin_vertex(m, 0, g.v(0, 0));
  pin_vertex(m, 0, g.v(0, 4));
  ChartExpect &e = expect_charts(o, 0, 2);
  ChartTopo left = disk(g.cell(0, 0)), right = disk(g.cell(7, 0));
  left.pins_hard = 2;
  right.pins_hard = 0;
  e.topo.append(left);
  e.topo.append(right);
}

/* ---- C1: every edge a seam: one chart per face ----
 * kind 0: an n x n grid; kind 1: a sphere of n bands. */
void gen_c1(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]), n = uint32_t(pt.v[1]);
  UvTestMesh &m = o.mesh;
  if (kind == 0) {
    flat_grid(m, n, n);
  }
  else {
    util::Vector<double2> prof;
    sphere_profile(n, 1.0, prof);
    revolve(m, std::span<const double2>(prof.data(), prof.size()), 2 * n);
  }
  UvTestLayout &l = m.layout("main");
  all_seams(m, l);
  ChartExpect &e = expect_charts(o, 0, int32_t(m.polygons.size()));
  e.every_set = true;
  e.every = disk(0);
}

/* ---- C2: no seams on an open mesh ----
 * kind 0: an 8 x 8 grid (a disk); kind 1: an open cylinder (an annulus);
 * kind 2: a torus with one face removed (a handle, one boundary). */
void gen_c2(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  ChartTopo t;
  if (kind == 0) {
    flat_grid(m, 8, 8);
    t = disk(0);
  }
  else if (kind == 1) {
    const double2 prof[] = {{1, 0}, {1, 1}, {1, 2}};
    revolve(m, prof, 16);
    t = holed(0, 1);
  }
  else {
    torus(m, 2.0, 0.75, 16, 8, [](uint32_t i, uint32_t j) { return i == 0 && j == 0; });
    t = handles(0, 1, 1);
  }
  m.layout("main");
  expect_one_chart(o, t);
}

/* a 5 x 3 x 1 slab with two 1 x 1 holes through it: genus 2 */
void genus2_slab(UvTestMesh &m)
{
  util::Vector<std::array<int32_t, 3>, 16> cells;
  for (int32_t y = 0; y < 3; y++) {
    for (int32_t x = 0; x < 5; x++) {
      if (!(y == 1 && (x == 1 || x == 3))) {
        cells.append({x, y, 0});
      }
    }
  }
  voxels(m, std::span<const std::array<int32_t, 3>>(cells.data(), cells.size()), 1.0);
}

/* ---- C3: seams that leave a chart with a handle ----
 * kind 0: a torus with a seam loop around a 2 x 2 patch: the patch, and
 *         the rest with its handle and one boundary;
 * kind 1: a genus-2 slab with a seam around one hole's top rim: one chart
 *         of genus 1 with two boundaries;
 * kind 2: the genus-2 slab with no seams. */
void gen_c3(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  if (kind == 0) {
    const TorusIdx t = torus(m, 2.0, 0.75, 16, 8);
    UvTestLayout &l = m.layout("main");
    for (uint32_t k = 4; k < 6; k++) {
      l.seams.append({t.v(k, 2), t.v(k + 1, 2)});
      l.seams.append({t.v(k, 4), t.v(k + 1, 4)});
    }
    for (uint32_t k = 2; k < 4; k++) {
      l.seams.append({t.v(4, k), t.v(4, k + 1)});
      l.seams.append({t.v(6, k), t.v(6, k + 1)});
    }
    ChartExpect &e = expect_charts(o, 0, 2);
    e.topo.append(handles(t.poly(0, 0), 1, 1));
    e.topo.append(disk(t.poly(4, 2)));
    return;
  }
  genus2_slab(m);
  UvTestLayout &l = m.layout("main");
  if (kind == 1) {
    const double rim[5][2] = {{1, 1}, {2, 1}, {2, 2}, {1, 2}, {1, 1}};
    for (int i = 0; i < 4; i++) {
      l.seams.append({find_position(m, double3(rim[i][0], rim[i][1], 1)),
                      find_position(m, double3(rim[i + 1][0], rim[i + 1][1], 1))});
    }
    expect_one_chart(o, handles(0, 1, 2));
  }
  else {
    expect_one_chart(o, handles(0, 2, 0));
  }
}

/* ---- C4: meshes for automatic charting (W15) ----
 * 0: a cube (a 3 x 3 x 3 block of voxels); 1: a capped cylinder; 2: a
 * sphere; 3: a torus; 4: a terrain-like height field; 5: a building
 * massing model (a 4 x 3 block with a two-storey tower). No seams: the
 * stated topology is that of the whole surface. */
void gen_c4(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  ChartTopo t = closed(0);
  switch (kind) {
    case 0: {
      util::Vector<std::array<int32_t, 3>, 32> cells;
      for (int32_t z = 0; z < 3; z++) {
        for (int32_t y = 0; y < 3; y++) {
          for (int32_t x = 0; x < 3; x++) {
            cells.append({x, y, z});
          }
        }
      }
      voxels(m, std::span<const std::array<int32_t, 3>>(cells.data(), cells.size()), 0.5);
      break;
    }
    case 1: {
      const double2 prof[] = {{0, 0}, {1, 0}, {1, 1}, {1, 2}, {0, 2}};
      revolve(m, prof, 16);
      break;
    }
    case 2: {
      util::Vector<double2> prof;
      sphere_profile(8, 1.0, prof);
      revolve(m, std::span<const double2>(prof.data(), prof.size()), 16);
      break;
    }
    case 3:
      torus(m, 2.0, 0.75, 24, 12);
      t = handles(0, 1, 0);
      break;
    case 4:
      grid(
          m, 16, 16,
          [](uint32_t i, uint32_t j) {
            double s1, c1, s2, c2;
            detmath::sincos(0.5 * i, &s1, &c1);
            detmath::sincos(0.375 * j, &s2, &c2);
            return double3(0.5 * i, 0.5 * j, 0.5 * s1 * c2 + 0.125 * c1);
          },
          Tri::Alt);
      t = disk(0);
      break;
    default:
      massing(m);
      break;
  }
  m.layout("main");
  expect_one_chart(o, t);
}

/* ---- C5: excluded faces (F2) that punch holes in a chart ----
 * A 5 x 5 grid in which h interior cells (not touching) are each a face
 * A B C D E with E on B-C: its loop touches itself, so it has no T(f).
 * It shares A-B, B-C and C-D with its neighbours; the chart has a hole
 * where each one is. */
void gen_c5(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t h = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  auto bad = [&](uint32_t i, uint32_t j) {
    return h == 1 ? (i == 2 && j == 2) : ((i == 1 || i == 3) && (j == 1 || j == 3));
  };
  const GridIdx g = grid(
      m, 5, 5, [](uint32_t x, uint32_t y) { return double3(x, y, 0.0); }, Tri::Quads, nullptr, bad);
  util::Vector<uint32_t, 4> bad_polys;
  for (uint32_t j = 0; j < 5; j++) {
    for (uint32_t i = 0; i < 5; i++) {
      if (bad(i, j)) {
        const uint32_t e = m.vertex(i + 1.0, j + 0.5, 0.0);
        bad_polys.append(m.polygon({{g.v(i, j), g.v(i + 1, j), g.v(i + 1, j + 1), g.v(i, j + 1), e}}));
      }
    }
  }
  m.layout("main");
  for (const uint32_t p : bad_polys) {
    o.notess.append({p, topo::TessStatus::NotProjectable});
  }
  expect_one_chart(o, holed(0, h));
}

/* ---- C6: unwrap, split edges and faces in the editor, unwrap again ----
 * The starting mesh only: a 4 x 4 grid with a seam down x = 2 and
 * isometric UVs. */
void gen_c6(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 4, 4);
  UvTestLayout &l = m.layout("main");
  for (uint32_t y = 0; y < 4; y++) {
    l.seams.append({g.v(2, y), g.v(2, y + 1)});
  }
  set_uvs(m, 0, [](const double3 &p) { return iso_uv(p); });
  ChartExpect &e = expect_charts(o, 0, 2);
  e.topo.append(disk(g.cell(0, 0)));
  e.topo.append(disk(g.cell(3, 0)));
}

const Point kKind2[] = {{{0}}, {{1}}};
const Point kKind3[] = {{{0}}, {{1}}, {{2}}};
const Point kOne[] = {{{0}}};
const Point kP2[] = {{{3}}, {{5}}};
const Point kP3[] = {{{2}}, {{0.5}}};
const Point kP5[] = {{{1}}, {{4}}};
const Point kP6[] = {{{2}}, {{4}}};
const Point kC1[] = {{{0, 4}}, {{0, 16}}, {{1, 8}}};
const Point kC4[] = {{{0}}, {{1}}, {{2}}, {{3}}, {{4}}, {{5}}};
const Point kC5[] = {{{1}}, {{4}}};

const char *const kNotEditor = "the edit steps run in UberTopo's editor";

const CaseDef kP[] = {
    {.id = "P1", .group = Group::P, .title = "no pin (0), one pin (1), two pins at the same point (2)",
     .params = {"kind"}, .sweep = kKind3, .coords = kAllCoords, .gen = gen_p1},
    {.id = "P2", .group = Group::P, .title = "k collinear pins", .params = {"k"}, .sweep = kP2,
     .coords = kAllCoords, .gen = gen_p2},
    {.id = "P3", .group = Group::P, .title = "two pins f times their isometric distance apart (stretching)",
     .params = {"f"}, .sweep = kP3, .coords = kAllCoords, .gen = gen_p3},
    {.id = "P4", .group = Group::P, .title = "three pins met only by a reflection (mirrored order)",
     .sweep = kOne, .coords = kAllCoords, .gen = gen_p4},
    {.id = "P5", .group = Group::P, .title = "k interior pins", .params = {"k"}, .sweep = kP5,
     .coords = kAllCoords, .gen = gen_p5},
    {.id = "P6", .group = Group::P, .title = "pinned coedges of one UV vertex at 2 or 4 different targets",
     .params = {"targets"}, .sweep = kP6, .coords = kAllCoords, .gen = gen_p6},
    {.id = "P7", .group = Group::P, .title = "non-finite input UVs and pin targets", .sweep = kOne,
     .coords = kAllCoords, .gen = gen_p7},
    {.id = "P8", .group = Group::P, .title = "a pinned chart beside an unpinned one, for packing", .sweep = kOne,
     .coords = kAllCoords, .gen = gen_p8},
};

const CaseDef kC[] = {
    {.id = "C1", .group = Group::C, .title = "every edge a seam: grid of n (0) or sphere of n bands (1)",
     .params = {"kind", "n"}, .sweep = kC1, .coords = kAllCoords, .gen = gen_c1},
    {.id = "C2", .group = Group::C, .title = "no seams on an open grid (0), cylinder (1), holed torus (2)",
     .params = {"kind"}, .sweep = kKind3, .coords = kAllCoords, .gen = gen_c2},
    {.id = "C3", .group = Group::C,
     .title = "seams leaving a handle: torus with a patch cut out (0), genus-2 slab with a rim seam (1), without (2)",
     .params = {"kind"}, .sweep = kKind3, .coords = kAllCoords, .gen = gen_c3},
    {.id = "C4", .group = Group::C,
     .title = "automatic charting input: cube, capped cylinder, sphere, torus, terrain, massing (0-5)",
     .params = {"kind"}, .sweep = kC4, .coords = kAllCoords, .status = Status::Partial,
     .status_note = "the meshes only: automatic charting is W15; the massing model is a voxel union, not "
                    "tests/gen/buildings.h (its rooms emit to topo::Builder, not to a UvTestMesh)",
     .gen = gen_c4},
    {.id = "C5", .group = Group::C, .title = "h excluded faces (F2) punching holes in a chart", .params = {"h"},
     .sweep = kC5, .coords = kAllCoords, .blender = Blender::NotApplicable,
     .blender_note = "Blender triangulates crossing loops its own way; the case is D2's exclusion", .gen = gen_c5},
    {.id = "C6", .group = Group::C, .title = "unwrap, split edges and faces in the editor, unwrap again",
     .sweep = kOne, .coords = kAllCoords, .blender = Blender::NotApplicable, .blender_note = kNotEditor,
     .status = Status::Partial,
     .status_note = "the starting mesh only: the unwrap needs a solver (W10) and the write path (W17); the "
                    "edits are a test procedure, not a mesh",
     .gen = gen_c6},
};

} // namespace

std::span<const CaseDef> cases_p()
{
  return kP;
}
std::span<const CaseDef> cases_c()
{
  return kC;
}

} // namespace ubertopo::test::uvcases
