/* clearance() (plan 2026-12-22-clearance-overlap-thickness, stage 1).
 *
 * Analytic cases (the distance must lie in [low, high], which must be
 * narrow where nothing makes it wide):
 *  - boxes at known gaps along each axis and diagonally, shown by
 *    translations, an exact quarter turn, a 30 degree turn and a mirror;
 *  - a box strictly inside another (Inside), also under max_distance and a
 *    threshold; a sheet inside a solid (Inside); a box in a room, from inside
 *    (Apart); the same seen as a surface (no containment: Apart);
 *  - two regions of one complex sharing a face (Meeting, at once), and the
 *    same block under two placements (no shortcut: Apart);
 *  - a solid of two regions with a partition, and a box inside it near the
 *    partition (Inside; the distance is to the outer faces);
 *  - a terrain-like sheet against a box; Lattice against double;
 *  - max_distance (Beyond), threshold (Under, NotUnder, Straddles), and gaps
 *    from .e.tol (in the interval; gap_known);
 *  - flush boxes under one rotation that doesn't round exactly (Contact or
 *    Meeting, never Apart), and flush boxes 2^-50 apart after placement
 *    (Contact);
 *  - a sliver whose placement makes it degenerate, pierced by a box
 *    (Meeting), plain and mirrored;
 *  - a solid placed by a mirror around a sheet of many faces (Inside: kept
 *    only if the mirror is rewound); the same under a shear.
 * Brute force: random prisms under random turns, against every triangle
 * pair placed in the common frame.
 *
 * Usage: test_clearance [--long] (more brute-force cases) */

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <tuple>
#include <vector>

#include "support/locate_oracle.h"
#include "support/prisms.h"
#include "support/road_sheet.h"
#include "support/tri_oracle.h"
#include "support/splitmix64.h"
#include "support/topo_fixtures.h"
#include "ubertopo/geom/tri_distance.h"
#include "ubertopo/geom/tri_meet.h"
#include "ubertopo/topo/query/clearance.h"
#include "ubertopo/topo/query/placed.h"
#include "ubertopo/topo/regions.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::math::double3;
using litestl::test::SplitMix64;
using test::I3;

namespace {

constexpr double kU = 1.0 / 256; /* a grid unit of the double fixtures */

/** A complex with its cache and tree; not moved once made. */
template <geom::CoordType C> struct Model {
  Complex<C> k;
  TessCache<C> tess;
  FaceBvh<C> bvh;

  explicit Model(test::GridBuilder<C> &g, bool regions = true)
  {
    BuildReport br;
    UT_CHECK(g.b.build(k, br));
    if (regions) {
      RegionReport rr;
      UT_CHECK(build_regions(k, rr));
    }
    tess.build(k);
    bvh.build(k, tess);
  }
  /** The region holding grid point @p p. */
  uint32_t region_at(const I3 &p) const
  {
    test::Oracle<C> o(k);
    return o.region(test::pt<C>(p));
  }
  SurfaceSet<C> solid(std::initializer_list<I3> points) const
  {
    std::vector<uint32_t> rs;
    for (const I3 &p : points) {
      rs.push_back(region_at(p));
    }
    return surface_of_solid(solid_of_regions<C>(k, tess, std::span<const uint32_t>(rs.data(), rs.size())));
  }
  SurfaceSet<C> surface() const
  {
    return surface_of_complex<C>(k, tess);
  }
};

template <geom::CoordType C> std::unique_ptr<Model<C>> box(const I3 &lo, const I3 &hi)
{
  test::GridBuilder<C> g;
  g.box(lo, hi);
  return std::make_unique<Model<C>>(g);
}

Placement translate(double x, double y, double z)
{
  Placement p;
  p.m[0][3] = x;
  p.m[1][3] = y;
  p.m[2][3] = z;
  return p;
}
/* about the z axis through (cx, cy) */
Placement turn_z(double c, double s, double cx, double cy)
{
  Placement p;
  p.m[0][0] = c, p.m[0][1] = -s, p.m[1][0] = s, p.m[1][1] = c;
  p.m[0][3] = cx - (c * cx - s * cy);
  p.m[1][3] = cy - (s * cx + c * cy);
  return p;
}
Placement then(const Placement &second, const Placement &first)
{
  Placement o;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      double v = c == 3 ? second.m[r][3] : 0;
      for (int k = 0; k < 3; k++) {
        v += second.m[r][k] * first.m[k][c];
      }
      o.m[r][c] = v;
    }
  }
  return o;
}

