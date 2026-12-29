/* overlap() and filled_solid() (plan 2026-12-24-overlap).
 *
 * Known answers, each also with the two solids swapped and under a turn that doesn't round exactly:
 *  - boxes apart, flush, sunk by a known depth, one inside the other, identical; far from the origin; mirrored and
 *    scaled placements; a tolerance just over and just under the depth;
 *  - not overlapping: a cube standing on an edge, ridges that cross at one point, a box on a floor that is larger;
 *  - overlapping: the cube's edge pushed in, a tetrahedron inscribed in a box, a slab through a wall whose faces are
 *    split at the slab's height;
 *  - a pin in a turned hole, with the default tolerance and one over the facets' error;
 *  - a plate sunk 0.1 mm with an anchor under it: the ball is the anchor's;
 *  - 200 flush pairs of boxes under random turns;
 *  - shallow roofs sunk into a slab: the ball is as wide as they are deep;
 *  - bars under one large face, whose cost is bounded, and parts of 25 km, about which nothing wrong is said.
 * What is solid: a room stated empty, a room that nobody stated, an inside-out box and building, two boxes wound
 * oppositely, a sheet in a room, a partition between rooms, a room closed by one face, slabs that share faces, an open mesh, a closed part beside an open one.
 * Oracle: random unions of grid cells under one common turn overlap if and only if they share a cell.
 *
 * Usage: test_overlap [--long | --times]
 * --long runs more random cases; --times prints how long the plan's performance cases take. */

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <numbers>
#include <set>
#include <string_view>
#include <vector>

#include "support/splitmix64.h"
#include "support/topo_fixtures.h"
#include "ubertopo/topo/query/filled.h"
#include "ubertopo/topo/query/overlap.h"
#include "ubertopo/topo/regions.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::math::double3;
using litestl::test::SplitMix64;
using test::I3;

namespace {

using C = double;
using Grid = test::GridBuilder<C>;
using OS = OverlapStatus;

constexpr double kU = 1.0 / 256; /* a grid unit */

/** A complex with its cache; not moved once made. */
struct Model {
  Complex<C> k;
  TessCache<C> tess;

  explicit Model(Grid &g)
  {
    BuildReport br;
    UT_CHECK(g.b.build(k, br));
    RegionReport rr;
    UT_CHECK(build_regions(k, rr));
    tess.build(k);
  }
  FilledSolid<C> filled() const
  {
    return filled_solid<C>(k, tess);
  }
  PlacedSolid placed(const Placement &p = Placement()) const
  {
    PlacedSolid s;
    const SurfaceSet<C> set = surface_of_solid(filled().solid);
    UT_CHECK(set.ok());
    place_solid<C>(set, p, s);
    return s;
  }
};
using M = std::unique_ptr<Model>;

M made(Grid &g)
{
  return std::make_unique<Model>(g);
}
M box(const I3 &lo, const I3 &hi)
{
  Grid g;
  g.box(lo, hi);
  return made(g);
}
/* a box whose faces look inwards */
void inverted_box(Grid &g, const I3 &lo, const I3 &hi)
{
  const int64_t x0 = lo[0], y0 = lo[1], z0 = lo[2], x1 = hi[0], y1 = hi[1], z1 = hi[2];
  g.face({{{x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0}, {x0, y0, z0}}});
  g.face({{{x0, y1, z1}, {x1, y1, z1}, {x1, y0, z1}, {x0, y0, z1}}});
  g.face({{{x0, y0, z1}, {x1, y0, z1}, {x1, y0, z0}, {x0, y0, z0}}});
  g.face({{{x1, y1, z0}, {x1, y1, z1}, {x0, y1, z1}, {x0, y1, z0}}});
  g.face({{{x0, y1, z0}, {x0, y1, z1}, {x0, y0, z1}, {x0, y0, z0}}});
  g.face({{{x1, y0, z1}, {x1, y1, z1}, {x1, y1, z0}, {x1, y0, z0}}});
}

/* ---- placements ---- */

Placement times(const Placement &a, const Placement &b)
{
  Placement o;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      o.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c] + (c == 3 ? a.m[r][3] : 0);
    }
  }
  return o;
}
Placement move(double x, double y, double z)
{
  Placement p;
  p.m[0][3] = x;
  p.m[1][3] = y;
  p.m[2][3] = z;
  return p;
}
Placement scale(double x, double y, double z)
{
  Placement p;
  p.m[0][0] = x;
  p.m[1][1] = y;
  p.m[2][2] = z;
  return p;
}
/* about an axis through the origin */
Placement turn(double3 a, double angle)
{
  a = a * (1 / std::sqrt(a.dot(a)));
  const double c = std::cos(angle), s = std::sin(angle), t = 1 - c;
  Placement p;
  const double m[3][3] = {{t * a[0] * a[0] + c, t * a[0] * a[1] - s * a[2], t * a[0] * a[2] + s * a[1]},
                          {t * a[0] * a[1] + s * a[2], t * a[1] * a[1] + c, t * a[1] * a[2] - s * a[0]},
                          {t * a[0] * a[2] - s * a[1], t * a[1] * a[2] + s * a[0], t * a[2] * a[2] + c}};
  for (int r = 0; r < 3; r++) {
    for (int k = 0; k < 3; k++) {
      p.m[r][k] = m[r][k];
    }
  }
  return p;
}
Placement random_turn(SplitMix64 &r)
{
  const auto part = [&] { return double(r.range(-1000, 1000)) / 1000 + 1e-3; };
  const double3 axis(part(), part(), part());
  return turn(axis, part() * std::numbers::pi);
}

