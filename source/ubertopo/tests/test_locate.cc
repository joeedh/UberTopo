/* Crossings and locate through the face BVH (plan 2026-11-24-bvh W6, §4.5,
 * §4.6).
 *  - Oracles, independent of the tree: a point's region is the bounded region
 *    whose sides wind once about it (SideWinding, one per region), else
 *    region 0; the faces it touches come from T(f) of every face, by brute
 *    force; a segment's crossings from every triangle of every face.
 *  - Models: a random city (rooms, thick walls, windows with and without
 *    glazing, a courtyard with a hole, pillars, cavities, nesting, a sensor
 *    and a wire, fences), a curved edge, projected terrain, all three
 *    coordinate types.
 *  - Points at random, on vertices, on edge midpoints and face centres;
 *    segments at random and forced through vertices and edge midpoints,
 *    whose sums must telescope from p's region to q's.
 *  - Incomplete exactly where a segment meets a bad block's box; Stale,
 *    RegionsDirty, OutOfRange; concurrent queries equal serial ones. */

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

#include "gen/buildings.h"
#include "litestl/util/task.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/exact_box.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/query/face_query.h"
#include "ubertopo/topo/side_winding.h"
#include "ubertopo/topo/validate_detail.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::I3;

namespace {

template <geom::CoordType C> double unit()
{
  return geom::CoordTraits<C>::to_double(test::pt<C>({1, 0, 0})[0]);
}

template <geom::CoordType C> I3 grid_of(const geom::Point<C> &p)
{
  const double u = unit<C>();
  I3 g;
  for (int i = 0; i < 3; i++) {
    g[size_t(i)] = std::llround(geom::CoordTraits<C>::to_double(p[i]) / u);
  }
  return g;
}

/* everything the oracles need, made once per complex */
template <geom::CoordType C> struct Oracle {
  using P = geom::Point<C>;
  const Complex<C> &k;
  std::vector<std::vector<std::array<P, 3>>> tris; /* per face: T(f) */
  std::vector<uint32_t> regions;                   /* bounded */
  std::vector<SideWinding<C>> about;               /* per bounded region */
  I3 lo{}, hi{};

  explicit Oracle(const Complex<C> &kk) : k(kk)
  {
    Skeleton<C> sk(k);
    FaceTess<C> tess;
    tris.resize(k.faces.capacity());
    k.faces.for_each_live([&](uint32_t f) {
      if (tess.build(k, FaceRef(f), sk)) {
        for (const auto &t : tess.triangles()) {
          tris[f].push_back({tess.corner(t, 0), tess.corner(t, 1), tess.corner(t, 2)});
        }
      }
    });
    k.regions.for_each_live([&](uint32_t r) {
      if (r != 0) {
        regions.push_back(r);
        about.emplace_back();
        vdetail::add_region_sides<C>(k, RegionRef(r), sk, tess, about.back());
        about.back().finish();
      }
    });
    bool first = true;
    k.verts.for_each_live([&](uint32_t v) {
      const I3 g = grid_of<C>(k.pos(VertRef(v)));
      for (size_t i = 0; i < 3; i++) {
        lo[i] = first ? g[i] : std::min(lo[i], g[i]);
        hi[i] = first ? g[i] : std::max(hi[i], g[i]);
      }
      first = false;
    });
  }

  /* the faces p lies on, by persistent ID */
  std::vector<uint32_t> touching(const P &p) const
  {
    std::vector<uint32_t> out;
    for (uint32_t f = 0; f < tris.size(); f++) {
      for (const auto &t : tris[f]) {
        if (geom::vol3_ext<C>(t[0], t[1], t[2], p) == 0 && geom::in_coplanar_triangle_ext<C>(p, t[0], t[1], t[2])) {
          out.push_back(f);
          break;
        }
      }
    }
    std::sort(out.begin(), out.end(), [&](uint32_t a, uint32_t b) { return k.face_id(FaceRef(a)) < k.face_id(FaceRef(b)); });
    return out;
  }
  /* p's region, p on no face; NONE if two regions claim it */
  uint32_t region(const P &p) const
  {
    uint32_t r = 0;
    int n = 0;
    for (size_t i = 0; i < regions.size(); i++) {
      const WindingResult w = about[i].winding(p);
      if (w.status == WindingStatus::Ok && w.winding == 1) {
        r = regions[i];
        n++;
      }
    }
    return n <= 1 ? r : NONE;
  }
  /* (face, tri, kind, sign, at_end) of every triangle the segment meets */
  std::vector<std::tuple<uint32_t, uint32_t, int, int, int>> crossings(const P &p, const P &q) const
  {
    std::vector<std::tuple<uint32_t, uint32_t, int, int, int>> out;
    for (uint32_t f = 0; f < tris.size(); f++) {
      for (uint32_t t = 0; t < tris[f].size(); t++) {
        const geom::SegTri x = geom::segment_tri<C>(p, q, tris[f][t][0], tris[f][t][1], tris[f][t][2]);
        if (x.kind != geom::SegTriKind::Miss) {
          out.emplace_back(f, t, int(x.kind), int(x.sign), int(x.at_end));
        }
      }
    }
    std::sort(out.begin(), out.end());
    return out;
  }
};

struct Counts {
  int bad = 0, in_region = 0, bounded = 0, boundary = 0, multi = 0, segments = 0, telescoped = 0, crossed = 0;
};

/* locate at p against the oracle */
template <geom::CoordType C>
void check_point(const Oracle<C> &o, const FaceQuery<C> &fq, const geom::Point<C> &p, Counts &n)
{
  const Located got = fq.locate(p);
  const std::vector<uint32_t> touch = o.touching(p);
  if (!touch.empty()) {
    n.boundary++;
    n.multi += touch.size() > 1;
    bool same = got.status == LocateStatus::OnBoundary && size_t(got.touching.size()) == touch.size();
    for (size_t i = 0; same && i < touch.size(); i++) {
      same = got.touching[int(i)].i == touch[i];
    }
    if (!same) {
      n.bad++;
      const I3 g = grid_of<C>(p);
      fprintf(stderr, "  boundary at (%lld %lld %lld): got %s, %d faces, want %zu\n", (long long)g[0],
              (long long)g[1], (long long)g[2], locate_status_name(got.status), int(got.touching.size()), touch.size());
    }
    return;
  }
  const uint32_t want = o.region(p);
  n.in_region++;
  n.bounded += want != 0;
  const bool ok = want != NONE && got.status == LocateStatus::InRegion && got.region.i == want &&
                  got.region_id == o.k.regions.template get<".id">()[want];
  if (!ok) {
    n.bad++;
    const I3 g = grid_of<C>(p);
    fprintf(stderr, "  at (%lld %lld %lld): got %s %u, want %u\n", (long long)g[0], (long long)g[1], (long long)g[2],
            locate_status_name(got.status), got.region.i, want);
  }
}

/* the crossings against brute force; where p and q are on no face, the sums
 * telescope from p's region to q's */
template <geom::CoordType C>
void check_segment(const Oracle<C> &o, const FaceQuery<C> &fq, const geom::Point<C> &p, const geom::Point<C> &q, Counts &n)
{
  std::vector<std::tuple<uint32_t, uint32_t, int, int, int>> got;
  std::map<uint32_t, int> sums;
  const auto &fr = o.k.faces.template get<".f.region">();
  bool boundary = false;
  const QueryStatus st = fq.crossings(p, q, [&](const Crossing &c) {
    got.emplace_back(c.face.i, c.tri, int(c.x.kind), int(c.x.sign), int(c.x.at_end));
    if (c.x.kind == geom::SegTriKind::Boundary) {
      boundary = true;
      return;
    }
    const auto rs = fr[c.face.i];
    sums[c.x.sign > 0 ? rs[1] : rs[0]]++;
    sums[c.x.sign > 0 ? rs[0] : rs[1]]--;
  });
  std::sort(got.begin(), got.end());
  n.segments++;
  n.crossed += int(got.size());
  if (st != QueryStatus::Ok || got != o.crossings(p, q)) {
    n.bad++;
    fprintf(stderr, "  segment: status %d, %zu crossings, brute force %zu\n", int(st), got.size(), o.crossings(p, q).size());
    return;
  }
  if (boundary || !o.touching(q).empty()) {
    return;
  }
  const uint32_t rp = o.region(p), rq = o.region(q);
  if (rp == NONE || rq == NONE) {
    n.bad++;
    return;
  }
  bool ok = true;
  for (const auto &[r, s] : sums) {
    const int want = rp == rq ? 0 : (r == rp ? 1 : r == rq ? -1 : 0);
    ok = ok && s == want;
  }
  ok = ok && (rp == rq || (sums.count(rp) && sums.count(rq)));
  n.telescoped += ok;
  if (!ok) {
    n.bad++;
    fprintf(stderr, "  segment from region %u to %u doesn't telescope\n", rp, rq);
  }
}

/* points and segments of every kind on a complex with built regions */
template <geom::CoordType C> Counts check_model(const Complex<C> &k, uint64_t seed, int n_points, int n_segments)
{
  using P = geom::Point<C>;
  Counts n;
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  SplitMix64 r(seed);
  std::vector<I3> verts, mids, centres;
  k.verts.for_each_live([&](uint32_t v) { verts.push_back(grid_of<C>(k.pos(VertRef(v)))); });
  k.edges.for_each_live([&](uint32_t e) {
    const auto vs = k.edge_verts(EdgeRef(e));
    const I3 a = grid_of<C>(k.pos(vs[0])), b = grid_of<C>(k.pos(vs[1]));
    if ((a[0] + b[0]) % 2 == 0 && (a[1] + b[1]) % 2 == 0 && (a[2] + b[2]) % 2 == 0) {
      mids.push_back({(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2});
    }
  });
  k.faces.for_each_live([&](uint32_t f) {
    /* the middle of a loop's first and third corners: inside rectangles */
    const CoedgeRef c0 = k.first_coedge(k.first_loop(FaceRef(f)));
    const CoedgeRef c2 = k.next(k.next(c0));
    const I3 a = grid_of<C>(k.pos(k.start_vert(c0))), b = grid_of<C>(k.pos(k.start_vert(c2)));
    if ((a[0] + b[0]) % 2 == 0 && (a[1] + b[1]) % 2 == 0 && (a[2] + b[2]) % 2 == 0) {
      centres.push_back({(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2});
    }
  });
  const auto random_point = [&] {
    I3 g;
    for (size_t i = 0; i < 3; i++) {
      g[i] = r.range(o.lo[i] - 40, o.hi[i] + 40);
    }
    return g;
  };
  const auto pick = [&](const std::vector<I3> &v) { return v.empty() ? random_point() : v[r.below(v.size())]; };
  /* within 150 of a vertex: mostly inside buildings, where the model is sparse */
  const auto near_point = [&] {
    I3 g = pick(verts);
    for (size_t i = 0; i < 3; i++) {
      g[i] += r.range(-150, 150);
    }
    return g;
  };
  std::vector<P> pts;
  for (int i = 0; i < n_points; i++) {
    const int kind = int(r.below(5));
    pts.push_back(test::pt<C>(kind == 0 ? pick(verts) : kind == 1 ? pick(mids) : kind == 2 ? pick(centres) :
                              kind == 3 ? near_point() : random_point()));
  }
  for (const P &p : pts) {
    check_point<C>(o, fq, p, n);
  }
  /* the same answers from many threads */
  std::vector<Located> par(pts.size());
  litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, int(pts.size())), 16, [&](int, litestl::util::IndexRange ir) {
    for (const int i : ir) {
      par[size_t(i)] = fq.locate(pts[size_t(i)]);
    }
  });
  for (size_t i = 0; i < pts.size(); i++) {
    const Located s = fq.locate(pts[i]);
    n.bad += par[i].status != s.status || par[i].region.i != s.region.i || par[i].touching.size() != s.touching.size();
  }
  for (int i = 0; i < n_segments; i++) {
    const I3 a = r.below(4) ? near_point() : random_point();
    I3 b = r.below(4) ? near_point() : random_point();
    const int kind = int(r.below(3));
    if (kind > 0) { /* through a vertex or an edge's midpoint: b = 2 m - a */
      const I3 m = pick(kind == 1 ? verts : mids);
      for (size_t j = 0; j < 3; j++) {
        b[j] = 2 * m[j] - a[j];
      }
    }
    check_segment<C>(o, fq, test::pt<C>(a), test::pt<C>(b), n);
  }
  return n;
}

template <geom::CoordType C> void test_city()
{
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("locate")));
  test::gen::random_city(m, 23, 16);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  const Counts n = check_model<C>(k, 31, 3000, 700);
  UT_CHECK(n.bad == 0);
  UT_CHECK(n.bounded > 200 && n.in_region - n.bounded > 300 && n.boundary > 1000 && n.multi > 600);
  UT_CHECK(n.telescoped > 650 && n.crossed > 2500);
}