template <geom::CoordType CA, geom::CoordType CB>
Clearance run(const SurfaceSet<CA> &a, const Placement &pa, const SurfaceSet<CB> &b, const Placement &pb,
              const ClearanceOptions &o = {})
{
  UT_CHECK(a.ok() && b.ok());
  return clearance<CA, CB>(a, pa, b, pb, o);
}

void expect(const Clearance &r, ClearanceStatus st, double d, double width, const char *what)
{
  const bool ok = r.status == st && r.low <= d && d <= r.high && r.high - r.low <= width;
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "  %s: %s [%.17g, %.17g] want %s %.17g (width %.3g)\n", what, clearance_status_name(r.status),
            r.low, r.high, clearance_status_name(st), d, width);
  }
}

constexpr double kNarrow = 1e-12;

void gaps_between_boxes()
{
  const auto a = box<double>({0, 0, 0}, {4, 4, 4});
  const auto b = box<double>({0, 0, 0}, {4, 4, 4});
  const SurfaceSet<double> sa = a->solid({{2, 2, 2}}), sb = b->solid({{2, 2, 2}});
  const SurfaceSet<double> fa = a->surface(), fb = b->surface();
  for (int g = 1; g <= 5; g += 2) {
    const double gap = g * kU;
    for (int axis = 0; axis < 3; axis++) {
      double t[3] = {0, 0, 0};
      t[axis] = 4 * kU + gap;
      const Placement pb = translate(t[0], t[1], t[2]);
      expect(run(sa, Placement(), sb, pb), ClearanceStatus::Apart, gap, kNarrow, "axis");
      expect(run(fb, pb, fa, Placement()), ClearanceStatus::Apart, gap, kNarrow, "axis, surfaces");
    }
    const Placement diag = translate(4 * kU + gap, 4 * kU + 2 * gap, 4 * kU + 2 * gap);
    expect(run(sa, Placement(), sb, diag), ClearanceStatus::Apart, 3 * gap, kNarrow, "diagonal");
    /* a quarter turn about B's centre: the same box */
    const Placement q = then(translate(4 * kU + gap, 0, 0), turn_z(0, 1, 2 * kU, 2 * kU));
    expect(run(sa, Placement(), sb, q), ClearanceStatus::Apart, gap, kNarrow, "quarter turn");
    /* 30 degrees: B's nearest edge, parallel to z, is 2 (cos 30 + sin 30) from its centre */
    const double c = std::sqrt(3.0) / 2, s = 0.5;
    const double cx = 4 * kU + 2 * kU * (c + s) + gap;
    const Placement r30 = then(translate(cx - 2 * kU, 0, 0), turn_z(c, s, 2 * kU, 2 * kU));
    expect(run(sa, Placement(), sb, r30), ClearanceStatus::Apart, gap, 1e-9, "30 degrees");
    /* both turned: the same gap */
    const Placement rb = then(turn_z(c, s, 0, 0), translate(4 * kU + gap, 0, 0));
    expect(run(sa, turn_z(c, s, 0, 0), sb, rb), ClearanceStatus::Apart, gap, 1e-9, "both turned");
    /* a mirror of B in x about its centre */
    Placement m = translate(4 * kU + gap + 4 * kU, 0, 0);
    m.m[0][0] = -1;
    expect(run(sa, Placement(), sb, m), ClearanceStatus::Apart, gap, kNarrow, "mirror");
    expect(run(sb, m, sa, Placement()), ClearanceStatus::Apart, gap, kNarrow, "mirror, swapped");
  }
}