/* ---- checks ---- */

/** Both orders, plain and under a common turn and move. The diameter found must be at least @p least and, up to
 * rounding, at most @p most: the ball stops growing within 0.2 % of its place. */
void check_at(int line, const Model &a, const Placement &pa, const Model &b, const Placement &pb, OS want,
              double least = 0, double most = INFINITY, double tol = 1e-6)
{
  const Placement common[3] = {Placement(), turn(double3(1, 2, 3), 0.7),
                               times(move(10000.3, -20000.7, 3000.1), turn(double3(-2, 1, 0.5), 2.1))};
  for (const Placement &w : common) {
    const PlacedSolid sa = a.placed(times(w, pa)), sb = b.placed(times(w, pb));
    for (int swap = 0; swap < 2; swap++) {
      const PlacedSolid &x = swap ? sb : sa, &y = swap ? sa : sb;
      const Overlap o = overlap(x, y, {.tolerance = tol});
      const bool right = o.status == want && o.diameter >= least * 0.998 && o.diameter <= most + 1e-9;
      if (!right) {
        fprintf(stderr, "  line %d: status %d, not %d; diameter %.9g, not %.9g to %.9g (%u candidates, %u grown)\n", line,
                int(o.status), int(want), o.diameter, least, most, o.candidates, o.grown);
      }
      UT_CHECK(right);
      if (o.status == OS::Overlapping) {
        UT_CHECK(o.diameter > tol && x.winding(o.centre) > 0 && y.winding(o.centre) > 0);
      }
    }
  }
}

#define check(...) check_at(__LINE__, __VA_ARGS__)

void test_boxes()
{
  const M cube = box({0, 0, 0}, {64, 64, 64}); /* 0.25 wide */
  const Placement at;
  check(*cube, at, *cube, move(0.3, 0, 0), OS::NotFound, 0, 0);
  check(*cube, at, *cube, move(0.25, 0, 0), OS::NotFound, 0, 1e-6);
  check(*cube, at, *cube, move(0.25, 0.1, 0.05), OS::NotFound, 0, 1e-6);
  check(*cube, at, *cube, move(0.25, 0.25, 0.25), OS::NotFound, 0, 1e-6); /* a corner */
  for (const double d : {1e-4, 0.01, 0.1}) {
    check(*cube, at, *cube, move(0.25 - d, 0, 0), OS::Overlapping, d, d);
    check(*cube, at, *cube, move(0.25 - d, 0.07, -0.11), OS::Overlapping, d, d);
  }
  check(*cube, at, *cube, at, OS::Overlapping, 0.25, 0.25);
  check(*cube, at, *cube, times(move(0.05, 0.05, 0.05), scale(0.5, 0.5, 0.5)), OS::Overlapping, 0.125, 0.125);
  /* a mirror, and a stretch, about a cube from 0 to 0.25 */
  check(*cube, at, *cube, scale(-1, 1, 1), OS::NotFound, 0, 1e-6);
  check(*cube, at, *cube, times(move(0.02, 0, 0), scale(-1, 1, 1)), OS::Overlapping, 0.02, 0.02);
  check(*cube, at, *cube, times(move(0, 0, -0.05), scale(8, 8, 0.24)), OS::Overlapping, 0.01, 0.01);
  /* the tolerance */
  check(*cube, at, *cube, move(0.24, 0, 0), OS::Overlapping, 0.01, 0.01, 0.0095);
  check(*cube, at, *cube, move(0.24, 0, 0), OS::NotFound, 0, 0.01, 0.0105);
}

void test_edges_and_points()
{
  const M cube = box({0, 0, 0}, {64, 64, 64}), floor = box({-512, -512, -16}, {512, 512, 0});
  /* standing on its edge along y */
  const Placement on_edge = turn(double3(0, 1, 0), -std::numbers::pi / 4);
  check(*floor, Placement(), *cube, on_edge, OS::NotFound, 0, 1e-6);
  /* sunk by d: a wedge of a right angle, and a ball of diameter d * 2 / (1 + sqrt 2) */
  const double d = 0.02;
  const double ball = 2 * d / (1 + std::numbers::sqrt2);
  check(*floor, Placement(), *cube, times(move(0, 0, -d), on_edge), OS::Overlapping, ball * 0.98, ball);
  check(*floor, Placement(), *cube, move(0, 0, 0), OS::NotFound, 0, 1e-6);
  /* two roofs, one upside down, whose ridges cross at one point */
  Grid g;
  g.face({{{0, 0, 0}, {0, 64, 0}, {64, 64, 0}, {64, 0, 0}}});
  g.face({{{0, 0, 0}, {64, 0, 0}, {64, 32, 32}, {0, 32, 32}}});
  g.face({{{0, 64, 0}, {0, 32, 32}, {64, 32, 32}, {64, 64, 0}}});
  g.face({{{0, 0, 0}, {0, 32, 32}, {0, 64, 0}}});
  g.face({{{64, 0, 0}, {64, 64, 0}, {64, 32, 32}}});
  const M roof = made(g);
  Placement upside;
  /* x and y change places and z turns over: a rotation */
  upside.m[0][0] = 0, upside.m[0][1] = 1, upside.m[1][0] = 1, upside.m[1][1] = 0, upside.m[2][2] = -1;
  check(*roof, Placement(), *roof, times(move(0, 0, 0.25), upside), OS::NotFound, 0, 1e-6);
  check(*roof, Placement(), *roof, times(move(0, 0, 0.23), upside), OS::Overlapping, 0.01, 0.02);
}

