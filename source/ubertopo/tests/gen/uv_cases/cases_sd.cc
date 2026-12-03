/* Cases S (shapes that flatten without distortion) and D (shapes with
 * unavoidable distortion), plan 2026-12-02-uv-generation §7.2. */

#include <cmath>

#include "litestl/math/detmath.h"
#include "shapes.h"

namespace ubertopo::test::uvcases {

namespace {

namespace detmath = litestl::math::detmath;
using uv::ChartClass;

/* ---- S1: a planar grid, regular or randomly triangulated (seeded) ---- */
void gen_s1(const Point &pt, uint64_t seed, CaseOut &o)
{
  const uint32_t n = uint32_t(pt.v[0]);
  const bool random = pt.v[1] != 0;
  SplitMix64 rng(seed);
  grid(
      o.mesh, n, n, [](uint32_t x, uint32_t y) { return double3(x, y, 0.0); }, random ? Tri::Random : Tri::Quads,
      &rng);
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- S2: a cylinder strip cut along a ruling ----
 * nu segments, 4 rings over height 2. Each quad is a translate of its
 * bottom edge, so it is exactly planar in every type. */
void gen_s2(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t nu = uint32_t(pt.v[0]);
  const double2 prof[] = {{1, 0}, {1, 0.5}, {1, 1}, {1, 1.5}, {1, 2}};
  const RevIdx r = revolve(o.mesh, prof, nu);
  UvTestLayout &l = o.mesh.layout("main");
  meridian_seam(r, l, 0, r.rings() - 1);
  expect_one_chart(o, disk(0));
}

/* ---- S3: a cone with a seam to its apex (0), and a frustum (1) cut
 * along a ruling ---- */
void gen_s3(const Point &pt, uint64_t, CaseOut &o)
{
  const bool apex = pt.v[0] == 0;
  const double2 cone[] = {{1, 0}, {0.75, 0.5}, {0.5, 1}, {0.25, 1.5}, {0, 2}};
  const double2 frustum[] = {{1, 0}, {0.75, 0.5}, {0.5, 1}};
  const RevIdx r = apex ? revolve(o.mesh, cone, 16) : revolve(o.mesh, frustum, 16);
  UvTestLayout &l = o.mesh.layout("main");
  meridian_seam(r, l, 0, r.rings() - 1);
  expect_one_chart(o, disk(0));
}

/* ---- S4: folded paper ----
 * kind 0: an accordion of n folds, rows of rectangles (each exactly
 *         planar: a translate of an edge along y);
 * kind 1: an n x n triangulated sheet folded 90 degrees along its diagonal
 *         x = y (the triangles beyond it turn up about the fold line). */
void gen_s4(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]), n = uint32_t(pt.v[1]);
  if (kind == 0) {
    grid(o.mesh, n, 2, [](uint32_t x, uint32_t y) { return double3(0.5 * x, y, (x & 1) ? 0.25 : 0.0); });
  }
  else {
    const double half_root2 = std::sqrt(0.5); /* IEEE sqrt: correctly rounded */
    grid(
        o.mesh, n, n,
        [&](uint32_t x, uint32_t y) {
          if (y <= x) {
            return double3(x, y, 0.0);
          }
          const double foot = 0.5 * (double(x) + double(y));
          return double3(foot, foot, half_root2 * (double(y) - double(x)));
        },
        Tri::Diag);
  }
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- S5: a planar chart with k pins on its isometric layout ----
 * A 4 x 4 grid; every corner's UV is the grid point turned by the 3-4-5
 * rotation and moved, and k vertices are pinned. */
void gen_s5(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t k = uint32_t(pt.v[0]);
  UvTestMesh &m = o.mesh;
  const GridIdx g = flat_grid(m, 4, 4);
  m.layout("main");
  set_uvs(m, 0, [](const double3 &p) {
    return float2(float(0.5 + (0.8 * p[0] - 0.6 * p[1]) / 8.0), float(0.25 + (0.6 * p[0] + 0.8 * p[1]) / 8.0));
  });
  const uint32_t pins[5][2] = {{0, 0}, {4, 4}, {4, 0}, {0, 4}, {2, 2}};
  for (uint32_t i = 0; i < k; i++) {
    pin_vertex(m, 0, g.v(pins[i][0], pins[i][1]));
  }
  ChartTopo t = disk(0);
  t.pins_hard = int32_t(k);
  t.pins_soft = 0;
  t.pins_ignored = 0;
  expect_one_chart(o, t);
}

/* ---- D1: a hemisphere (lat-long, open at the equator) ---- */
void gen_d1(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t nv = uint32_t(pt.v[0]);
  util::Vector<double2> prof;
  for (uint32_t j = 0; j <= nv; j++) {
    double s, c;
    turn(int64_t(nv) - j, 4 * nv, s, c); /* polar angle (pi / 2)(nv - j) / nv, bottom up */
    prof.append(double2(j == nv ? 0.0 : s, c));
  }
  revolve(o.mesh, std::span<const double2>(prof.data(), prof.size()), 4 * nv);
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- D2: a sphere with a small hole of radius r at its south pole ----
 * Rings at polar distance d from the south pole: the hole's rim at
 * asin(r), then rings at twice the distance until they reach the regular
 * lat-long rings (16 bands), which run to the north pole. */
void gen_d2(const Point &pt, uint64_t, CaseOut &o)
{
  const double r = pt.v[0];
  const uint32_t nv = 16, nu = 32;
  const double kPi = 3.14159265358979323846;
  const double step = kPi / nv;
  util::Vector<double2> prof;
  for (double d = detmath::asin(r); d < step / 1.5; d *= 2.0) {
    double s, c;
    detmath::sincos(d, &s, &c);
    prof.append(double2(s, -c));
  }
  for (uint32_t j = 1; j <= nv; j++) {
    double s, c;
    turn(j, 2 * nv, s, c);
    prof.append(double2(j == nv ? 0.0 : s, -c));
  }
  revolve(o.mesh, std::span<const double2>(prof.data(), prof.size()), nu);
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
  /* below r = 1e-2 the rim's chord (2 pi r / 32) is under 2 lattice quanta,
   * and a float rounds the rim's z, 1 - r^2 / 2, toward -1 */
  only_if(o, r < 1e-2, kDouble);
}

/* ---- D3: saddle (0) and monkey saddle (1) height fields ----
 * On [-1, 1]^2 with n x n cells, triangulated; z = (x^2 - y^2) / 2 or
 * (x^3 - 3 x y^2) / 2, exact in double for these dyadic x and y. */
void gen_d3(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]), n = uint32_t(pt.v[1]);
  grid(
      o.mesh, n, n,
      [&](uint32_t i, uint32_t j) {
        const double x = -1.0 + 2.0 * i / n, y = -1.0 + 2.0 * j / n;
        const double z = kind == 0 ? 0.5 * (x * x - y * y) : 0.5 * (x * x * x - 3.0 * x * y * y);
        return double3(x, y, z);
      },
      Tri::Alt);
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- D4: a spike: the middle vertex of a flat 8 x 8 grid raised to H ---- */
void gen_d4(const Point &pt, uint64_t, CaseOut &o)
{
  const double H = pt.v[0];
  grid(
      o.mesh, 8, 8, [&](uint32_t x, uint32_t y) { return double3(x, y, x == 4 && y == 4 ? H : 0.0); }, Tri::Alt);
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- D5: a long planar spiral strip (0) or helix strip (1) ----
 * 16 quads a turn. The spiral's inner edge is at radius 1 + s after s
 * turns and the strip is 1/2 wide, so turns don't overlap; the helix is
 * between radii 1 and 3/2, rising 1/2 a turn. */
void gen_d5(const Point &pt, uint64_t, CaseOut &o)
{
  const uint32_t kind = uint32_t(pt.v[0]), turns = uint32_t(pt.v[1]);
  const uint32_t per = 16, n = turns * per;
  grid(o.mesh, n, 1, [&](uint32_t i, uint32_t y) {
    double s, c;
    turn(i, per, s, c);
    const double t = double(i) / per; /* turns so far */
    if (kind == 0) {
      const double r = 1.0 + t + 0.5 * y;
      return double3(r * c, r * s, 0.0);
    }
    const double r = 1.0 + 0.5 * y;
    return double3(r * c, r * s, 0.5 * t);
  });
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

/* ---- D6: a cusp: z = h sqrt(rho) about the origin ----
 * Rings at rho = 2^-k for k from 8 to 0 around a pole, 16 segments. */
void gen_d6(const Point &pt, uint64_t, CaseOut &o)
{
  const double h = pt.v[0];
  util::Vector<double2> prof;
  prof.append(double2(0.0, 0.0));
  for (int k = 8; k >= 0; k--) {
    const double rho = std::ldexp(1.0, -k);
    prof.append(double2(rho, h * std::sqrt(rho)));
  }
  revolve(o.mesh, std::span<const double2>(prof.data(), prof.size()), 16);
  o.mesh.layout("main");
  expect_one_chart(o, disk(0));
}

const Point kS1[] = {{{4, 0}}, {{16, 0}}, {{4, 1}}, {{16, 1}}};
const Point kS2[] = {{{8}}, {{32}}};
const Point kKind2[] = {{{0}}, {{1}}};
const Point kS4[] = {{{0, 4}}, {{0, 32}}, {{1, 4}}, {{1, 8}}};
const Point kS5[] = {{{2}}, {{3}}, {{5}}};
const Point kD1[] = {{{4}}, {{16}}};
const Point kD2[] = {{{1e-1}}, {{1e-2}}, {{1e-3}}, {{1e-4}}};
const Point kD3[] = {{{0, 8}}, {{0, 32}}, {{1, 8}}, {{1, 32}}};
const Point kD4[] = {{{1}}, {{8}}, {{64}}, {{512}}};
const Point kD5[] = {{{0, 10}}, {{0, 100}}, {{0, 1000}, true}, {{1, 10}}, {{1, 100}}, {{1, 1000}, true}};
const Point kD6[] = {{{1}}, {{4}}};

const CaseDef kS[] = {
    {.id = "S1", .group = Group::S, .title = "planar n x n grid, quads (0) or random diagonals (1)",
     .params = {"n", "random"}, .sweep = kS1, .coords = kAllCoords, .seeded = true, .gen = gen_s1},
    {.id = "S2", .group = Group::S, .title = "cylinder strip of nu segments cut along a ruling", .params = {"nu"},
     .sweep = kS2, .coords = kAllCoords, .gen = gen_s2},
    {.id = "S3", .group = Group::S, .title = "cone with a seam to its apex (0); frustum cut along a ruling (1)",
     .params = {"kind"}, .sweep = kKind2, .coords = kAllCoords, .gen = gen_s3},
    {.id = "S4", .group = Group::S, .title = "folded paper: accordion of n folds (0), n x n sheet folded on x = y (1)",
     .params = {"kind", "n"}, .sweep = kS4, .coords = kAllCoords, .gen = gen_s4},
    {.id = "S5", .group = Group::S, .title = "planar chart with k pins on its isometric layout", .params = {"k"},
     .sweep = kS5, .coords = kAllCoords, .gen = gen_s5},
};

const CaseDef kD[] = {
    {.id = "D1", .group = Group::D, .title = "hemisphere (lat-long, nv bands)", .params = {"nv"}, .sweep = kD1,
     .coords = kAllCoords, .gen = gen_d1},
    {.id = "D2", .group = Group::D, .title = "sphere with a hole of radius r", .params = {"r"}, .sweep = kD2,
     .coords = kAllCoords, .gen = gen_d2},
    {.id = "D3", .group = Group::D, .title = "saddle (0) and monkey saddle (1) on n x n cells",
     .params = {"kind", "n"}, .sweep = kD3, .coords = kAllCoords, .gen = gen_d3},
    {.id = "D4", .group = Group::D, .title = "spike of height H in a flat 8 x 8 grid", .params = {"H"},
     .sweep = kD4, .coords = kAllCoords, .gen = gen_d4},
    {.id = "D5", .group = Group::D, .title = "planar spiral strip (0) and helix strip (1) of n turns",
     .params = {"kind", "turns"}, .sweep = kD5, .coords = kAllCoords, .gen = gen_d5},
    {.id = "D6", .group = Group::D, .title = "cusp z = h sqrt(rho), rings down to rho = 2^-8", .params = {"h"},
     .sweep = kD6, .coords = kAllCoords, .gen = gen_d6},
};

} // namespace

std::span<const CaseDef> cases_s()
{
  return kS;
}
std::span<const CaseDef> cases_d()
{
  return kD;
}

} // namespace ubertopo::test::uvcases