void inside_and_rooms()
{
  const auto big = box<double>({0, 0, 0}, {16, 16, 16});
  const auto small = box<double>({6, 6, 6}, {10, 10, 10});
  const SurfaceSet<double> sbig = big->solid({{1, 1, 1}}), ssmall = small->solid({{8, 8, 8}});
  expect(run(sbig, Placement(), ssmall, Placement()), ClearanceStatus::Inside, 6 * kU, kNarrow, "inside");
  expect(run(ssmall, Placement(), sbig, Placement()), ClearanceStatus::Inside, 6 * kU, kNarrow, "inside, swapped");
  ClearanceOptions md;
  md.max_distance = kU;
  UT_CHECK(run(sbig, Placement(), ssmall, Placement(), md).status == ClearanceStatus::Inside);
  ClearanceOptions th;
  th.threshold = kU;
  UT_CHECK(run(ssmall, Placement(), sbig, Placement(), th).status == ClearanceStatus::Inside);
  th.threshold = 100 * kU; /* an early stop: still Inside */
  UT_CHECK(run(ssmall, Placement(), sbig, Placement(), th).status == ClearanceStatus::Inside);
  /* the big box as a surface: nothing is inside a surface */
  expect(run(big->surface(), Placement(), ssmall, Placement()), ClearanceStatus::Apart, 6 * kU, kNarrow,
         "inside a surface");
  /* a sheet inside the solid */
  test::GridBuilder<double> g;
  g.face({{{4, 4, 8}, {12, 4, 8}, {12, 12, 8}, {4, 12, 8}}});
  Model<double> sheet(g, false);
  expect(run(sheet.surface(), Placement(), sbig, Placement()), ClearanceStatus::Inside, 4 * kU, kNarrow, "sheet");
  /* a box in a room: walls between [0, 8] and [2, 6] */
  test::GridBuilder<double> w;
  w.box({0, 0, 0}, {8, 8, 8});
  w.box({2, 2, 2}, {6, 6, 6});
  Model<double> room(w);
  const SurfaceSet<double> walls = room.solid({{1, 1, 1}});
  const auto inner = box<double>({3, 3, 3}, {5, 5, 5});
  expect(run(walls, Placement(), inner->solid({{4, 4, 4}}), Placement()), ClearanceStatus::Apart, kU, kNarrow,
         "in a room");
}

void one_complex()
{
  test::GridBuilder<double> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({4, 0, 0}, {8, 4, 4});
  Model<double> m(g);
  const SurfaceSet<double> r1 = m.solid({{2, 2, 2}}), r2 = m.solid({{6, 2, 2}});
  const Clearance c = run(r1, Placement(), r2, Placement());
  UT_CHECK(c.status == ClearanceStatus::Meeting && c.shared_face && c.high == 0);
  /* the same block under two placements: no shortcut */
  const Clearance d = run(r1, Placement(), r2, translate(10 * kU, 0, 0));
  expect(d, ClearanceStatus::Apart, 10 * kU, kNarrow, "two placements");
  UT_CHECK(!d.shared_face);
  /* a partition: a box inside both regions, near the partition at x = 16 */
  test::GridBuilder<double> p;
  p.box({0, 0, 0}, {16, 16, 16});
  p.box({16, 0, 0}, {32, 16, 16});
  Model<double> two(p);
  const SurfaceSet<double> both = two.solid({{8, 8, 8}, {24, 8, 8}});
  const auto near = box<double>({17, 6, 6}, {19, 10, 10});
  expect(run(both, Placement(), near->solid({{18, 8, 8}}), Placement()), ClearanceStatus::Inside, 6 * kU, kNarrow,
         "partition");
}

void sheets_and_types()
{
  test::GridBuilder<double> g;
  g.face({{{-20, -20, 0}, {20, -20, 0}, {20, 20, 0}, {-20, 20, 0}}});
  Model<double> ground(g, false);
  const auto b = box<double>({0, 0, 0}, {4, 4, 4});
  expect(run(ground.surface(), Placement(), b->solid({{2, 2, 2}}), translate(0, 0, 3 * kU)),
         ClearanceStatus::Apart, 3 * kU, kNarrow, "terrain");
  /* Lattice raw [0, 256] is [0, 1/32] m; the double box is [0, 1/64] m */
  const auto l = box<geom::Lattice>({0, 0, 0}, {256, 256, 256});
  const SurfaceSet<geom::Lattice> sl = l->solid({{128, 128, 128}});
  const SurfaceSet<double> sb = b->solid({{2, 2, 2}});
  const Placement pb = translate(1.0 / 32 + 3 * kU, 0, 0);
  expect(run(sl, Placement(), sb, pb), ClearanceStatus::Apart, 3 * kU, kNarrow, "lattice-double");
  expect(run(sb, pb, sl, Placement()), ClearanceStatus::Apart, 3 * kU, kNarrow, "double-lattice");
  expect(run(sl, Placement(), sl, translate(1.0 / 32 + 3 * kU, 0, 0)), ClearanceStatus::Apart, 3 * kU, kNarrow,
         "lattice-lattice");
}