void test_pushed_in()
{
  /* a tetrahedron on four corners of a box: only corners and edges meet its faces */
  Grid g;
  g.face({{{0, 0, 0}, {0, 64, 64}, {64, 64, 0}}});
  g.face({{{0, 0, 0}, {64, 64, 0}, {64, 0, 64}}});
  g.face({{{0, 0, 0}, {64, 0, 64}, {0, 64, 64}}});
  g.face({{{64, 64, 0}, {0, 64, 64}, {64, 0, 64}}});
  const M tet = made(g), cube = box({0, 0, 0}, {64, 64, 64});
  const double ball = 0.25 / std::sqrt(3.0); /* the tetrahedron's own */
  check(*tet, Placement(), *cube, Placement(), OS::Overlapping, ball * 0.98, ball);
  /* a wall in two storeys, split where the slab's top is, and at its bottom */
  Grid w;
  w.box({0, 0, 0}, {16, 256, 128});
  w.box({0, 0, 128}, {16, 256, 160});
  w.box({0, 0, 160}, {16, 256, 256});
  const M wall = made(w), slab = box({-128, 32, 128}, {128, 224, 160});
  check(*wall, Placement(), *slab, Placement(), OS::Overlapping, 0.0625, 0.0625);
}

/* an n-sided prism of radius @p r (grid units) about z, or a square plate with that hole */
M prism(int n, int64_t r, int64_t z0, int64_t z1, int64_t plate = 0)
{
  std::vector<I3> lo, hi, lo_back, hi_back;
  for (int i = 0; i < n; i++) {
    const double a = 2 * std::numbers::pi * i / n;
    const int64_t x = std::lround(double(r) * std::cos(a)), y = std::lround(double(r) * std::sin(a));
    lo.push_back({x, y, z0});
    hi.push_back({x, y, z1});
  }
  lo_back.assign(lo.rbegin(), lo.rend());
  hi_back.assign(hi.rbegin(), hi.rend());
  Grid g;
  for (int i = 0; i < n; i++) {
    const int j = (i + 1) % n;
    if (plate) {
      g.face({{lo[i], hi[i], hi[j], lo[j]}});
    }
    else {
      g.face({{lo[i], lo[j], hi[j], hi[i]}});
    }
  }
  if (!plate) {
    g.face({lo_back});
    g.face({hi});
    return made(g);
  }
  const int64_t p = plate;
  g.face({{{-p, -p, z0}, {-p, p, z0}, {p, p, z0}, {p, -p, z0}}, lo});
  g.face({{{-p, -p, z1}, {p, -p, z1}, {p, p, z1}, {-p, p, z1}}, hi_back});
  g.face({{{-p, -p, z0}, {p, -p, z0}, {p, -p, z1}, {-p, -p, z1}}});
  g.face({{{-p, p, z0}, {-p, p, z1}, {p, p, z1}, {p, p, z0}}});
  g.face({{{-p, -p, z0}, {-p, -p, z1}, {-p, p, z1}, {-p, p, z0}}});
  g.face({{{p, -p, z0}, {p, p, z0}, {p, p, z1}, {p, -p, z1}}});
  return made(g);
}

/* the pin and hole of 50 mm radius: 2^20 grid units */
constexpr int64_t kRadius = int64_t(1) << 20;
const Placement kPin = scale(0.05 / (double(kRadius) * kU), 0.05 / (double(kRadius) * kU), 0.05 / (double(kRadius) * kU));

void test_pin()
{
  const M pin = prism(64, kRadius, -kRadius, kRadius), hole = prism(64, kRadius, -kRadius / 2, kRadius / 2, 2 * kRadius);
  const Placement half = times(turn(double3(0, 0, 1), std::numbers::pi / 64), kPin);
  const double facet = 0.05 * (1 - std::cos(std::numbers::pi / 64)); /* 6e-5 */
  /* the same facets: flush all round, but for the corners' rounding to the grid */
  check(*pin, kPin, *hole, kPin, OS::NotFound, 0, 1e-6);
  check(*pin, half, *hole, kPin, OS::Overlapping, facet / 2, facet);
  check(*pin, half, *hole, kPin, OS::NotFound, 0, facet, 1.05 * facet);
}

