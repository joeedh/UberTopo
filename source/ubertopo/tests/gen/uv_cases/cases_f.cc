/* Cases F (faces and tessellation), plan 2026-12-02-uv-generation §7.2. */

#include "shapes.h"

namespace ubertopo::test::uvcases {

namespace {

using uv::ChartClass;

uint32_t loop_polygon(UvTestMesh &m, const util::Vector<uint32_t, 64> &v)
{
  const uint32_t sizes[1] = {uint32_t(v.size())};
  return m.polygon(std::span<const uint32_t>(v.data(), v.size()), std::span<const uint32_t>(sizes, 1));
}

/* ---- F1: concave n-gon, star polygon, comb polygon ----
 * kind 0: an L-shaped hexagon; kind 1: a simple star of n points (radii 1
 * and 0.4); kind 2: a comb of n teeth. Each a single planar face. */
void gen_f1(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const uint32_t kind = uint32_t(pt.v[0]), n = uint32_t(pt.v[1]);
  util::Vector<uint32_t, 64> v;
  if (kind == 0) {
    const double xy[6][2] = {{0, 0}, {3, 0}, {3, 1}, {1, 1}, {1, 3}, {0, 3}};
    for (const auto &p : xy) {
      v.append(m.vertex(p[0], p[1], 0.0));
    }
  }
  else if (kind == 1) {
    for (uint32_t i = 0; i < 2 * n; i++) {
      double s, c;
      turn(i, 2 * n, s, c);
      const double r = (i & 1) ? 0.4 : 1.0;
      v.append(m.vertex(r * c, r * s, 0.0));
    }
  }
  else {
    /* the base [0, 2n - 1] x [0, 1], teeth [2k, 2k + 1] x [1, 5] */
    v.append(m.vertex(0, 0, 0));
    v.append(m.vertex(2.0 * n - 1, 0, 0));
    for (int k = int(n) - 1; k >= 0; k--) {
      v.append(m.vertex(2.0 * k + 1, 5, 0));
      v.append(m.vertex(2.0 * k, 5, 0));
      if (k > 0) {
        v.append(m.vertex(2.0 * k, 1, 0));
        v.append(m.vertex(2.0 * k - 1, 1, 0));
      }
    }
  }
  loop_polygon(m, v);
  m.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- F2: planar faces whose loops cross or touch ----
 * The builder accepts each (it checks planarity and winding, not
 * simplicity); FaceTess finds no T(f): NotProjectable (D2). The bad face is
 * the last polygon; a good quad below it shares its bottom edge, except
 * for the pentagram, which stands alone (so its layout has no chart).
 *  0: a pentagram (the outer loop crosses itself);
 *  1: the outer loop touches itself: a vertex on one of its own edges;
 *  2: a hole touching the outer loop at a point;
 *  3: a hole crossing the outer loop;
 *  4: two holes crossing each other;
 *  5: two distinct vertices of one loop at the same point. */
void gen_f2(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  Pts P(m);
  const uint32_t kind = uint32_t(pt.v[0]);
  uint32_t below = kNone;
  auto base_quad = [&](double w) { below = m.polygon({{P(0, -1), P(w, -1), P(w, 0), P(0, 0)}}); };
  uint32_t bad;
  switch (kind) {
    case 0: {
      util::Vector<uint32_t, 64> v;
      for (uint32_t i = 0; i < 5; i++) {
        double s, c;
        turn(2 * i, 5, s, c); /* every second point of a pentagon */
        v.append(P(s, c));
      }
      bad = loop_polygon(m, v);
      break;
    }
    case 1:
      base_quad(4);
      bad = m.polygon({{P(0, 0), P(4, 0), P(4, 2), P(2, 0), P(0, 2)}});
      break;
    case 2:
      base_quad(4);
      bad = m.polygon({{P(0, 0), P(4, 0), P(4, 4), P(0, 4)}, {P(2, 0), P(1, 1), P(3, 1)}});
      break;
    case 3:
      base_quad(4);
      bad = m.polygon({{P(0, 0), P(4, 0), P(4, 4), P(0, 4)}, {P(3, 1), P(3, 3), P(5, 2)}});
      break;
    case 4:
      base_quad(4);
      bad = m.polygon({{P(0, 0), P(4, 0), P(4, 4), P(0, 4)}, {P(1, 1), P(1, 3), P(3, 2)}, {P(2, 1), P(0.5, 2), P(2, 3)}});
      break;
    default: {
      base_quad(2);
      /* (1, 1) twice, as two positions: P would merge them */
      const uint32_t a = m.vertex(1, 1, 0), b = m.vertex(1, 1, 0);
      bad = m.polygon({{P(0, 0), P(2, 0), a, P(2, 2), P(0, 2), b}});
      break;
    }
  }
  m.layout("main");
  o.notess.append({bad, topo::TessStatus::NotProjectable});
  if (below == kNone) {
    expect_charts(o, 0, 0);
  }
  else {
    expect_one_chart(o, disk(below));
  }
}

/* ---- F3: sheared, tilted planar quads where projected and 3-D Delaunay
 * disagree (P3) ----
 * A 4 x 4 grid of rhombi spanned by u = (1, q) and v = (1, -q) on the
 * plane z = a x. The face projects along z, which shortens x by
 * s = sqrt(1 + a^2); with 1 < q < s the projection's Delaunay diagonal is
 * u + v while in 3-D it is u - v. So every quad's T(f) diagonal fails the
 * 3-D test. axis permutes the coordinates so the plane projects along x, y
 * or z. Every value is dyadic, so the plane is exact in every type. */
void gen_f3(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const double a = pt.v[0];
  const uint32_t axis = uint32_t(pt.v[1]);
  /* q between 1 and s: a = 1/2: s = 1.118; 3/4: 1.25; 15/16: 1.371 */
  const double q = a == 0.5 ? 1.0625 : a == 0.75 ? 1.125 : 1.1875;
  const uint32_t n = 4;
  grid(m, n, n, [&](uint32_t i, uint32_t j) {
    const double x = double(i) + double(j), y = q * (double(i) - double(j)), z = a * x;
    /* z (the plane's normal axis) goes to `axis`, x and y follow it */
    double c[3];
    c[axis] = z;
    c[(axis + 1) % 3] = x;
    c[(axis + 2) % 3] = y;
    return double3(c[0], c[1], c[2]);
  });
  m.layout("main");
  expect_one_chart(o, disk(0));
  o.nondelaunay = int32_t(n * n);
}

/* ---- F4: a non-planar quad strip (no flips allowed, P3) ----
 * n quads between (i, 0, 0) and (i, 1, +-h): each a hyperbolic paraboloid,
 * so a projected face. */
void gen_f4(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const double h = pt.v[0];
  grid(m, 8, 1, [&](uint32_t x, uint32_t y) { return double3(x, y, y == 0 ? 0.0 : ((x & 1) ? h : -h)); });
  m.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- F5: one regular n-gon ----
 * planar 0: on z = 0 wavy; 1: planar. A wavy n-gon has z = sin(3 theta) / 8,
 * so it is projected (n > 3). */
void gen_f5(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const uint32_t n = uint32_t(pt.v[0]);
  const bool planar = pt.v[1] != 0;
  util::Vector<uint32_t, 64> v;
  for (uint32_t i = 0; i < n; i++) {
    double s, c, s3, c3;
    turn(i, n, s, c);
    turn(3 * int64_t(i), n, s3, c3);
    v.append(m.vertex(c, s, planar ? 0.0 : s3 / 8.0));
  }
  loop_polygon(m, v);
  m.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- F6: a face with holes inside a chart ----
 * A 3 x 3 grid whose middle cell is one face with h square holes. */
void gen_f6(const Point &pt, uint64_t, CaseOut &o)
{
  UvTestMesh &m = o.mesh;
  const uint32_t h = uint32_t(pt.v[0]);
  const GridIdx g = grid(
      m, 3, 3, [](uint32_t x, uint32_t y) { return double3(x, y, 0.0); }, Tri::Quads, nullptr,
      [](uint32_t i, uint32_t j) { return i == 1 && j == 1; });
  util::Vector<uint32_t, 16> verts;
  util::Vector<uint32_t, 4> sizes;
  for (const uint32_t v : {g.v(1, 1), g.v(2, 1), g.v(2, 2), g.v(1, 2)}) {
    verts.append(v);
  }
  sizes.append(4);
  const double w = 1.0 / (2.0 * h + 1.0);
  for (uint32_t k = 0; k < h; k++) {
    const double x0 = 1.0 + (2.0 * k + 1.0) * w, x1 = x0 + w;
    for (const double3 &p : {double3(x0, 1.25, 0), double3(x0, 1.75, 0), double3(x1, 1.75, 0), double3(x1, 1.25, 0)}) {
      verts.append(m.vertex(p));
    }
    sizes.append(4);
  }
  m.polygon(std::span<const uint32_t>(verts.data(), verts.size()),
            std::span<const uint32_t>(sizes.data(), sizes.size()));
  m.layout("main");
  expect_one_chart(o, holed(0, h));
}

const Point kF1[] = {{{0, 6}}, {{1, 5}}, {{1, 16}}, {{2, 4}}, {{2, 32}}};
const Point kF2[] = {{{0}}, {{1}}, {{2}}, {{3}}, {{4}}, {{5}}};
const Point kF3[] = {{{0.5, 2}}, {{0.75, 2}}, {{0.9375, 2}}, {{0.75, 0}}, {{0.75, 1}}};
const Point kF4[] = {{{0.0625}}, {{0.25}}, {{1}}};
const Point kF5[] = {{{3, 1}}, {{4, 1}}, {{8, 1}}, {{64, 1}}, {{1000, 1}}, {{8, 0}}, {{64, 0}}, {{1000, 0}}};
const Point kF6[] = {{{1}}, {{2}}};

const char *const kHoles = "Blender has no faces with holes (P4)";

const CaseDef kF[] = {
    {.id = "F1", .group = Group::F, .title = "concave L hexagon (0), simple star of n points (1), comb of n teeth (2)",
     .params = {"kind", "n"}, .sweep = kF1, .coords = kAllCoords, .gen = gen_f1},
    {.id = "F2", .group = Group::F,
     .title = "planar face whose loops cross or touch: accepted, no T(f) (NotProjectable, D2)",
     .params = {"kind"}, .sweep = kF2, .coords = kAllCoords, .blender = Blender::NotApplicable,
     .blender_note = "Blender triangulates crossing loops its own way; the case is D2's exclusion", .gen = gen_f2},
    {.id = "F3", .group = Group::F,
     .title = "rhombi on the plane z = a x whose T(f) diagonal fails the 3-D Delaunay test (P3)",
     .params = {"a", "axis"}, .sweep = kF3, .coords = kAllCoords, .gen = gen_f3},
    {.id = "F4", .group = Group::F, .title = "non-planar quad strip, corners +-h (projected faces)",
     .params = {"h"}, .sweep = kF4, .coords = kAllCoords, .gen = gen_f4},
    {.id = "F5", .group = Group::F, .title = "one regular n-gon, planar or wavy", .params = {"n", "planar"},
     .sweep = kF5, .coords = kAllCoords, .gen = gen_f5},
    {.id = "F6", .group = Group::F, .title = "a face with h holes inside a chart", .params = {"h"}, .sweep = kF6,
     .coords = kAllCoords, .blender = Blender::NotApplicable, .blender_note = kHoles, .gen = gen_f6},
};

} // namespace

std::span<const CaseDef> cases_f()
{
  return kF;
}

} // namespace ubertopo::test::uvcases