void options_and_gaps()
{
  const auto a = box<double>({0, 0, 0}, {4, 4, 4});
  const auto b = box<double>({0, 0, 0}, {4, 4, 4});
  const SurfaceSet<double> sa = a->solid({{2, 2, 2}}), sb = b->solid({{2, 2, 2}});
  const Placement pb = translate(7 * kU, 0, 0); /* a gap of 3 */
  ClearanceOptions o;
  o.max_distance = 2 * kU;
  const Clearance beyond = run(sa, Placement(), sb, pb, o);
  UT_CHECK(beyond.status == ClearanceStatus::Beyond && beyond.low > 2 * kU && beyond.low <= 3 * kU);
  o = {};
  o.threshold = 4 * kU;
  UT_CHECK(run(sa, Placement(), sb, pb, o).status == ClearanceStatus::Under);
  o.threshold = 2 * kU;
  UT_CHECK(run(sa, Placement(), sb, pb, o).status == ClearanceStatus::NotUnder);
  o = {};
  o.abs_err = kU;
  const Clearance rough = run(sa, Placement(), sb, pb, o);
  UT_CHECK(rough.status == ClearanceStatus::Apart && rough.low <= 3 * kU && 3 * kU <= rough.high &&
           rough.high - rough.low <= kU * 1.01);
  /* a gap of 0.1 on A's edges: the interval widens by it, both ways */
  auto &tol = a->k.edges.template get<".e.tol">();
  for (uint32_t e = 0; e < a->k.edges.capacity(); e++) {
    tol.set(e, 0.1 * kU);
  }
  const SurfaceSet<double> ga = a->solid({{2, 2, 2}});
  UT_CHECK(std::fabs(ga.max_gap - 0.1 * kU) < 1e-12 && ga.gaps_known);
  const Clearance w = run(ga, Placement(), sb, pb);
  UT_CHECK(w.status == ClearanceStatus::Apart && w.gap_known);
  UT_CHECK(w.low <= 2.9 * kU && w.high >= 3.1 * kU && w.high - w.low < 0.21 * kU);
  o = {};
  o.threshold = 3 * kU;
  UT_CHECK(run(ga, Placement(), sb, pb, o).status == ClearanceStatus::Straddles);
  for (uint32_t e = 0; e < a->k.edges.capacity(); e++) {
    tol.set(e, 0);
  }
}

/* the 3x3 rotation about axis (1, 2, 3) by 0.7 rad, which doesn't round exactly */
Placement rotation(double tx, double ty, double tz)
{
  double ax[3] = {1, 2, 3};
  const double l = std::sqrt(14.0);
  for (double &v : ax) {
    v /= l;
  }
  const double c = std::cos(0.7), s = std::sin(0.7), t = 1 - c;
  Placement p;
  const double x = ax[0], y = ax[1], z = ax[2];
  const double m[3][3] = {{t * x * x + c, t * x * y - s * z, t * x * z + s * y},
                          {t * x * y + s * z, t * y * y + c, t * y * z - s * x},
                          {t * x * z - s * y, t * y * z + s * x, t * z * z + c}};
  for (int r = 0; r < 3; r++) {
    for (int k = 0; k < 3; k++) {
      p.m[r][k] = m[r][k];
    }
  }
  p.m[0][3] = tx, p.m[1][3] = ty, p.m[2][3] = tz;
  return p;
}

void flush_boxes()
{
  const auto a = box<double>({0, 0, 0}, {4, 4, 4});
  const auto b = box<double>({4, 0, 0}, {8, 4, 4});
  const SurfaceSet<double> sa = a->solid({{2, 2, 2}}), sb = b->solid({{6, 2, 2}});
  for (int i = 0; i < 8; i++) {
    const Placement p = rotation(1000.0 * i + 0.1, -3.3 * i, 77.7);
    const Clearance c = run(sa, p, sb, p);
    UT_CHECK(c.status == ClearanceStatus::Contact || c.status == ClearanceStatus::Meeting);
    UT_CHECK(c.low == 0);
  }
  /* 2^-50 apart after placement: [0, 1] and [1 + 2^-50, 2] in x */
  const auto u = box<double>({0, 0, 0}, {256, 256, 256});
  const SurfaceSet<double> su = u->solid({{128, 128, 128}});
  const Clearance c = run(su, Placement(), su, translate(1 + 0x1p-50, 0.25, 0.25));
  UT_CHECK(c.status == ClearanceStatus::Contact && c.low == 0 && c.high >= 0x1p-50 && c.place_eps > 0x1p-50);
}