void test_anchor()
{
  /* in units of 1/256 m times 1/64: a plate 1 m wide, 20 mm thick, and an anchor 20 mm wide, 0.2 m long */
  const Placement mm = scale(0.256, 0.256, 0.256); /* a grid unit is 1 mm */
  Grid g;
  g.box({-500, -500, 0}, {500, 500, 20});
  g.box({-10, -10, -200}, {10, 10, 0});
  const M part = made(g), floor = box({-2000, -2000, -500}, {2000, 2000, 0});
  check(*floor, mm, *part, times(move(0, 0, -1e-4), mm), OS::Overlapping, 0.0199, 0.0201);
}

void test_thin()
{
  /* a plate 1 mm thick in a box: a quarter of the tolerance under one of its faces is outside it again */
  const Placement mm = scale(0.256, 0.256, 0.256);
  const M plate = box({-100, -100, 0}, {100, 100, 1}), block = box({-200, -200, -200}, {200, 200, 200});
  check(*plate, mm, *block, mm, OS::NotFound, 0, 0.001, 0.01);
  check(*plate, mm, *block, mm, OS::Overlapping, 0.001, 0.001);
}

void test_flush()
{
  SplitMix64 r(11);
  const M cube = box({0, 0, 0}, {64, 64, 64});
  for (int i = 0; i < 200; i++) {
    const Placement w = times(move(double(r.range(-50, 50)), 0.1, 7), random_turn(r));
    const auto shift = [&] { return double(r.range(-240, 240)) / 1000; };
    const Placement on = i % 2 ? move(0.25, shift(), shift()) : move(0.25, 0, 0);
    const PlacedSolid a = cube->placed(w), b = cube->placed(times(w, on));
    const Overlap o = overlap(a, b);
    UT_CHECK(o.status == OS::NotFound && o.diameter < 1e-12);
  }
}

/* ---- what is solid ---- */

/** A roof of @p n sides, @p r wide and @p h high, pushed @p depth into a slab above it. */
void check_shallow(int n, int64_t r, int64_t h)
{
  Grid g;
  std::vector<I3> lo;
  for (int i = 0; i < n; i++) {
    const double a = 2 * std::numbers::pi * i / n + 0.1;
    lo.push_back({std::llround(double(r) * std::cos(a)), std::llround(double(r) * std::sin(a)), 0});
  }
  g.face({std::vector<I3>(lo.rbegin(), lo.rend())});
  for (int i = 0; i < n; i++) {
    g.face({{lo[i], lo[(i + 1) % n], {0, 0, h}}});
  }
  const double depth = double(h) / 2 * kU;
  const M roof = made(g), slab = box({-2 * r, -2 * r, 0}, {2 * r, 2 * r, r});
  check(*roof, Placement(), *slab, move(0, 0, depth), OS::Overlapping, 0.97 * depth, depth);
  check(*roof, Placement(), *slab, move(0, 0, depth), OS::Overlapping, 0, depth, 0.95 * depth);
}

void test_shallow()
{
  for (const int n : {4, 8, 16}) {
    for (const int64_t h : {16384, 4096, 1024}) {
      check_shallow(n, 1 << 18, h);
    }
  }
}

/* bars side by side in one complex, under one large face across them */
void test_grille()
{
  Grid g;
  const int64_t n = 300, w = 8 * n;
  for (int64_t i = 0; i < n; i++) {
    g.box({0, 8 * i, 0}, {w, 8 * i + 4, 20});
  }
  const M bars = made(g), slab = box({-100, -100, 0}, {w + 100, w + 100, 500});
  const Placement t = turn(double3(1, 2, 3), 0.1); /* tilted, so that the boxes meet when the solids only touch */
  const PlacedSolid a = bars->placed(t);
  const Overlap sunk = overlap(a, slab->placed(times(t, move(0, 0, 10 * kU))));
  UT_CHECK(sunk.status == OS::Overlapping && sunk.diameter > 3.99 * kU && sunk.work < 3000000);
  const PlacedSolid on = slab->placed(times(t, move(0, 0, 20 * kU)));
  UT_CHECK(overlap(a, on).status == OS::NotFound);
  /* too little work to look everywhere: no answer rather than a wrong one */
  const Overlap little = overlap(a, on, {.max_work = 20000});
  UT_CHECK(little.status == OS::Undecided && little.work < 100000);
}

/* parts so long that rounding can keep the ball from being certified: never a "no" */
void test_long_parts()
{
  const M cube = box({0, 0, 0}, {64, 64, 64});
  for (const double length : {1e3, 1e4, 1e5}) {
    const PlacedSolid rod = cube->placed(scale(length, 1, 1));
    for (int i = 1; i < 16; i++) {
      const Overlap o = overlap(rod, cube->placed(move(0.25 * length * i / 16.3, 0.1, 0.1)));
      UT_CHECK(length > 2e4 ? o.status != OS::NotFound : o.status == OS::Overlapping && o.diameter > 0.149);
    }
  }
}

