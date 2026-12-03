/* Cases T (topology and orientation), plan 2026-12-02-uv-generation §7.2.
 *
 * Each states the chart topology W3a's ChartSet must find: the class, chi,
 * b and g of §4.4a step 6. */

#include "shapes.h"

namespace ubertopo::test::uvcases {

namespace {

using uv::ChartClass;
using uv::ChartMode;

/* a unit sphere, nu = 2 nv segments around */
RevIdx sphere(UvTestMesh &m, uint32_t nv, double radius = 1.0)
{
  util::Vector<double2> prof;
  sphere_profile(nv, radius, prof);
  return revolve(m, std::span<const double2>(prof.data(), prof.size()), 2 * nv);
}

/* ---- T1: a closed sphere, no seams ---- */
void gen_t1(const Point &pt, uint64_t, CaseOut &o)
{
  sphere(o.mesh, uint32_t(pt.v[0]));
  o.mesh.layout("main");
  expect_one_chart(o, closed(0));
}

/* ---- T2: a torus with 0, 1 or 2 seam loops ----
 * One meridian loop doesn't separate it: an annulus. A meridian and a
 * longitude cut it to a disk. */
void gen_t2(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t seams = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  const TorusIdx t = torus(m, 2.0, 0.75, 16, 8);
  UvTestLayout &l = m.layout("main");
  if (seams >= 1) {
    torus_meridian_seam(t, l, 0);
  }
  if (seams >= 2) {
    torus_longitude_seam(t, l, 0);
  }
  const ChartTopo want[3] = {handles(0, 1, 0), holed(0, 1), disk(0)};
  expect_one_chart(o, want[seams]);
}

/* ---- T3: a disk with h holes ----
 * kind 0: a grid with h cells left out, none touching another;
 * kind 1: one face with h hole loops (P4: Blender has no such face). */
void gen_t3(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t h = uint32_t(pt.v[0]), kind = uint32_t(pt.v[1]);
  UvTestMesh &m = o.mesh;
  /* holes on a cols x rows lattice of odd cells */
  const uint32_t cols = h >= 5 ? 5 : h, rows = (h + cols - 1) / cols;
  if (kind == 0) {
    const GridIdx g = grid(
        m, 2 * cols + 1, 2 * rows + 1, [](uint32_t x, uint32_t y) { return double3(x, y, 0.0); }, Tri::Quads,
        nullptr, [&](uint32_t i, uint32_t j) {
          if ((i & 1) == 0 || (j & 1) == 0) {
            return false;
          }
          return (j / 2) * cols + i / 2 < h;
        });
    (void)g;
  }
  else {
    Pts P(m);
    const double w = 2.0 * cols + 1, ht = 2.0 * rows + 1;
    util::Vector<uint32_t, 128> verts;
    util::Vector<uint32_t, 32> sizes;
    for (const uint32_t v : {P(0, 0), P(w, 0), P(w, ht), P(0, ht)}) {
      verts.append(v);
    }
    sizes.append(4);
    for (uint32_t k = 0; k < h; k++) {
      const double x = 2.0 * (k % cols) + 1, y = 2.0 * (k / cols) + 1;
      /* clockwise: against the outer loop */
      for (const uint32_t v : {P(x, y), P(x, y + 1), P(x + 1, y + 1), P(x + 1, y)}) {
        verts.append(v);
      }
      sizes.append(4);
    }
    m.polygon(std::span<const uint32_t>(verts.data(), verts.size()),
              std::span<const uint32_t>(sizes.data(), sizes.size()));
    o.blender = Blender::NotApplicable;
    o.blender_note = "Blender has no faces with holes (P4)";
  }
  m.layout("main");
  expect_one_chart(o, holed(0, h));
}

/* ---- T4: bow-ties ----
 * kind 0: a path of seven cells around a 3 x 3 block whose ends touch at
 *         (1, 1) only: one chart, a strip, with two UV vertices there;
 * kind 1: two triangles touching at one vertex: two charts. */
void gen_t4(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  if (pt.v[0] == 0) {
    const GridIdx g = grid(
        m, 3, 3, [](uint32_t x, uint32_t y) { return double3(x, y, 0.0); }, Tri::Quads, nullptr,
        [](uint32_t i, uint32_t j) { return (i == 0 && j == 0) || (i == 1 && j == 1); });
    m.layout("main");
    expect_one_chart(o, disk(g.cell(1, 0)));
  }
  else {
    const uint32_t c = m.vertex(0, 0, 0);
    const uint32_t a = m.polygon({{c, m.vertex(1, 0, 0), m.vertex(0, 1, 0)}});
    const uint32_t b = m.polygon({{c, m.vertex(-1, 0, 0), m.vertex(0, -1, 0)}});
    m.layout("main");
    ChartExpect &e = expect_charts(o, 0, 2);
    e.topo.append(disk(a));
    e.topo.append(disk(b));
  }
}

/* ---- T5: an edge with three faces ----
 * Three pages of two quads each on the edge x = y = 0, z in [0, 1]: the
 * edge is a forced seam, so each page is a chart. */
void gen_t5(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  Pts P(m);
  const uint32_t a = P(0, 0, 0), b = P(0, 0, 1);
  const double dir[3][2] = {{1, 0}, {0, 1}, {-1, -1}};
  uint32_t first[3];
  for (int k = 0; k < 3; k++) {
    const double dx = dir[k][0], dy = dir[k][1];
    const uint32_t c = P(dx, dy, 0), d = P(dx, dy, 1), e = P(2 * dx, 2 * dy, 0), f = P(2 * dx, 2 * dy, 1);
    first[k] = m.polygon({{a, c, d, b}});
    m.polygon({{c, e, f, d}});
  }
  m.layout("main");
  ChartExpect &e = expect_charts(o, 0, 3);
  e.forced_seams = 1;
  for (int k = 0; k < 3; k++) {
    e.topo.append(disk(first[k]));
  }
}

/* ---- T6: a Moebius strip of n quads, with no seam or one rung cut ---- */
void gen_t6(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t n = uint32_t(pt.v[0]), cut = uint32_t(pt.v[1]);
  UvTestMesh &m = o.mesh;
  const double R = 4.0, w = 1.0;
  /* rung i at angle 2 pi i / n, its width turned by half that angle */
  const uint32_t base = uint32_t(m.positions.size());
  for (uint32_t i = 0; i < n; i++) {
    double s, c, sh, ch;
    turn(i, n, s, c);
    turn(i, 2 * n, sh, ch); /* half the angle */
    for (const double t : {-w, w}) {
      const double r = R + t * ch;
      m.vertex(r * c, r * s, t * sh);
    }
  }
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t a0 = base + 2 * i, a1 = a0 + 1;
    uint32_t b0, b1;
    if (i + 1 < n) {
      b0 = base + 2 * (i + 1);
      b1 = b0 + 1;
    }
    else { /* the half twist: the last rung meets the first upside down */
      b0 = base + 1;
      b1 = base;
    }
    m.polygon({{a0, b0, b1, a1}});
  }
  UvTestLayout &l = m.layout("main");
  if (cut) {
    l.seams.append({base, base + 1});
    expect_one_chart(o, disk(0));
  }
  else {
    expect_one_chart(o, topo_of(0, ChartClass::NonOrientable, 0, 1, 1));
  }
}

/* ---- T7: random fronts on a manifold mesh (seeded) ----
 * base 0: an 8 x 8 grid (a disk); base 1: a sphere (closed). Each polygon
 * is reversed with probability 1/2; the charts must be as if consistent. */
void gen_t7(const Point &pt, uint64_t seed, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  SplitMix64 rng(seed);
  if (pt.v[0] == 0) {
    flat_grid(m, 8, 8, 0.0, 0.0, 1.0, Tri::Alt);
  }
  else {
    sphere(m, 8);
  }
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    if (rng.coin()) {
      reverse_polygon(m, p);
    }
  }
  m.layout("main");
  expect_one_chart(o, pt.v[0] == 0 ? disk(0) : closed(0));
}