void degenerate_placed()
{
  /* a sliver whose apex rounds onto its base once moved to y = 2^20 */
  test::GridBuilder<double> g;
  const uint32_t v[3] = {g.b.vertex(test::pid(91), double3(0, 0, 0)), g.b.vertex(test::pid(92), double3(1, 0, 0)),
                         g.b.vertex(test::pid(93), double3(0.5, 0x1p-60, 0))};
  const uint32_t sizes[1] = {3};
  g.b.face(test::pid(94), std::span<const uint32_t>(v, 3), std::span<const uint32_t>(sizes, 1), {}, {}, 0);
  Model<double> s(g, false);
  const auto b = box<double>({0, 0, 0}, {4, 4, 4});
  const Placement ps = translate(0, 0x1p20, 0);
  const Placement pb = translate(0.5 - 2 * kU, 0x1p20 - 2 * kU, -2 * kU);
  const SurfaceSet<double> ss = s.surface(), sb = b->solid({{2, 2, 2}});
  PlaceMap map;
  UT_CHECK(PlaceMap::local(ps, pb, map));
  PlacedTree pt;
  placed_triangles<double>(ss, map, pt);
  UT_CHECK(pt.tris.size() == 1 &&
           geom::tri_meet_detail::collinear<double>(pt.tris[0].p[0], pt.tris[0].p[1], pt.tris[0].p[2]));
  UT_CHECK(run(ss, ps, sb, pb).status == ClearanceStatus::Meeting);
  Placement mirror = ps;
  mirror.m[2][2] = -1;
  UT_CHECK(run(ss, mirror, sb, pb).status == ClearanceStatus::Meeting);
}

void mirrored_solid()
{
  /* A, 12 triangles, is placed into the sheet's frame under a mirror */
  const auto a = box<double>({0, 0, 0}, {16, 16, 16});
  test::GridBuilder<double> g;
  for (int x = 4; x < 12; x += 2) {
    for (int y = 4; y < 12; y += 2) {
      g.face({{{x, y, 8}, {x + 2, y, 8}, {x + 2, y + 2, 8}, {x, y + 2, 8}}});
    }
  }
  Model<double> sheet(g, false);
  Placement m = translate(16 * kU, 0, 0);
  m.m[0][0] = -1; /* maps the box onto itself */
  const SurfaceSet<double> sa = a->solid({{1, 1, 1}}), sh = sheet.surface();
  UT_CHECK(sh.triangles > sa.triangles);
  expect(run(sa, m, sh, Placement()), ClearanceStatus::Inside, 4 * kU, kNarrow, "mirrored solid");
  /* a shear: not a similarity, so both go to the common frame */
  Placement shear;
  shear.m[0][1] = 0.25;
  UT_CHECK(run(sa, Placement(), sh, shear).status == ClearanceStatus::Inside);
}

/* ---- review fixes (2026-12-22) ---- */

/* A's edges carry a gap; A is placed scaled by 10, so its gap is 10 times
 * larger in the world: in the local frame (A is the smaller set) and in the
 * common frame (B sheared) */
void scaled_gaps()
{
  const auto a = box<double>({0, 0, 0}, {4, 4, 4});
  auto &tol = a->k.edges.template get<".e.tol">();
  for (uint32_t e = 0; e < a->k.edges.capacity(); e++) {
    tol.set(e, 0.1 * kU);
  }
  test::GridBuilder<double> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({4, 0, 0}, {8, 4, 4});
  Model<double> b(g); /* 11 faces: the larger set */
  const SurfaceSet<double> sa = a->surface(), sb = b.surface();
  UT_CHECK(sb.triangles > sa.triangles);
  Placement pa;
  for (int i = 0; i < 3; i++) {
    pa.m[i][i] = 10;
  }
  /* A is [0, 40] in x, B starts at 70: d = 30, the gap 1 in the world */
  Placement pb = translate(70 * kU, 0, 0);
  Placement shear = translate(70 * kU, 0, 0);
  shear.m[1][0] = 0.25; /* y += x / 4: B's x = 0 face doesn't move */
  for (const Placement *q : {&pb, &shear}) {
    const Clearance c = run(sa, pa, sb, *q);
    UT_CHECK(c.status == ClearanceStatus::Apart && c.gap_known);
    UT_CHECK(c.low <= 29 * kU && c.high >= 31 * kU && c.high - c.low < 2.01 * kU);
    if (!(c.low <= 29 * kU && c.high >= 31 * kU)) {
      fprintf(stderr, "  scaled gaps: [%g, %g] units\n", c.low / kU, c.high / kU);
    }
    /* stopped early, the pairs left are bounded by the largest gap, which is
     * stretched too */
    for (const double t : {double(NAN), 100 * kU}) {
      ClearanceOptions o;
      o.threshold = t;
      o.abs_err = 25 * kU;
      const Clearance e = run(sa, pa, sb, *q, o);
      UT_CHECK(e.low <= 29 * kU && e.high >= 31 * kU);
    }
    /* close enough that the gap could close it */
    const Clearance n = run(sa, pa, sb, then(translate(-29.5 * kU, 0, 0), *q));
    UT_CHECK(n.status == ClearanceStatus::Contact && n.low == 0);
  }
}