struct Fill {
  uint32_t regions, cavities, loose;
  uint32_t panes = 0, doubtful = 0;
};
void check_fill(const Model &m, const Fill &want)
{
  const FilledSolid<C> f = m.filled();
  UT_CHECK(f.solid.regions.size() == int(want.regions));
  UT_CHECK(f.cavities == want.cavities);
  UT_CHECK(f.loose_faces == want.loose);
  UT_CHECK(f.panes == want.panes && f.doubtful == want.doubtful);
  UT_CHECK(f.solid.ok() == (want.regions > 0));
}

/** Walls 8 thick round a room that is open at the top, 64 wide. @p lid: closed by one face, at @p at, which looks up,
 * or down. */
M cup(int lid, int64_t at = 64)
{
  Grid g;
  const int64_t w = 64, a = 8, b = 56;
  g.face({{{0, 0, 0}, {0, w, 0}, {w, w, 0}, {w, 0, 0}}});
  g.face({{{0, 0, 0}, {w, 0, 0}, {w, 0, w}, {0, 0, w}}});
  g.face({{{0, w, 0}, {0, w, w}, {w, w, w}, {w, w, 0}}});
  g.face({{{0, 0, 0}, {0, 0, w}, {0, w, w}, {0, w, 0}}});
  g.face({{{w, 0, 0}, {w, w, 0}, {w, w, w}, {w, 0, w}}});
  g.face({{{0, 0, w}, {w, 0, w}, {w, w, w}, {0, w, w}}, {{a, b, w}, {b, b, w}, {b, a, w}, {a, a, w}}});
  g.face({{{a, a, a}, {b, a, a}, {b, b, a}, {a, b, a}}});
  /* the room's sides, in two parts if the lid is further down */
  const std::vector<std::array<int64_t, 2>> parts = at == w ? std::vector<std::array<int64_t, 2>>{{a, w}}
                                                            : std::vector<std::array<int64_t, 2>>{{a, at}, {at, w}};
  for (const auto &[z0, z1] : parts) {
    g.face({{{a, a, z1}, {b, a, z1}, {b, a, z0}, {a, a, z0}}});
    g.face({{{b, b, z0}, {b, b, z1}, {a, b, z1}, {a, b, z0}}});
    g.face({{{a, b, z0}, {a, b, z1}, {a, a, z1}, {a, a, z0}}});
    g.face({{{b, a, z1}, {b, b, z1}, {b, b, z0}, {b, a, z0}}});
  }
  if (lid > 0) {
    g.face({{{a, a, at}, {b, a, at}, {b, b, at}, {a, b, at}}});
  }
  if (lid < 0) {
    g.face({{{a, b, at}, {b, b, at}, {b, a, at}, {a, a, at}}});
  }
  return made(g);
}

/** @p n slabs on each other that share the faces between them, all of which look up, or all down. */
M layers(int n, bool up)
{
  Grid g;
  const int64_t w = 256, h = 8;
  g.face({{{0, 0, 0}, {0, w, 0}, {w, w, 0}, {w, 0, 0}}});
  g.face({{{0, 0, n * h}, {w, 0, n * h}, {w, w, n * h}, {0, w, n * h}}});
  for (int i = 0; i < n; i++) {
    const int64_t a = i * h, b = a + h;
    g.face({{{0, 0, a}, {w, 0, a}, {w, 0, b}, {0, 0, b}}});
    g.face({{{0, w, a}, {0, w, b}, {w, w, b}, {w, w, a}}});
    g.face({{{0, 0, a}, {0, 0, b}, {0, w, b}, {0, w, a}}});
    g.face({{{w, 0, a}, {w, w, a}, {w, w, b}, {w, 0, b}}});
    if (i > 0 && up) {
      g.face({{{0, 0, a}, {w, 0, a}, {w, w, a}, {0, w, a}}});
    }
    if (i > 0 && !up) {
      g.face({{{0, w, a}, {w, w, a}, {w, 0, a}, {0, 0, a}}});
    }
  }
  return made(g);
}

void test_panes()
{
  const M small = box({0, 0, 0}, {8, 8, 8});
  const Placement in_room = move(28 * kU, 28 * kU, 20 * kU);
  check_fill(*cup(0), {1, 0, 0});
  for (const int lid : {1, -1}) {
    for (const int64_t at : {64, 60, 56}) {
      const M m = cup(lid, at);
      check_fill(*m, {1, 1, 0, 1});
      check(*m, Placement(), *small, in_room, OS::NotFound, 0, 0);
      check(*m, Placement(), *small, move(2 * kU, 28 * kU, 20 * kU), OS::Overlapping, 6 * kU, 6 * kU);
    }
  }
  /* the layers stay solid, and those between two others are said to be uncertain */
  for (int n = 2; n < 7; n++) {
    for (const bool up : {false, true}) {
      const M m = layers(n, up);
      check_fill(*m, {uint32_t(n), 0, 0, 0, m->filled().doubtful});
    }
  }
}