/* ---- T8: a single face ----
 * kind 0: a triangle; 1: a convex 7-gon; 2: a square with a square hole. */
void gen_t8(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const uint32_t kind = uint32_t(pt.v[0]);
  if (kind == 0) {
    m.polygon({{m.vertex(0, 0, 0), m.vertex(1, 0, 0), m.vertex(0.25, 0.75, 0)}});
  }
  else if (kind == 1) {
    util::Vector<uint32_t, 8> v;
    for (uint32_t i = 0; i < 7; i++) {
      double s, c;
      turn(i, 7, s, c);
      v.append(m.vertex(c, s, 0.0));
    }
    const uint32_t sizes[1] = {7};
    m.polygon(std::span<const uint32_t>(v.data(), v.size()), std::span<const uint32_t>(sizes, 1));
  }
  else {
    Pts P(m);
    m.polygon({{P(0, 0), P(4, 0), P(4, 4), P(0, 4)}, {P(1, 1), P(1, 3), P(3, 3), P(3, 1)}});
    o.blender = Blender::NotApplicable;
    o.blender_note = "Blender has no faces with holes (P4)";
  }
  m.layout("main");
  expect_one_chart(o, kind == 2 ? holed(0, 1) : disk(0));
}

/* ---- T9: slits on a 4 x 4 grid ----
 * kind 0: from the boundary into the chart: still a disk;
 * kind 1: two edges, both ends inside: the slit is a hole;
 * kind 2: one edge, both ends inside: its sides share their UV vertices,
 *         so it is no boundary at all (§4.4a step 6). */