/* a projected terrain, and a box with a curved edge on a strip beside it */
template <geom::CoordType C> void test_curved_and_projected()
{
  {
    test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("terrain")));
    m.policy.allow_projectable_faces = true;
    SplitMix64 r(7);
    std::vector<int64_t> h(13 * 13);
    for (int64_t &z : h) {
      z = int64_t(r.below(60));
    }
    for (int j = 0; j < 12; j++) {
      for (int i = 0; i < 12; i++) {
        const auto p = [&](int a, int b) { return I3{a * 100, b * 100, h[size_t(b) * 13 + a]}; };
        m.face({{p(i, j), p(i + 1, j), p(i + 1, j + 1), p(i, j + 1)}}, m.outside(), m.outside());
      }
    }
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
    const Counts n = check_model<C>(k, 37, 600, 300);
    UT_CHECK(n.bad == 0 && n.boundary > 100 && n.crossed > 300);
  }
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
    Editor<C> ed(fx.k, &fx.j);
    ed.options().validate = ValidateMode::None;
    VertRef v[4];
    const int64_t xy[4][2] = {{64, 64}, {192, 64}, {192, 192}, {64, 192}};
    for (int i = 0; i < 4; i++) { /* a horizontal strip inside the box, at z = 128 */
      EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({xy[i][0], xy[i][1], 128}), test::pid(7800 + uint64_t(i)), &v[i]),
                  EditCode::Ok);
    }
    ed.begin("strip");
    EdgeRef e;
    EXPECT_EDIT(ed, ed.make_edge(v[0], v[1], ident::kNoId, &e), EditCode::Ok);
    for (int i = 1; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
    }
    const uint32_t sizes[1] = {4};
    EXPECT_EDIT(ed, ed.make_face(v, sizes, test::pid(7900)), EditCode::Ok);
    UT_CHECK(ed.commit() == EditCode::Ok);
    litestl::attr::PoolRef arc;
    double s = 0;
    EXPECT_EDIT(ed, test::arc_carrier(ed, v[0], v[1], 1.2, &arc, &s), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_edge_curve(e, arc, 0, s), EditCode::Ok);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
    const Counts n = check_model<C>(fx.k, 41, 600, 300);
    UT_CHECK(n.bad == 0 && n.bounded > 50 && n.boundary > 50);
  }
}