void test_filled()
{
  const M small = box({0, 0, 0}, {8, 8, 8});
  const Placement in_room = move(28 * kU, 28 * kU, 28 * kU);
  const auto building = [](Grid &g) {
    g.box({0, 0, 0}, {128, 64, 64});
    inverted_box(g, {8, 8, 8}, {120, 56, 56});
  };
  {
    Grid g;
    building(g);
    const M m = made(g);
    check_fill(*m, {1, 1, 0});
    check(*m, Placement(), *small, in_room, OS::NotFound, 0, 0);
    check(*m, Placement(), *small, move(4 * kU, 28 * kU, 28 * kU), OS::Overlapping, 4 * kU, 4 * kU);
    /* stated: solid all through, or only the walls */
    for (uint32_t r = 1; r < m->k.regions.capacity(); r++) {
      UT_CHECK(!m->k.regions.live(r) || set_occupancy(m->k, RegionRef(r), Occupancy::Solid));
    }
    check_fill(*m, {2, 0, 0});
    check(*m, Placement(), *small, in_room, OS::Overlapping, 8 * kU, 8 * kU);
  }
  {
    /* a room whose box looks outwards is a solid in a solid, until it is stated empty */
    Grid g;
    g.box({0, 0, 0}, {128, 64, 64});
    g.box({8, 8, 8}, {120, 56, 56});
    const M m = made(g);
    check_fill(*m, {2, 0, 0});
    for (uint32_t r = 1; r < m->k.regions.capacity(); r++) {
      bool outer = false;
      for (uint32_t f = 0; f < m->k.faces.capacity(); f++) {
        const uint32_t a = m->k.region(FaceRef(f), 0).i, b = m->k.region(FaceRef(f), 1).i;
        outer = outer || (a == 0 && b == r) || (b == 0 && a == r);
      }
      UT_CHECK(outer || set_occupancy(m->k, RegionRef(r), Occupancy::Empty));
    }
    check_fill(*m, {1, 0, 0});
    check(*m, Placement(), *small, in_room, OS::NotFound, 0, 0);
  }
  {
    Grid g; /* inside out, whole */
    inverted_box(g, {0, 0, 0}, {128, 64, 64});
    g.box({8, 8, 8}, {120, 56, 56});
    const M m = made(g);
    check_fill(*m, {1, 1, 0});
    check(*m, Placement(), *small, in_room, OS::NotFound, 0, 0);
  }
  {
    Grid g; /* two boxes, one inside out */
    g.box({0, 0, 0}, {32, 32, 32});
    inverted_box(g, {64, 0, 0}, {96, 32, 32});
    const M m = made(g);
    check_fill(*m, {2, 0, 0});
    check(*m, Placement(), *small, move(70 * kU, 8 * kU, 8 * kU), OS::Overlapping, 8 * kU, 8 * kU);
    check(*m, Placement(), *small, move(8 * kU, 8 * kU, 8 * kU), OS::Overlapping, 8 * kU, 8 * kU);
  }
  {
    Grid g; /* a sheet in the room */
    building(g);
    g.face({{{20, 20, 20}, {40, 20, 20}, {40, 40, 20}, {20, 40, 20}}});
    const M m = made(g);
    check_fill(*m, {1, 1, 1});
    check(*m, Placement(), *small, in_room, OS::NotFound, 0, 0);
  }
  for (const bool solid : {false, true}) {
    /* five faces of an inner box outvote the sixth, which is turned round */
    Grid g;
    g.box({0, 0, 0}, {128, 64, 64});
    const auto inner = [&](std::vector<I3> loop, bool turned) {
      if (solid == turned) { /* a room's faces look inwards */
        std::reverse(loop.begin(), loop.end());
      }
      g.face({loop});
    };
    /* wound to look outwards */
    inner({{120, 8, 8}, {120, 56, 8}, {120, 56, 56}, {120, 8, 56}}, false);
    inner({{8, 8, 56}, {8, 56, 56}, {8, 56, 8}, {8, 8, 8}}, true);
    inner({{8, 8, 8}, {8, 56, 8}, {120, 56, 8}, {120, 8, 8}}, false);
    inner({{8, 8, 56}, {120, 8, 56}, {120, 56, 56}, {8, 56, 56}}, false);
    inner({{8, 8, 8}, {120, 8, 8}, {120, 8, 56}, {8, 8, 56}}, false);
    inner({{8, 56, 56}, {120, 56, 56}, {120, 56, 8}, {8, 56, 8}}, false);
    check_fill(*made(g), solid ? Fill{2, 0, 0} : Fill{1, 1, 0});
  }
  for (const bool other_way : {false, true}) {
    Grid g; /* a partition of one face, at x = 64, between two rooms */
    g.box({0, 0, 0}, {128, 64, 64});
    const auto room = [&](int64_t x0, int64_t x1, int64_t part) {
      const int64_t a = 8, b = 56;
      g.face({{{x1, a, a}, {x1, b, a}, {x0, b, a}, {x0, a, a}}});
      g.face({{{x0, b, b}, {x1, b, b}, {x1, a, b}, {x0, a, b}}});
      g.face({{{x0, a, b}, {x1, a, b}, {x1, a, a}, {x0, a, a}}});
      g.face({{{x1, b, a}, {x1, b, b}, {x0, b, b}, {x0, b, a}}});
      const int64_t end = part == x1 ? x0 : x1;
      if (end == x0) {
        g.face({{{x0, b, a}, {x0, b, b}, {x0, a, b}, {x0, a, a}}});
      }
      else {
        g.face({{{x1, a, b}, {x1, b, b}, {x1, b, a}, {x1, a, a}}});
      }
    };
    room(8, 64, 64);
    room(64, 120, 64);
    if (other_way) {
      g.face({{{64, 8, 8}, {64, 56, 8}, {64, 56, 56}, {64, 8, 56}}});
    }
    else {
      g.face({{{64, 8, 56}, {64, 56, 56}, {64, 56, 8}, {64, 8, 8}}});
    }
    const M m = made(g);
    check_fill(*m, {1, 2, 0});
    check(*m, Placement(), *small, in_room, OS::NotFound, 0, 0);
    check(*m, Placement(), *small, move(80 * kU, 28 * kU, 28 * kU), OS::NotFound, 0, 0);
  }
  {
    Grid g; /* open: a box without its top */
    g.face({{{0, 0, 0}, {0, 64, 0}, {64, 64, 0}, {64, 0, 0}}});
    g.face({{{0, 0, 0}, {64, 0, 0}, {64, 0, 64}, {0, 0, 64}}});
    const M open = made(g);
    check_fill(*open, {0, 0, 2});
    g.box({128, 0, 0}, {160, 32, 32});
    Grid h; /* a closed part beside it */
    h.face({{{0, 0, 0}, {0, 64, 0}, {64, 64, 0}, {64, 0, 0}}});
    h.box({128, 0, 0}, {160, 32, 32});
    check_fill(*made(h), {1, 0, 1});
  }
}

