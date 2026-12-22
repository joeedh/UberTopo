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
#include <memory>
#include <string_view>
#include <tuple>
#include <vector>

#include "support/locate_oracle.h"
#include "support/prisms.h"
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

/* random prisms against every triangle pair, both placed in the common frame */
void brute_force(int n)
{
  SplitMix64 r(0xb207e);
  int checked = 0, apart = 0, meeting = 0;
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
    const double ang = 6.283 * double(r.next() >> 11) * 0x1p-53;
    const Placement qa = rotation(0, 0, 0);
    const Placement qb = then(translate(kU * double(r.range(-90, 90)), kU * double(r.range(-90, 90)),
                                        kU * double(r.range(-30, 30))),
                              turn_z(std::cos(ang), std::sin(ang), 0, 0));
    const Clearance c = clearance<double, double>(sa, qa, sb, qb);
    /* brute force in the common frame */
    std::vector<std::array<double3, 3>> wa, wb;
    for (const auto &[s, q, out] : {std::tuple(&sa, &qa, &wa), std::tuple(&sb, &qb, &wb)}) {
      for (const uint32_t side : s->sides) {
        const TessFace<double> e = s->tess->face(side / 2);
        for (const geom::Triangle &tr : e.tris) {
          out->push_back({q->apply(e.pts[tr[0]]), q->apply(e.pts[tr[1]]), q->apply(e.pts[tr[2]])});
        }
      }
    }
    double lo = INFINITY, hi = INFINITY;
    bool meets = false;
    for (const auto &x : wa) {
      for (const auto &y : wb) {
        const geom::ClosestPair cp = geom::triangle_triangle(x.data(), y.data());
        lo = std::min(lo, cp.lo);
        hi = std::min(hi, cp.hi);
        if (cp.lo == 0 && !meets) {
          meets = geom::triangles_meet<double>(x.data(), y.data());
        }
      }
    }
    checked++;
    const double slack = 2 * c.place_eps + 1e-12;
    UT_CHECK(c.low <= hi + slack && lo - slack <= c.high);
    if (meets) {
      meeting++;
      UT_CHECK(c.status == ClearanceStatus::Meeting || c.status == ClearanceStatus::Contact);
    }
    else if (lo > slack) {
      apart++;
      UT_CHECK(c.status == ClearanceStatus::Apart);
      UT_CHECK(std::fabs(c.distance - hi) <= (hi - lo) + slack + 1e-9);
    }
  }
  printf("test_clearance: %d brute-force cases, %d apart, %d meeting\n", checked, apart, meeting);
}

} // namespace

int main(int argc, char **argv)
{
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
  brute_force(heavy ? 2000 : 60);
  return ut_test_end();
}