/* Incomplete exactly where a segment meets the box of a face without T(f):
 * a star beside a box, and a star sharing its leaf with a triangle */
template <geom::CoordType C> void test_incomplete(int scene)
{
  test::GridBuilder<C> g;
  const std::vector<I3> star = {{59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}, {0, 100, 0}};
  g.face({star});
  if (scene == 0) {
    g.box({200, 0, 0}, {300, 100, 100});
  }
  else {
    g.face({{{300, 0, 80}, {340, 0, 80}, {340, 40, 80}}});
  }
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  RegionReport rr;
  const bool regions = build_regions(k, rr);
  FaceBvh<C> bvh;
  bvh.build(k);
  UT_CHECK(bvh.bad_faces() == 1 && (scene == 0 || bvh.tree().node_count() == 1));
  const FaceQuery<C> fq(k, bvh);
  const int64_t blo[3] = {-95, -81, 0}, bhi[3] = {95, 100, 0};
  SplitMix64 r(43 + uint64_t(scene));
  int bad = 0, incomplete = 0;
  for (int i = 0; i < 4000; i++) {
    int64_t p[3], q[3];
    for (int j = 0; j < 3; j++) {
      p[j] = r.range(-150, 350);
      q[j] = r.below(4) ? r.range(-150, 350) : p[j];
    }
    const QueryStatus st = fq.crossings(test::pt<C>({p[0], p[1], p[2]}), test::pt<C>({q[0], q[1], q[2]}), [](const Crossing &) {});
    const bool meets = test::segment_meets_box(p, q, blo, bhi);
    const int64_t wlo[3] = {blo[0] - 1, blo[1] - 1, -1}, whi[3] = {bhi[0] + 1, bhi[1] + 1, 1};
    incomplete += st == QueryStatus::Incomplete;
    bad += meets && st != QueryStatus::Incomplete;
    bad += st == QueryStatus::Incomplete && !test::segment_meets_box(p, q, wlo, whi);
    bad += st != QueryStatus::Incomplete && st != QueryStatus::Ok;
  }
  UT_CHECK(bad == 0 && incomplete > 200);
  if (scene == 0) {
    /* beside the star: its box isn't met by the segment out of +x */
    const Located in = fq.locate(test::pt<C>({250, 50, 50}));
    UT_CHECK(in.status == LocateStatus::InRegion && in.region.i != 0);
    /* above the star: the segment leaves through -z, across the star's box */
    UT_CHECK(regions && fq.locate(test::pt<C>({0, 0, 1})).status == LocateStatus::Incomplete);
  }
}