/* ---- the oracle ---- */

using Cells = std::set<std::array<int, 3>>;

Cells random_cells(SplitMix64 &r)
{
  Cells c;
  const int boxes = int(r.range(1, 4));
  for (int i = 0; i < boxes; i++) {
    int lo[3], hi[3];
    for (int k = 0; k < 3; k++) {
      lo[k] = int(r.below(4));
      hi[k] = lo[k] + int(r.range(1, 3));
    }
    for (int x = lo[0]; x < hi[0]; x++) {
      for (int y = lo[1]; y < hi[1]; y++) {
        for (int z = lo[2]; z < hi[2]; z++) {
          c.insert({x, y, z});
        }
      }
    }
  }
  return c;
}
/* where the cells' planes are on each axis, for cells -1 .. 7 + 1 */
using Planes = std::array<std::array<int64_t, 10>, 3>;
Planes even_planes()
{
  Planes p;
  for (auto &axis : p) {
    for (int i = 0; i < 10; i++) {
      axis[i] = 16 * i;
    }
  }
  return p;
}
/* the boundary of the cells, one face a cell side */
M of_cells(const Cells &c, const Planes &at = even_planes())
{
  Grid g;
  for (const auto &x : c) {
    for (int k = 0; k < 3; k++) {
      for (int up = 0; up < 2; up++) {
        std::array<int, 3> next = x;
        next[k] += up ? 1 : -1;
        if (c.count(next)) {
          continue;
        }
        const int a = (k + 1) % 3, b = (k + 2) % 3;
        std::vector<I3> loop;
        for (int i = 0; i < 4; i++) {
          const int j = up ? i : 3 - i;
          int i3[3] = {x[0], x[1], x[2]};
          i3[k] += up;
          i3[a] += j == 1 || j == 2;
          i3[b] += j >= 2;
          loop.push_back({at[0][i3[0]], at[1][i3[1]], at[2][i3[2]]});
        }
        g.face({loop});
      }
    }
  }
  return made(g);
}

void test_oracle(int cases)
{
  SplitMix64 r(5);
  const double cell = 16 * kU;
  int yes = 0, no = 0, thin = 0;
  for (int i = 0; i < cases; i++) {
    const Cells a = random_cells(r), b = random_cells(r);
    const int o[3] = {int(r.range(-4, 4)), int(r.range(-4, 4)), int(r.range(-4, 4))};
    bool share = false;
    for (const auto &x : b) {
      share = share || a.count({x[0] + o[0], x[1] + o[1], x[2] + o[2]});
    }
    const Placement w = times(move(3.3, -8.1, 100), random_turn(r));
    const M ma = of_cells(a), mb = of_cells(b);
    const Overlap x = overlap(ma->placed(w), mb->placed(times(w, move(o[0] * cell, o[1] * cell, o[2] * cell))));
    UT_CHECK(x.status == (share ? OS::Overlapping : OS::NotFound));
    if (share) {
      yes++;
      thin += x.diameter < cell * 0.999;
    }
    else {
      no++;
    }
  }
  printf("  oracle: %d overlap, %d don't, %d of the first with a ball under a cell\n", yes, no, thin);
  UT_CHECK(yes > cases / 10 && no > cases / 10);
  UT_CHECK(thin == 0);
}