/* A's gap is only on the faces at its bottom edge x = 40, z = 0 (scaled):
 * the bottom face's gap counts even when that pair isn't measured */
void scaled_gap_one_edge()
{
  const auto a = box<double>({0, 0, 0}, {4, 4, 4});
  test::GridBuilder<double> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({4, 0, 0}, {8, 4, 4});
  Model<double> b(g);
  auto &tol = a->k.edges.template get<".e.tol">();
  for (uint32_t e = 0; e < a->k.edges.capacity(); e++) {
    if (!a->k.edges.live(e)) {
      continue;
    }
    const auto vs = a->k.edge_verts(EdgeRef(e));
    const auto p0 = a->k.pos(vs[0]), p1 = a->k.pos(vs[1]);
    if (p0[2] == 0 && p1[2] == 0 && p0[1] == 0 && p1[1] == 0) {
      tol.set(e, 0.1 * kU); /* the edge y = 0, z = 0: on the bottom and front faces */
    }
  }
  const SurfaceSet<double> sa = a->surface(), sb = b.surface();
  UT_CHECK(sa.max_gap > 0);
  Placement pa;
  for (int i = 0; i < 3; i++) {
    pa.m[i][i] = 10;
  }
  for (const double t : {double(NAN), 100 * kU}) {
    for (const double err : {0.0, 25 * kU}) {
      ClearanceOptions o;
      o.threshold = t;
      o.abs_err = err;
      const Clearance c = run(sa, pa, sb, translate(70 * kU, 0, 0), o);
      UT_CHECK(c.low <= 29 * kU && c.high >= 30 * kU);
      if (!(c.low <= 29 * kU)) {
        fprintf(stderr, "  scaled gap on one edge (t %g, err %g): [%g, %g] units\n", t / kU, err / kU, c.low / kU,
                c.high / kU);
      }
    }
  }
}

/* two sheets: P at x = 0 with a known gap of 2, Q at x = -1 with an unknown
 * gap; B from x = 10. Q's T(f) is within d's upper bound, 12, so its gap
 * matters, whether Q is measured or not (a threshold stops at P) */
void unknown_gaps()
{
  test::GridBuilder<double> g;
  g.face({{{0, 0, 0}, {0, 4, 0}, {0, 4, 4}, {0, 0, 4}}});
  g.face({{{-1, 6, 0}, {-1, 10, 0}, {-1, 10, 4}, {-1, 6, 4}}});
  Model<double> m(g, false);
  const auto b = box<double>({10, 0, 0}, {14, 10, 4});
  const SurfaceSet<double> sb = b->solid({{12, 5, 2}});
  for (int known = 0; known < 2; known++) {
    SurfaceSet<double> sa = m.surface();
    for (const uint32_t side : sa.sides) {
      const uint32_t f = side / 2;
      const bool p = m.tess.face(f).box_min[0] == 0;
      sa.gap[int(f)] = p ? 2 * kU : (known ? 0 : -1);
    }
    sa.max_gap = 2 * kU;
    sa.gaps_known = known;
    for (const double t : {double(NAN), 100 * kU}) {
      ClearanceOptions o;
      o.threshold = t;
      const Clearance c = run(sa, Placement(), sb, Placement(), o);
      UT_CHECK(c.gap_known == bool(known));
      UT_CHECK(c.low <= 8 * kU && c.high >= 10 * kU);
    }
  }
  /* the road sheet: its surfaces have no gap bound yet */
  test::Sheet sh;
  UT_CHECK(test::build_sheet(sh));
  TessCache<double> tc;
  tc.build(sh.fx.k);
  const SurfaceSet<double> road = surface_of_complex<double>(sh.fx.k, tc);
  UT_CHECK(road.ok() && !road.gaps_known);
  const Clearance c = run(road, Placement(), sb, Placement());
  UT_CHECK(c.status != ClearanceStatus::Refused && !c.gap_known);
}

/* a quad (one block of two triangles) and a triangle: under a threshold the
 * search stops at the first pair under it; the other pair of the leaf, nearer,
 * must still bound low */