/* Sums that don't telescope: two boxes side by side, with the outside of
 * one box's floor relabelled as the other box's region. The tree doesn't read
 * regions, so it stays current */
template <geom::CoordType C> void test_inconsistent()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({4, 0, 0}, {8, 4, 4});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const geom::Point<C> p = test::pt<C>({2, 2, 1}); /* nearest to the floor: the segment leaves through it */
  const Located before = locate(k, bvh, p);
  UT_CHECK(before.status == LocateStatus::InRegion && before.region.i != 0);
  const RegionRef other = locate(k, bvh, test::pt<C>({6, 2, 2})).region;
  UT_CHECK(other.i != 0 && other.i != before.region.i);
  uint32_t floor = NONE;
  k.faces.for_each_live([&](uint32_t f) {
    bool low = true;
    const CoedgeRef c0 = k.first_coedge(k.first_loop(FaceRef(f)));
    CoedgeRef c = c0;
    do {
      const I3 v = grid_of<C>(k.pos(k.start_vert(c)));
      low = low && v[2] == 0 && v[0] <= 4;
      c = k.next(c);
    } while (c != c0);
    floor = low ? f : floor;
  });
  UT_CHECK(floor != NONE);
  auto &fr = k.faces.template get<".f.region">();
  U32x2 rs = fr[floor];
  UT_CHECK(rs[0] == 0); /* its front, outside */
  rs[0] = other.i;
  fr.set(floor, rs);
  UT_CHECK(bvh.current(k));
  UT_CHECK(locate(k, bvh, p).status == LocateStatus::Inconsistent);
  UT_CHECK(locate(k, bvh, test::pt<C>({6, 2, 2})).status == LocateStatus::InRegion);
}