/* cells of uneven widths, and a tolerance just under the thickest box of shared cells: a "no" is wrong */
void test_thickest(int cases)
{
  SplitMix64 r(9);
  int asked = 0, wrong = 0;
  for (int i = 0; i < cases; i++) {
    const Cells a = random_cells(r), b = random_cells(r);
    Planes at;
    for (auto &axis : at) {
      axis[0] = 0;
      for (int k = 1; k < 10; k++) {
        const int64_t wide = r.range(1, 3);
        axis[k] = axis[k - 1] + (wide == 1 ? r.range(1, 4) : wide * r.range(4, 24));
      }
    }
    const auto shared = [&](int x, int y, int z) { return a.count({x, y, z}) && b.count({x, y, z}); };
    int64_t best = 0;
    for (const auto &lo : a) {
      for (int x = lo[0] + 1; x <= 7; x++) {
        for (int y = lo[1] + 1; y <= 7; y++) {
          for (int z = lo[2] + 1; z <= 7; z++) {
            const int64_t w = std::min({at[0][x] - at[0][lo[0]], at[1][y] - at[1][lo[1]], at[2][z] - at[2][lo[2]]});
            bool all = w > best;
            for (int p = lo[0]; p < x && all; p++) {
              for (int q = lo[1]; q < y && all; q++) {
                for (int s = lo[2]; s < z && all; s++) {
                  all = shared(p, q, s);
                }
              }
            }
            best = all ? w : best;
          }
        }
      }
    }
    if (best == 0) {
      continue;
    }
    asked++;
    const Placement w = random_turn(r);
    const Overlap x = overlap(of_cells(a, at)->placed(w), of_cells(b, at)->placed(w), {.tolerance = 0.97 * double(best) * kU});
    wrong += x.status != OS::Overlapping;
  }
  printf("  thickest: %d of %d not found\n", wrong, asked);
  UT_CHECK(asked > cases / 3 && wrong == 0);
}

/* ---- times ---- */

template <typename Fn> void timed(const char *what, Fn &&fn)
{
  const auto t = std::chrono::steady_clock::now();
  fn();
  const std::chrono::duration<double, std::milli> d = std::chrono::steady_clock::now() - t;
  printf("  %-58s %9.2f ms\n", what, d.count());
}

void show_times()
{
  const int big = 2500; /* 4(n - 1) triangles */
  const M huge = prism(big, kRadius, -kRadius, kRadius), part = prism(501, kRadius, -kRadius, kRadius);
  const M pin = prism(64, kRadius, -kRadius, kRadius), hole = prism(64, kRadius, -kRadius / 2, kRadius / 2, 2 * kRadius);
  {
    const PlacedSolid a = part->placed(kPin), b = part->placed(times(move(0, 0, 0.1), kPin));
    timed("2000 triangles on 2000, flush", [&] { UT_CHECK(overlap(a, b).status == OS::NotFound); });
  }
  {
    const PlacedSolid a = huge->placed(kPin), b = huge->placed(times(scale(0.5, 0.5, 0.5), kPin));
    timed("10^4 triangles inside 10^4", [&] { UT_CHECK(overlap(a, b).status == OS::Overlapping); });
  }
  {
    const PlacedSolid a = pin->placed(times(turn(double3(0, 0, 1), std::numbers::pi / 64), kPin)), b = hole->placed(kPin);
    const double facet = 0.05 * (1 - std::cos(std::numbers::pi / 64));
    Overlap o;
    timed("pin in a turned hole, tolerance over the facets", [&] { o = overlap(a, b, {.tolerance = 1.05 * facet}); });
    printf("    %u candidates, %u grown\n", o.candidates, o.grown);
    UT_CHECK(o.status == OS::NotFound);
  }
  {
    Grid g; /* 20 x 20 rooms: 2 (400 * 6) triangles and more */
    g.box({0, 0, 0}, {20 * 640, 20 * 640, 640});
    for (int x = 0; x < 20; x++) {
      for (int y = 0; y < 20; y++) {
        inverted_box(g, {x * 640 + 32, y * 640 + 32, 32}, {x * 640 + 608, y * 640 + 608, 608});
      }
    }
    const M shell = made(g);
    const PlacedSolid s = shell->placed();
    std::vector<PlacedSolid> parts;
    for (int i = 0; i < 685; i++) {
      parts.push_back(part->placed(times(move((i % 20 + 0.5) * 2.5, (i / 20 % 20 + 0.5) * 2.5, 1.2), kPin)));
    }
    printf("    a shell of %d triangles\n", int(s.tris.size()));
    timed("685 parts of 2000 triangles in the rooms of a shell", [&] {
      for (const PlacedSolid &p : parts) {
        UT_CHECK(overlap(p, s).status == OS::NotFound);
      }
    });
  }
}

} // namespace

int main(int argc, char **argv)
{
  if (argc > 1 && std::string_view(argv[1]) == "--times") {
    show_times();
    return ut_test_end();
  }
  if (argc == 3 && std::string_view(argv[1]) == "--random") {
    test_oracle(atoi(argv[2]));
    test_thickest(atoi(argv[2]));
    return ut_test_end();
  }
  const bool heavy = argc > 1 && std::string_view(argv[1]) == "--long";
  test_boxes();
  test_edges_and_points();
  test_pushed_in();
  test_pin();
  test_anchor();
  test_thin();
  test_flush();
  test_shallow();
  test_grille();
  test_long_parts();
  test_filled();
  test_panes();
  test_oracle(heavy ? 3000 : 80);
  test_thickest(heavy ? 3000 : 80);
  return ut_test_end();
}