void threshold_in_a_leaf()
{
  for (int flip = 0; flip < 2; flip++) {
    test::GridBuilder<double> g;
    g.face({{{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}}});
    Model<double> quad(g, false);
    /* a sloping triangle above the quad: its corner over one end is 1 above,
     * the rest higher */
    test::GridBuilder<double> h;
    /* its low corner is off both diagonals, so over one quad triangle only */
    if (flip) {
      h.face({{{7, 3, 1}, {1, 7, 6}, {1, 1, 6}}});
    }
    else {
      h.face({{{1, 5, 1}, {7, 1, 6}, {7, 7, 6}}});
    }
    Model<double> tri(h, false);
    const SurfaceSet<double> sq = quad.surface(), st = tri.surface();
    for (const double t : {50 * kU, 3 * kU}) {
      ClearanceOptions o;
      o.threshold = t;
      const Clearance c = run(sq, Placement(), st, Placement(), o);
      UT_CHECK(c.status == ClearanceStatus::Under && c.low <= kU && c.high >= kU);
      if (!(c.low <= kU)) {
        fprintf(stderr, "  threshold in a leaf: [%g, %g] units\n", c.low / kU, c.high / kU);
      }
    }
    ClearanceOptions o;
    o.abs_err = 10 * kU;
    const Clearance c = run(sq, Placement(), st, Placement(), o);
    UT_CHECK(c.low <= kU && c.high >= kU);
  }
}

/* random prisms against brute force over every triangle pair placed in the
 * common frame, under similarities (a local frame), a shear and a
 * non-uniform scale (the common frame), and a scale of 10; with and without
 * options. d_ex is the exact distance of the brute force's rounded triangles,
 * within e of the true one. Checks: d_ex - e <= high and low <= d_ex + e; the
 * width at most 8 (e + place_eps) + 2^-36 + 2^-28 d (the relative error of
 * the scales and the triangle intervals); statuses agree with d_ex. */