void gen_t9(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 4, 4);
  UvTestLayout &l = m.layout("main");
  const uint32_t kind = uint32_t(pt.v[0]);
  if (kind == 0) {
    l.seams.append({g.v(0, 2), g.v(1, 2)});
    l.seams.append({g.v(1, 2), g.v(2, 2)});
  }
  else if (kind == 1) {
    l.seams.append({g.v(1, 2), g.v(2, 2)});
    l.seams.append({g.v(2, 2), g.v(3, 2)});
  }
  else {
    l.seams.append({g.v(1, 2), g.v(2, 2)});
  }
  expect_one_chart(o, kind == 1 ? holed(0, 1) : disk(0));
}

/* ---- T10: a closed seam loop inside a chart ----
 * A 6 x 6 grid with a seam around the middle 2 x 2 cells: an annulus and
 * a disk. */
void gen_t10(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 6, 6);
  UvTestLayout &l = m.layout("main");
  for (uint32_t k = 2; k < 4; k++) {
    l.seams.append({g.v(k, 2), g.v(k + 1, 2)});
    l.seams.append({g.v(k, 4), g.v(k + 1, 4)});
    l.seams.append({g.v(2, k), g.v(2, k + 1)});
    l.seams.append({g.v(4, k), g.v(4, k + 1)});
  }
  ChartExpect &e = expect_charts(o, 0, 2);
  e.topo.append(holed(g.cell(0, 0), 1));
  e.topo.append(disk(g.cell(2, 2)));
}

/* ---- T11: a two-sided interior wall between two rooms (P6, OI-UV-7) ----
 * Two 2 m boxes sharing the wall x = 2, emitted once. The wall's four edges
 * have three faces each (forced seams), so the wall is a chart of its own
 * and each room's other five faces an open box. Materials: the outside is
 * 0, room A's inside 1, room B's 2; the wall's front faces B. */
void gen_t11(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  Pts P(m);
  auto quad = [&](std::array<double, 3> a, std::array<double, 3> b, std::array<double, 3> c,
                  std::array<double, 3> d, uint32_t front, uint32_t back) {
    const uint32_t p = m.polygon({{P(a[0], a[1], a[2]), P(b[0], b[1], b[2]), P(c[0], c[1], c[2]),
                                   P(d[0], d[1], d[2])}});
    m.polygons[int(p)].material[0] = front;
    m.polygons[int(p)].material[1] = back;
    return p;
  };
  /* the five outer faces of a box [x0, x0 + 2] x [0, 2]^2 without its wall
   * at x = 2, fronts outward */
  auto room = [&](double x0, uint32_t inside) {
    const double x1 = x0 + 2;
    const double xo = x0 == 0 ? 0 : 4; /* the outer end wall */
    uint32_t first = quad({x0, 0, 0}, {x0, 2, 0}, {x1, 2, 0}, {x1, 0, 0}, 0, inside); /* floor */
    quad({x0, 0, 2}, {x1, 0, 2}, {x1, 2, 2}, {x0, 2, 2}, 0, inside);                /* ceiling */
    quad({x0, 0, 0}, {x1, 0, 0}, {x1, 0, 2}, {x0, 0, 2}, 0, inside);                /* y = 0 */
    quad({x0, 2, 0}, {x0, 2, 2}, {x1, 2, 2}, {x1, 2, 0}, 0, inside);                /* y = 2 */
    if (xo == 0) {
      quad({0, 0, 0}, {0, 0, 2}, {0, 2, 2}, {0, 2, 0}, 0, inside);
    }
    else {
      quad({4, 0, 0}, {4, 2, 0}, {4, 2, 2}, {4, 0, 2}, 0, inside);
    }
    return first;
  };
  const uint32_t ra = room(0, 1);
  const uint32_t rb = room(2, 2);
  const uint32_t wall = quad({2, 0, 0}, {2, 2, 0}, {2, 2, 2}, {2, 0, 2}, 2, 1);
  m.layout("main");
  ChartExpect &e = expect_charts(o, 0, 3);
  e.forced_seams = 4;
  e.topo.append(disk(ra));
  e.topo.append(disk(rb));
  e.topo.append(disk(wall));
}