/* Stale, RegionsDirty, OutOfRange, outside the box, an empty tree */
template <geom::CoordType C> void test_status()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {4, 4, 4}));
  Complex<C> &k = fx.k;
  FaceBvh<C> bvh;
  bvh.build(k);
  {
    const FaceQuery<C> fq(k, bvh);
    const Located in = fq.locate(test::pt<C>({1, 2, 3}));
    UT_CHECK(in.status == LocateStatus::InRegion && in.region.i != 0);
    UT_CHECK(in.region_id == k.regions.template get<".id">()[in.region.i]);
    const Located out = fq.locate(test::pt<C>({9, 2, 3}));
    UT_CHECK(out.status == LocateStatus::InRegion && out.region.i == 0 && out.region_id == ident::unbounded_region_id());
    const Located corner = fq.locate(test::pt<C>({4, 4, 4}));
    UT_CHECK(corner.status == LocateStatus::OnBoundary && corner.touching.size() == 3);
    for (int i = 1; i < corner.touching.size(); i++) {
      UT_CHECK(k.face_id(corner.touching[i - 1]) < k.face_id(corner.touching[i]));
    }
    UT_CHECK(fq.locate(test::pt<C>({2, 0, 2})).touching.size() == 1);
  }
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    const geom::Point<C> far(geom::Lattice(int64_t(1) << 31), geom::Lattice(0), geom::Lattice(0));
    UT_CHECK(FaceQuery<C>(k, bvh).locate(far).status == LocateStatus::OutOfRange);
  }
  else {
    const geom::Point<C> far(C(INFINITY), C(0), C(0));
    const geom::Point<C> in = test::pt<C>({1, 1, 1});
    const QueryStatus st = FaceQuery<C>(k, bvh).crossings(in, far, [](const Crossing &) {});
    UT_CHECK(st == QueryStatus::OutOfRange);
  }
  k.regions_dirty = true;
  UT_CHECK(FaceQuery<C>(k, bvh).locate(test::pt<C>({1, 2, 3})).status == LocateStatus::RegionsDirty);
  k.regions_dirty = false;
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({9, 9, 9}), test::pid(9100)), EditCode::Ok);
  {
    const FaceQuery<C> fq(k, bvh);
    UT_CHECK(fq.stale() && fq.locate(test::pt<C>({1, 2, 3})).status == LocateStatus::Stale);
    UT_CHECK(fq.crossings(test::pt<C>({1, 2, 3}), test::pt<C>({9, 2, 3}), [](const Crossing &) {}) == QueryStatus::Stale);
  }
  bvh.build(k);
  UT_CHECK(FaceQuery<C>(k, bvh).locate(test::pt<C>({1, 2, 3})).status == LocateStatus::InRegion);
  /* no faces */
  Complex<C> empty;
  RegionReport rr;
  UT_CHECK(build_regions(empty, rr));
  FaceBvh<C> none;
  none.build(empty);
  const Located e = locate(empty, none, test::pt<C>({1, 2, 3}));
  UT_CHECK(e.status == LocateStatus::InRegion && e.region.i == 0);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_city<double>();
  test_city<float>();
  test_city<geom::Lattice>();
  test_curved_and_projected<double>();
  test_curved_and_projected<float>();
  test_curved_and_projected<geom::Lattice>();
  for (int scene = 0; scene < 2; scene++) {
    test_incomplete<double>(scene);
    test_incomplete<geom::Lattice>(scene);
  }
  test_inconsistent<double>();
  test_inconsistent<geom::Lattice>();
  test_status<double>();
  test_status<float>();
  test_status<geom::Lattice>();
  return ut_test_end();
}