void brute_force(int n)
{
  SplitMix64 r(0xb207e);
  int checked = 0, apart = 0, meeting = 0, common = 0;
  for (int t = 0; t < n; t++) {
    const test::prisms::Prism pa = test::prisms::random_prism(r, 0), pb = test::prisms::random_prism(r, 0);
    Complex<double> ka, kb;
    if (!test::prisms::build_prism<double>(pa, ka) || !test::prisms::build_prism<double>(pb, kb)) {
      continue;
    }
    TessCache<double> ta, tb;
    ta.build(ka);
    tb.build(kb);
    const SurfaceSet<double> sa = surface_of_complex<double>(ka, ta), sb = surface_of_complex<double>(kb, tb);
    if (!sa.ok() || !sb.ok()) {
      continue;
    }
    const double ang = 6.283 * r.unit();
    const int kind = t % 3;
    Placement qa = rotation(0, 0, 0), lin = turn_z(std::cos(ang), std::sin(ang), 0, 0);
    if (kind == 1) {
      lin.m[0][1] += 0.3 * r.unit(); /* a shear */
      lin.m[2][2] = 0.5 + r.unit();  /* and a non-uniform scale */
      common++;
    }
    else if (kind == 2) {
      for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
          qa.m[i][j] *= 10;
        }
      }
    }
    const double sc = kind == 2 ? 10 : 1;
    Placement qb = then(translate(sc * kU * double(r.range(-90, 90)), sc * kU * double(r.range(-90, 90)),
                                        sc * kU * double(r.range(-30, 30))),
                              lin);
    ClearanceOptions o;
    const int opt = int(r.below(4));
    if (opt == 1) {
      o.threshold = sc * kU * double(r.range(1, 60));
    }
    else if (opt == 2) {
      o.abs_err = sc * kU * double(r.range(1, 20));
    }
    else if (opt == 3) {
      o.max_distance = sc * kU * double(r.range(1, 60));
    }
    const Clearance c = clearance<double, double>(sa, qa, sb, qb, o);
    /* brute force in the common frame */
    std::vector<std::array<double3, 3>> wa, wb;
    double xa = 0, xb = 0;
    for (const auto &[s, q, out, xm] : {std::tuple(&sa, &qa, &wa, &xa), std::tuple(&sb, &qb, &wb, &xb)}) {
      for (const uint32_t side : s->sides) {
        const TessFace<double> e = s->tess->face(side / 2);
        for (const geom::Triangle &tr : e.tris) {
          out->push_back({q->apply(e.pts[tr[0]]), q->apply(e.pts[tr[1]]), q->apply(e.pts[tr[2]])});
          for (int k = 0; k < 3; k++) {
            for (int i = 0; i < 3; i++) {
              *xm = std::max(*xm, std::fabs(e.pts[tr[k]][i]));
            }
          }
        }
      }
    }
    const double e = PlaceMap::common(qa).eps(xa) + PlaceMap::common(qb).eps(xb);
    double hi = INFINITY;
    for (const auto &x : wa) {
      for (const auto &y : wb) {
        hi = std::min(hi, geom::triangle_triangle(x.data(), y.data()).hi);
      }
    }
    /* d_ex over the pairs that could be nearest */
    bool meets = false;
    double lo_ex = INFINITY; /* the least pair lo, and is d_ex in [L, H]? */
    const double L = std::max(0.0, c.low - e), H = c.high + e;
    bool all_ge = true, some_le = false;
    for (const auto &x : wa) {
      for (const auto &y : wb) {
        const geom::ClosestPair cp = geom::triangle_triangle(x.data(), y.data());
        lo_ex = std::min(lo_ex, cp.lo);
        if (cp.lo > hi && cp.lo > H) {
          continue; /* farther than some pair: not the nearest, and over H */
        }
        if (cp.lo == 0 && geom::triangles_meet<double>(x.data(), y.data())) {
          meets = true;
          some_le = true;
          all_ge = all_ge && L == 0;
          continue;
        }
        test::D3a ta3[3], tb3[3];
        for (int k = 0; k < 3; k++) {
          ta3[k] = {x[k][0], x[k][1], x[k][2]};
          tb3[k] = {y[k][0], y[k][1], y[k][2]};
        }
        /* H is infinite when the query stopped early (NotUnder, Beyond): every distance is under it, and
         * BigInt has no infinity, so it stays out of the exact numbers. */
        const bool h_finite = std::isfinite(H);
        const test::ExactTris ex(ta3, tb3, h_finite ? std::vector<double>{L, H} : std::vector<double>{L});
        const test::Rat d2 = ex.dist2();
        const test::BigInt l = ex.scaled(L);
        all_ge = all_ge && (l * l * d2.d).cmp(d2.n) <= 0;
        if (h_finite) {
          const test::BigInt h = ex.scaled(H);
          some_le = some_le || d2.n.cmp(h * h * d2.d) <= 0;
        }
        else {
          some_le = true;
        }
      }
    }
    checked++;
    const bool contains = all_ge && some_le;
    UT_CHECK(contains);
    const double width = 8 * (e + c.place_eps) + 0x1p-36 + 0x1p-28 * hi;
    const bool narrow = c.high - c.low <= width || c.status == ClearanceStatus::Beyond ||
                        c.status == ClearanceStatus::Under || c.status == ClearanceStatus::NotUnder ||
                        o.abs_err > 0;
    UT_CHECK(narrow);
    if (!contains || !narrow) {
      fprintf(stderr, "  brute force %d (kind %d, option %d): %s [%.17g, %.17g], brute [%.17g, %.17g] e %g\n", t,
              kind, opt, clearance_status_name(c.status), c.low, c.high, lo_ex, hi, e);
    }
    if (o.abs_err > 0) {
      UT_CHECK(c.high - c.low <= o.abs_err + width);
    }
    switch (c.status) {
      case ClearanceStatus::Meeting:
      case ClearanceStatus::Contact: meeting++; UT_CHECK(lo_ex <= c.high + e); break;
      case ClearanceStatus::Apart:
        apart++;
        UT_CHECK(!meets);
        break;
      case ClearanceStatus::Under: UT_CHECK(lo_ex < o.threshold + e); break;
      case ClearanceStatus::NotUnder: UT_CHECK(!meets && hi >= o.threshold - e); break;
      case ClearanceStatus::Beyond: UT_CHECK(!meets && hi > o.max_distance - e); break;
      default: break;
    }
    if (meets) {
      UT_CHECK(c.status != ClearanceStatus::Apart && c.status != ClearanceStatus::NotUnder &&
               c.status != ClearanceStatus::Beyond);
    }
  }
  printf("test_clearance: %d brute-force cases (%d in the common frame), %d apart, %d meeting or contact\n", checked,
         common, apart, meeting);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && std::string_view(argv[1]) == "--random") {
    brute_force(atoi(argv[2]));
    return ut_test_end();
  }
  bool heavy = false;
  for (int i = 1; i < argc; i++) {
    heavy |= std::string_view(argv[i]) == "--long";
  }
  gaps_between_boxes();
  inside_and_rooms();
  one_complex();
  sheets_and_types();
  options_and_gaps();
  flush_boxes();
  degenerate_placed();
  mirrored_solid();
  scaled_gaps();
  scaled_gap_one_edge();
  unknown_gaps();
  threshold_in_a_leaf();
  brute_force(heavy ? 2000 : 60);
  return ut_test_end();
}