/* ---- T12: Virtual and Aperture faces in the scope ----
 * A 4 x 4 grid: cell (1, 1) is an Aperture and cell (3, 3) Virtual. By
 * default both are excluded and the aperture is a hole; with
 * include_apertures it fills the hole. */
void gen_t12(const Point &, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 4, 4);
  const uint32_t ap = g.cell(1, 1), vi = g.cell(3, 3);
  m.polygons[int(ap)].flags = topo::face_flags::Aperture;
  m.polygons[int(vi)].flags = topo::face_flags::Virtual;
  m.layout("main");
  ChartExpect &a = expect_charts(o, 0, 1);
  a.topo.append(holed(0, 1));
  a.excluded.append({ap, uv::ExcludeCode::Aperture});
  a.excluded.append({vi, uv::ExcludeCode::Virtual});
  ChartExpect &b = expect_charts(o, 0, 1);
  b.opt.include_apertures = true;
  b.topo.append(disk(0));
  b.excluded.append({vi, uv::ExcludeCode::Virtual});
}

const Point kT1[] = {{{4}}, {{16}}};
const Point kT2[] = {{{0}}, {{1}}, {{2}}};
const Point kT3[] = {{{1, 0}}, {{3, 0}}, {{20, 0}}, {{1, 1}}, {{3, 1}}, {{20, 1}}};
const Point kKind2[] = {{{0}}, {{1}}};
const Point kKind3[] = {{{0}}, {{1}}, {{2}}};
const Point kOne[] = {{{0}}};
const Point kT6[] = {{{8, 0}}, {{32, 0}}, {{8, 1}}};

const CaseDef kT[] = {
    {.id = "T1", .group = Group::T, .title = "closed lat-long sphere, no seams", .params = {"nv"}, .sweep = kT1,
     .coords = kAllCoords, .gen = gen_t1},
    {.id = "T2", .group = Group::T, .title = "torus with 0, 1 (non-separating) or 2 seam loops",
     .params = {"seams"}, .sweep = kT2, .coords = kAllCoords, .gen = gen_t2},
    {.id = "T3", .group = Group::T, .title = "disk with h holes: cells left out (kind 0) or one face (kind 1)",
     .params = {"h", "kind"}, .sweep = kT3, .coords = kAllCoords, .gen = gen_t3},
    {.id = "T4", .group = Group::T, .title = "bow-tie: one chart pinched at a vertex (0), two charts touching (1)",
     .params = {"kind"}, .sweep = kKind2, .coords = kAllCoords, .gen = gen_t4},
    {.id = "T5", .group = Group::T, .title = "edge with three faces (three pages)", .sweep = kOne,
     .coords = kAllCoords, .gen = gen_t5},
    {.id = "T6", .group = Group::T, .title = "Moebius strip of n quads, uncut or cut along a rung",
     .params = {"n", "cut"}, .sweep = kT6, .coords = kAllCoords, .gen = gen_t6},
    {.id = "T7", .group = Group::T, .title = "random fronts on a grid (0) or a sphere (1)", .params = {"base"},
     .sweep = kKind2, .coords = kAllCoords, .seeded = true, .gen = gen_t7},
    {.id = "T8", .group = Group::T, .title = "single triangle (0), n-gon (1), face with a hole (2)",
     .params = {"kind"}, .sweep = kKind3, .coords = kAllCoords, .gen = gen_t8},
    {.id = "T9", .group = Group::T, .title = "slit from the boundary (0), inside (1), one interior edge (2)",
     .params = {"kind"}, .sweep = kKind3, .coords = kAllCoords, .gen = gen_t9},
    {.id = "T10", .group = Group::T, .title = "closed seam loop inside a chart: annulus and disk", .sweep = kOne,
     .coords = kAllCoords, .gen = gen_t10},
    {.id = "T11", .group = Group::T, .title = "two-sided interior wall between two rooms (P6)", .sweep = kOne,
     .coords = kAllCoords, .gen = gen_t11},
    {.id = "T12", .group = Group::T, .title = "Virtual and Aperture faces in the scope", .sweep = kOne,
     .coords = kAllCoords, .blender = Blender::NotApplicable,
     .blender_note = "Blender has no Virtual or Aperture faces", .gen = gen_t12},
};

} // namespace

std::span<const CaseDef> cases_t()
{
  return kT;
}

} // namespace ubertopo::test::uvcases
