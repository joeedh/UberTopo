/* Ordered hits, spans, blocking and offset_to_side (plan 2026-11-24-bvh W7,
 * §4.8).
 *  - Oracle, independent of the tree and of how t is rounded: the crossings
 *    of every triangle by brute force (at q excluded), ordered by exact t, a
 *    ratio of integer determinants; regions from one SideWinding per region,
 *    at p, at q and, for double, in the middle of every stretch between
 *    crossings.
 *  - Models: the random city; a 2x2x2 room grid, whose eight rooms meet at
 *    one vertex (many crossings at one point, reordered into a trail); eight
 *    slanted tetrahedra around a vertex near 2^25, where determinants round
 *    and the t's of one point differ; sheets around one edge (ties by face
 *    ID); the projected terrain (one face crossed twice); grazing segments
 *    past sheets, a wall and a fence, at coordinates up to 2^25; a curved
 *    edge (no exact t there).
 *  - offset_to_side on faces, edges, corners and displaced points, to both
 *    sides; then transmission, reflection and grazing rays from there; thin
 *    walls.
 *  - first_blocking, any_blocking and spans agree with the ordered hits.
 *  - Statuses: WrongStart, NoStart, Inconsistent, Incomplete, Stale,
 *    RegionsDirty, OutOfRange; many threads. */

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

#include "gen/buildings.h"
#include "litestl/math/wideint.h"
#include "litestl/util/task.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/bigint_oracle.h"
#include "support/locate_oracle.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::BigInt;
using litestl::test::SplitMix64;
using test::grid_of;
using test::I3;
using test::Oracle;

namespace {

using HitVec = litestl::util::Vector<Hit, 16>;

/* det[b - a, c - a, x - a] on grid points, exactly */
BigInt det3(const I3 &a, const I3 &b, const I3 &c, const I3 &x)
{
  BigInt u[3], v[3], w[3];
  for (size_t i = 0; i < 3; i++) {
    u[i] = BigInt::from_i64(b[i] - a[i]);
    v[i] = BigInt::from_i64(c[i] - a[i]);
    w[i] = BigInt::from_i64(x[i] - a[i]);
  }
  return u[0] * (v[1] * w[2] - v[2] * w[1]) - u[1] * (v[0] * w[2] - v[2] * w[0]) + u[2] * (v[0] * w[1] - v[1] * w[0]);
}

/* t = n / d exactly, d > 0 */
struct ExactT {
  BigInt n, d = BigInt::from_i64(1);
};
int cmp(const ExactT &a, const ExactT &b)
{
  return (a.n * b.d).cmp(b.n * a.d);
}
/* |t - n / d| <= 2^-bits n / d, for t in (0, 1] */
bool close_to(double t, const ExactT &x, int bits)
{
  if (!(t > 0 && t <= 1)) {
    return false;
  }
  const int k = -BigInt::unit_exponent(t); /* t 2^k is an integer, k >= 52 */
  BigInt diff = BigInt::from_double_scaled(t, k) * x.d - x.n.shl(k);
  if (diff.sign() < 0) {
    diff = -diff;
  }
  return diff.shl(bits).cmp(x.n.shl(k)) <= 0;
}

struct Counts {
  int bad = 0, segments = 0, hits = 0, ties = 0, sampled = 0, nostart = 0, blocked = 0, twice = 0, wrong_start = 0;
};

using Key = std::tuple<uint32_t, uint32_t, int>; /* face, tri, side */

/* the crossings of [p, q) by brute force, with exact t if the model is on the
 * grid */
template <geom::CoordType C>
std::map<Key, ExactT> brute(const Oracle<C> &o, const geom::Point<C> &p, const geom::Point<C> &q, bool exact)
{
  std::map<Key, ExactT> out;
  const I3 pg = grid_of<C>(p), qg = grid_of<C>(q);
  for (const auto &[f, t, kind, sign, at_end] : o.crossings(p, q)) {
    if (kind != int(geom::SegTriKind::Cross) || at_end) {
      continue;
    }
    ExactT x;
    if (exact) {
      const auto &tri = o.tris[f][t];
      const I3 a = grid_of<C>(tri[0]), b = grid_of<C>(tri[1]), c = grid_of<C>(tri[2]);
      const BigInt vp = det3(a, b, c, pg), vq = det3(a, b, c, qg);
      x.n = vp;
      x.d = vp - vq;
      if (x.d.sign() < 0) {
        x.n = -x.n;
        x.d = -x.d;
      }
    }
    out[Key{f, t, sign > 0 ? 1 : 0}] = x;
  }
  return out;
}

FaceAction some_block(FaceRef f, int side)
{
  return (f.i + uint32_t(side)) % 3 == 0 ? FaceAction::Block : FaceAction::Pass;
}
FaceAction pass_all(FaceRef, int)
{
  return FaceAction::Pass;
}

/* first_blocking, any_blocking and spans against the ordered hits */
template <geom::CoordType C>
bool check_derived(const FaceQuery<C> &fq, const geom::Point<C> &p, const geom::Point<C> &q, const SegmentResult &r, const HitVec &hs, Counts &n)
{
  const Complex<C> &k = fq.complex();
  bool ok = true;
  uint32_t b = NONE;
  for (uint32_t i = 0; i < uint32_t(hs.size()) && b == NONE; i++) {
    b = some_block(hs[int(i)].face, hs[int(i)].side) == FaceAction::Block ? i : NONE;
  }
  n.blocked += b != NONE;
  const FirstBlocking fb = fq.first_blocking(p, q, RegionRef(), some_block);
  if (b != NONE) {
    ok = ok && fb.result.status == SegmentStatus::Blocked && fb.result.index == b && fb.hit.face == hs[int(b)].face &&
         fb.hit.tri == hs[int(b)].tri && fb.regions.size() == size_t(b) + 1;
    for (uint32_t i = 0; ok && i <= b; i++) {
      ok = fb.regions[int(i)] == hs[int(i)].before;
    }
  }
  else {
    ok = ok && fb.result.status == SegmentStatus::Ok && fb.regions.size() == hs.size() + 1;
    ok = ok && fb.regions[int(fb.regions.size()) - 1] == (hs.size() ? hs[int(hs.size()) - 1].after : r.start);
  }
  ok = ok && fq.any_blocking(p, q, some_block) == (b != NONE ? SegmentStatus::Blocked : SegmentStatus::Ok);
  ok = ok && fq.any_blocking(p, q, pass_all) == SegmentStatus::Ok;
  litestl::util::Vector<Span, 8> sp;
  const auto &ids = k.regions.template get<".id">();
  ok = ok && fq.spans(p, q, RegionRef(), pass_all, sp).status == SegmentStatus::Ok && sp.size() == hs.size() + 1;
  for (int i = 0; ok && i < int(sp.size()); i++) {
    const RegionRef want = i == 0 ? r.start : hs[i - 1].after;
    ok = sp[i].region == want && sp[i].region_id == ids[want.i] && sp[i].t0 == (i == 0 ? 0.0 : hs[i - 1].t) &&
         sp[i].t1 == (i + 1 < int(sp.size()) ? hs[i].t : 1.0) &&
         (i == 0 ? sp[i].entry_side == -1 : sp[i].entry == hs[i - 1].face && sp[i].entry_side == 1 - hs[i - 1].side);
  }
  const SegmentResult rb = fq.spans(p, q, RegionRef(), some_block, sp);
  if (b != NONE) {
    ok = ok && rb.status == SegmentStatus::Blocked && sp.size() == size_t(b) + 1 && sp.last().t1 == hs[int(b)].t;
  }
  else {
    ok = ok && rb.status == SegmentStatus::Ok && sp.size() == hs.size() + 1;
  }
  return ok;
}

/* ordered_hits of [p, q) against the oracle */
template <geom::CoordType C>
void check_hits(const Oracle<C> &o, const FaceQuery<C> &fq, const geom::Point<C> &p, const geom::Point<C> &q, bool exact, Counts &n)
{
  const Complex<C> &k = o.k;
  HitVec hs;
  const SegmentResult r = fq.ordered_hits(p, q, RegionRef(), hs);
  const std::map<Key, ExactT> want = brute<C>(o, p, q, exact);
  const bool p_on = !o.touching(p).empty(), q_on = !o.touching(q).empty();
  const I3 pg = grid_of<C>(p), qg = grid_of<C>(q);
  n.segments++;
  const auto fail = [&](const char *what) {
    n.bad++;
    fprintf(stderr, "  (%lld %lld %lld) -> (%lld %lld %lld): %s; status %s, %d hits, brute force %zu\n", (long long)pg[0],
            (long long)pg[1], (long long)pg[2], (long long)qg[0], (long long)qg[1], (long long)qg[2], what,
            segment_status_name(r.status), int(hs.size()), want.size());
  };
  if (r.status == SegmentStatus::NoStart) {
    n.nostart++;
    if (!(want.empty() && p_on && q_on)) {
      fail("NoStart");
    }
    return;
  }
  if (r.status != SegmentStatus::Ok) {
    fail("status");
    return;
  }
  /* the same crossings */
  std::vector<Key> got;
  for (const Hit &h : hs) {
    got.emplace_back(h.face.i, h.tri, int(h.side));
  }
  std::vector<Key> sorted = got;
  std::sort(sorted.begin(), sorted.end());
  std::vector<Key> wk;
  for (const auto &[key, t] : want) {
    wk.push_back(key);
  }
  if (sorted != wk) {
    fail("crossings");
    return;
  }
  n.hits += int(hs.size());
  /* the order, t, the chain */
  RegionRef cur = r.start;
  std::map<uint32_t, int> per_face;
  for (int i = 0; i < int(hs.size()); i++) {
    const Hit &h = hs[i];
    per_face[h.face.i]++;
    if (h.before != cur || h.before != k.region(h.face, h.side) || h.after != k.region(h.face, 1 - h.side)) {
      fail("chain");
      return;
    }
    cur = h.after;
    if (exact) {
      const ExactT &x = want.at(got[size_t(i)]);
      if (!close_to(h.t, x, 43)) { /* 2^-43 > hit_t_rel */
        fail("t");
        return;
      }
      if (i > 0) {
        const int c = cmp(want.at(got[size_t(i - 1)]), x);
        if (c > 0) {
          fail("order");
          return;
        }
        n.ties += c == 0;
      }
    }
    else if (i > 0 && h.t < hs[i - 1].t * (1 - hit_group_rel)) {
      fail("t order");
      return;
    }
  }
  for (const auto &[f, m] : per_face) {
    n.twice += m > 1;
  }
  if (!p_on && r.start.i != o.region(p)) {
    fail("start");
    return;
  }
  if (!q_on && cur.i != o.region(q)) {
    fail("end");
    return;
  }
  /* the middle of every stretch */
  if constexpr (std::is_same_v<C, double>) {
    for (int i = 0; i + 1 < int(hs.size()); i++) {
      const double t0 = hs[i].t, t1 = hs[i + 1].t;
      if (t1 - t0 < 1e-6) {
        continue;
      }
      const double tm = 0.5 * (t0 + t1);
      const geom::Point<C> s(p[0] + tm * (q[0] - p[0]), p[1] + tm * (q[1] - p[1]), p[2] + tm * (q[2] - p[2]));
      if (!o.touching(s).empty()) {
        continue;
      }
      n.sampled++;
      if (o.region(s) != hs[i].after.i) {
        fail("middle");
        return;
      }
    }
  }
  if (!check_derived<C>(fq, p, q, r, hs, n)) {
    fail("derived");
  }
  /* a wrong start is refused, the right one accepted */
  if (k.regions.live_count() > 1 && n.segments % 5 == 0) {
    uint32_t w = (r.start.i + 1) % k.regions.capacity();
    while (!k.regions.live(w)) {
      w = (w + 1) % k.regions.capacity();
    }
    HitVec h2;
    n.wrong_start++;
    if (fq.ordered_hits(p, q, RegionRef(w), h2).status != SegmentStatus::WrongStart ||
        fq.ordered_hits(p, q, r.start, h2).status != SegmentStatus::Ok || h2.size() != hs.size()) {
      fail("given start");
    }
  }
}

/* segments of every kind on a complex with built regions */
template <geom::CoordType C> Counts check_model(const Complex<C> &k, uint64_t seed, int n_segments, bool exact)
{
  using P = geom::Point<C>;
  Counts n;
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  SplitMix64 r(seed);
  std::vector<I3> verts, mids;
  k.verts.for_each_live([&](uint32_t v) { verts.push_back(grid_of<C>(k.pos(VertRef(v)))); });
  k.edges.for_each_live([&](uint32_t e) {
    const auto vs = k.edge_verts(EdgeRef(e));
    const I3 a = grid_of<C>(k.pos(vs[0])), b = grid_of<C>(k.pos(vs[1]));
    if ((a[0] + b[0]) % 2 == 0 && (a[1] + b[1]) % 2 == 0 && (a[2] + b[2]) % 2 == 0) {
      mids.push_back({(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2});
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
  const auto near_point = [&] {
    I3 g = pick(verts);
    for (size_t i = 0; i < 3; i++) {
      g[i] += r.range(-150, 150);
    }
    return g;
  };
  std::vector<std::pair<P, P>> segs;
  for (int i = 0; i < n_segments; i++) {
    const int kind = int(r.below(5));
    I3 a = kind == 4 ? pick(verts) : r.below(4) ? near_point() : random_point();
    I3 b = r.below(4) ? near_point() : random_point();
    if (kind == 1 || kind == 2) { /* through a vertex or an edge's midpoint: b = 2 m - a */
      const I3 m = pick(kind == 1 ? verts : mids);
      for (size_t j = 0; j < 3; j++) {
        b[j] = 2 * m[j] - a[j];
      }
    }
    segs.emplace_back(test::pt<C>(a), test::pt<C>(b));
  }
  for (const auto &[a, b] : segs) {
    check_hits<C>(o, fq, a, b, exact, n);
  }
  /* the same answers from many threads */
  std::vector<std::pair<SegmentResult, HitVec>> par(segs.size());
  litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, int(segs.size())), 8, [&](int, litestl::util::IndexRange ir) {
    for (const int i : ir) {
      par[size_t(i)].first = fq.ordered_hits(segs[size_t(i)].first, segs[size_t(i)].second, RegionRef(), par[size_t(i)].second);
    }
  });
  for (size_t i = 0; i < segs.size(); i++) {
    HitVec hs;
    const SegmentResult s = fq.ordered_hits(segs[i].first, segs[i].second, RegionRef(), hs);
    bool same = s.status == par[i].first.status && s.start == par[i].first.start && hs.size() == par[i].second.size();
    for (int j = 0; same && j < int(hs.size()); j++) {
      same = hs[j].face == par[i].second[j].face && hs[j].t == par[i].second[j].t;
    }
    n.bad += !same;
  }
  return n;
}

void print(const char *what, const Counts &n)
{
  printf("  %s: %d segments, %d hits, %d exact ties, %d middles, %d NoStart, %d blocked, %d faces crossed twice\n", what,
         n.segments, n.hits, n.ties, n.sampled, n.nostart, n.blocked, n.twice);
}

template <geom::CoordType C> void test_city()
{
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("spans")));
  test::gen::random_city(m, 23, 16);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  const Counts n = check_model<C>(k, 51, 700, true);
  print("city", n);
  UT_CHECK(n.bad == 0);
  UT_CHECK(n.hits > 2000 && n.ties > 100 && n.blocked > 200);
  UT_CHECK((!std::is_same_v<C, double>) || n.sampled > 1000);
}

/* eight rooms at one vertex; segments through it, through the edges where
 * four rooms meet, and from it */
template <geom::CoordType C> void test_room_corner()
{
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("corner")));
  test::gen::GridOpts g;
  g.nx = 2;
  g.ny = 2;
  g.floors = 2;
  test::gen::room_grid(m, {0, 0, 0}, g);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  SplitMix64 r(53);
  Counts n;
  const I3 centre = {400, 400, 300};
  const I3 edges[3] = {{400, 400, 150}, {400, 200, 300}, {200, 400, 300}};
  for (int i = 0; i < 1500; i++) {
    const I3 a = {r.range(-100, 900), r.range(-100, 900), r.range(-100, 700)};
    const int kind = int(r.below(5));
    const I3 m2 = kind < 2 ? centre : edges[r.below(3)];
    I3 b;
    for (size_t j = 0; j < 3; j++) {
      b[j] = 2 * m2[j] - a[j];
    }
    if (kind == 4) {
      check_hits<C>(o, fq, test::pt<C>(centre), test::pt<C>(a), true, n); /* from the vertex */
    }
    else {
      check_hits<C>(o, fq, test::pt<C>(a), test::pt<C>(b), true, n);
    }
  }
  print("room corner", n);
  UT_CHECK(n.bad == 0 && n.ties > 1500 && n.nostart == 0);
}

/* the projected terrain; a curved edge */
template <geom::CoordType C> void test_terrain_and_curve()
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
    const Counts n = check_model<C>(k, 57, 600, true);
    print("terrain", n);
    UT_CHECK(n.bad == 0 && n.hits > 500 && n.twice > 5);
  }
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
    Editor<C> ed(fx.k, &fx.j);
    ed.options().validate = ValidateMode::None;
    VertRef v[4];
    const int64_t xy[4][2] = {{64, 64}, {192, 64}, {192, 192}, {64, 192}};
    for (int i = 0; i < 4; i++) {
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
    const Counts n = check_model<C>(fx.k, 59, 400, false);
    print("curved edge", n);
    UT_CHECK(n.bad == 0 && n.hits > 300);
  }
}

/* nearly parallel to a wall, past sheets inside and a fence outside */
template <geom::CoordType C> void test_grazing()
{
  /* scaled by 32 where the coordinates allow: determinants of 2^75 round */
  const int64_t L = std::is_same_v<C, float> ? (int64_t(1) << 14) : (int64_t(1) << 20);
  const int64_t S = std::is_same_v<C, float> ? 1 : 32;
  const auto sc = [&](I3 v) {
    for (int64_t &x : v) {
      x *= S;
    }
    return v;
  };
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, sc({1000, L, 1000}));
  for (const int64_t x : {990, 995, 1005}) {
    g.face({{sc({x, 100, 100}), sc({x, L - 100, 100}), sc({x, L - 100, 900}), sc({x, 100, 900})}});
  }
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  SplitMix64 r(61);
  Counts n;
  for (int i = 0; i < 400; i++) {
    const int64_t dz = r.range(-3, 3);
    const I3 a = {S * 985 + r.range(0, 4 * S), S * 150 + r.range(0, 1000), S * 500 + r.range(-50, 50)};
    const I3 b = {S * 1006 + r.range(0, 3 * S), S * (L - 150) - r.range(0, 1000), a[2] + dz};
    check_hits<C>(o, fq, test::pt<C>(a), test::pt<C>(b), true, n);
    check_hits<C>(o, fq, test::pt<C>(b), test::pt<C>(a), true, n);
  }
  print("grazing", n);
  UT_CHECK(n.bad == 0 && n.hits >= 800 * 4);
}

/* eight tetrahedra around one vertex, slanted, at coordinates near 2^25:
 * determinants round, so the t's of one exact point differ and must be
 * grouped */
template <geom::CoordType C> void test_octahedron()
{
  const I3 o = {33554467, 25165843, 29360131};
  const I3 arm[6] = {{16777259, 1048583, -2097169}, {-16777289, -917513, 1572869}, {786433, 16777291, 1310719},
                     {-1179649, -16777319, -655357}, {2359297, -1441793, 16777333}, {-1966081, 1703939, -16777361}};
  I3 v[6];
  for (int i = 0; i < 6; i++) {
    for (size_t j = 0; j < 3; j++) {
      v[i][j] = o[j] + arm[i][j];
    }
  }
  test::GridBuilder<C> g;
  for (int a = 0; a < 6; a++) {
    for (int b = a + 1; b < 6; b++) {
      if (a / 2 != b / 2) {
        g.face({{o, v[a], v[b]}}); /* inner */
      }
    }
  }
  for (int x = 0; x < 2; x++) {
    for (int y = 2; y < 4; y++) {
      for (int z = 4; z < 6; z++) {
        g.face({{v[x], v[y], v[z]}}); /* outer */
      }
    }
  }
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr) && k.regions.live_count() == 9);
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> or_(k);
  const FaceQuery<C> fq(k, bvh);
  SplitMix64 r(71);
  Counts n;
  for (int i = 0; i < 1000; i++) {
    I3 p, q;
    const int kind = int(r.below(5));
    const int e = int(r.below(6));
    if (kind < 3) {
      for (size_t j = 0; j < 3; j++) {
        p[j] = o[j] + r.range(-12000000, 12000000);
      }
      for (size_t j = 0; j < 3; j++) {
        /* through o, through the middle of the edge from o, or anywhere */
        q[j] = kind == 0 ? 2 * o[j] - p[j] : kind == 1 ? 2 * o[j] + arm[e][j] - p[j] : o[j] + r.range(-20000000, 20000000);
      }
    }
    else {
      /* grazing inner face (o, A, B), at angles down to 2^-24: across it, or
       * through the middle of its edge from o to A */
      const int f2 = ((e / 2 + 1 + int(r.below(2))) % 3) * 2 + int(r.below(2));
      const int64_t m = int64_t(1) << r.range(0, 10);
      I3 nv;
      for (size_t j = 0; j < 3; j++) {
        nv[j] = r.range(-m, m);
      }
      const int64_t beta = r.range(1, 3);
      for (size_t j = 0; j < 3; j++) {
        if (kind == 3) {
          p[j] = o[j] + arm[e][j] * 3 / 10 + arm[f2][j] / 10 + nv[j];
          q[j] = o[j] + arm[e][j] / 10 + arm[f2][j] * 3 / 10 - nv[j];
        }
        else {
          p[j] = o[j] + arm[e][j] / 2 + arm[f2][j] * beta / 10 + nv[j];
          q[j] = 2 * o[j] + arm[e][j] - p[j]; /* through the middle of o-A */
        }
      }
    }
    check_hits<C>(or_, fq, test::pt<C>(p), test::pt<C>(q), true, n);
  }
  print("octahedron", n);
  UT_CHECK(n.bad == 0 && n.ties > 300);
}

/* sheets around one edge, all in region 0: crossings at one point chain in
 * any order, so they come by face ID */
template <geom::CoordType C> void test_sheet_fan()
{
  test::GridBuilder<C> g;
  const int64_t dirs[7][2] = {{100, 0}, {71, 71}, {0, 100}, {-71, 71}, {-100, 0}, {-50, -87}, {50, -87}};
  for (const auto &d : dirs) {
    g.face({{{0, 0, 0}, {d[0], d[1], 0}, {d[0], d[1], 100}, {0, 0, 100}}});
  }
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  SplitMix64 r(73);
  Counts n;
  int ordered = 0, bad_order = 0;
  for (int i = 0; i < 300; i++) {
    const int64_t x = r.range(-90, 90), y = r.range(-90, 90), z = r.range(10, 90), dz = r.range(-9, 9);
    const geom::Point<C> p = test::pt<C>({x, y, z + dz}), q = test::pt<C>({-x, -y, z - dz});
    check_hits<C>(o, fq, p, q, true, n);
    HitVec hs;
    UT_CHECK(fq.ordered_hits(p, q, RegionRef(), hs).status == SegmentStatus::Ok);
    for (int j = 1; j < int(hs.size()); j++) {
      if (hs[j].t == hs[j - 1].t) {
        ordered++;
        bad_order += !(hs[j - 1].face_id < hs[j].face_id || (hs[j - 1].face_id == hs[j].face_id && hs[j - 1].side < hs[j].side));
      }
    }
  }
  print("sheet fan", n);
  UT_CHECK(n.bad == 0 && bad_order == 0 && ordered > 300);
}

template <geom::CoordType C> uint32_t face_where(const Complex<C> &k, bool (*pred)(const I3 &))
{
  uint32_t out = NONE;
  k.faces.for_each_live([&](uint32_t f) {
    bool all = true;
    const CoedgeRef c0 = k.first_coedge(k.first_loop(FaceRef(f)));
    CoedgeRef c = c0;
    do {
      all = all && pred(grid_of<C>(k.pos(k.start_vert(c))));
      c = k.next(c);
    } while (c != c0);
    out = all && out == NONE ? f : out;
  });
  return out;
}

/* offset_to_side on the city's faces, edges and corners, and displaced
 * points; then rays from there */
template <geom::CoordType C> void test_offset()
{
  using P = geom::Point<C>;
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("offset")));
  test::gen::random_city(m, 29, 9);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  const double u = test::unit<C>(), maxd = 6 * u;
  SplitMix64 r(67);
  Counts n;
  int ok[4] = {0, 0, 0, 0}, tried[4] = {0, 0, 0, 0}, transmitted = 0, reflected = 0;
  std::vector<std::pair<uint32_t, I3>> at; /* (face, point, kind) */
  std::vector<int> kinds;
  k.faces.for_each_live([&](uint32_t f) {
    const CoedgeRef c0 = k.first_coedge(k.first_loop(FaceRef(f)));
    const CoedgeRef c2 = k.next(k.next(c0));
    const I3 a = grid_of<C>(k.pos(k.start_vert(c0))), b = grid_of<C>(k.pos(k.start_vert(k.next(c0)))),
             c = grid_of<C>(k.pos(k.start_vert(c2)));
    if ((a[0] + c[0]) % 2 == 0 && (a[1] + c[1]) % 2 == 0 && (a[2] + c[2]) % 2 == 0) {
      const I3 mid = {(a[0] + c[0]) / 2, (a[1] + c[1]) / 2, (a[2] + c[2]) / 2};
      const std::vector<uint32_t> on = o.touching(test::pt<C>(mid));
      if (on.size() == 1 && on[0] == f) { /* not in a hole */
        at.emplace_back(f, mid);
        kinds.push_back(0);
        /* displaced either way along the axis of the face's normal */
        I3 d = mid;
        int axis = 0;
        for (int i = 0; i < 3; i++) {
          axis = a[size_t(i)] == b[size_t(i)] && b[size_t(i)] == c[size_t(i)] ? i : axis;
        }
        d[size_t(axis)] += r.coin() ? 1 : -1;
        at.emplace_back(f, d);
        kinds.push_back(3);
      }
    }
    if ((a[0] + b[0]) % 2 == 0 && (a[1] + b[1]) % 2 == 0 && (a[2] + b[2]) % 2 == 0) {
      at.emplace_back(f, I3{(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2});
      kinds.push_back(1);
    }
    at.emplace_back(f, a);
    kinds.push_back(2);
  });
  for (size_t i = 0; i < at.size(); i++) {
    const FaceRef f(at[i].first);
    const P p = test::pt<C>(at[i].second);
    for (int s = 0; s < 2; s++) {
      P out;
      tried[kinds[i]]++;
      const OffsetStatus st = fq.offset_to_side(f, s, p, maxd, out);
      if (st == OffsetStatus::BadStart) {
        continue;
      }
      double dist = 0;
      for (int j = 0; j < 3; j++) {
        dist = std::max(dist, std::abs(geom::CoordTraits<C>::to_double(out[j]) - geom::CoordTraits<C>::to_double(p[j])));
      }
      if (st != OffsetStatus::Ok || !o.touching(out).empty() || o.region(out) != k.region(f, uint32_t(s)).i || dist > maxd) {
        n.bad++;
        fprintf(stderr, "  offset_to_side: status %d, region %u, want %u\n", int(st), o.region(out), k.region(f, uint32_t(s)).i);
        continue;
      }
      ok[kinds[i]]++;
      if (kinds[i] != 0 || n.segments > 3000) {
        continue;
      }
      /* through f, away from it, and grazing along it */
      const I3 g = at[i].second;
      int axis = 0;
      const geom::Point<C> pa = o.tris[f.i][0][0], pb = o.tris[f.i][0][1], pc = o.tris[f.i][0][2];
      const I3 ga = grid_of<C>(pa), gb = grid_of<C>(pb), gc = grid_of<C>(pc);
      for (int j = 0; j < 3; j++) {
        axis = ga[size_t(j)] == gb[size_t(j)] && gb[size_t(j)] == gc[size_t(j)] ? j : axis;
      }
      /* side s along the axis: side 0 is where the normal points */
      const int64_t nx = (gb[size_t((axis + 1) % 3)] - ga[size_t((axis + 1) % 3)]) * (gc[size_t((axis + 2) % 3)] - ga[size_t((axis + 2) % 3)]) -
                         (gb[size_t((axis + 2) % 3)] - ga[size_t((axis + 2) % 3)]) * (gc[size_t((axis + 1) % 3)] - ga[size_t((axis + 1) % 3)]);
      const int dir = (s == 0 ? 1 : -1) * (nx > 0 ? 1 : -1);
      I3 through = g, away = g, graze = g;
      through[size_t(axis)] -= dir * int64_t(r.range(30, 300));
      through[size_t((axis + 1) % 3)] += r.range(-20, 20);
      away[size_t(axis)] += dir * int64_t(r.range(30, 300));
      away[size_t((axis + 2) % 3)] += r.range(-20, 20);
      graze[size_t((axis + 1) % 3)] += r.coin() ? 3000 : -3000;
      graze[size_t(axis)] += dir * int64_t(r.range(1, 3));
      const RegionRef want = k.region(f, uint32_t(s));
      for (int ray = 0; ray < 3; ray++) {
        const P q = test::pt<C>(ray == 0 ? through : ray == 1 ? away : graze);
        HitVec hs;
        const SegmentResult sr = fq.ordered_hits(out, q, want, hs);
        if (sr.status != SegmentStatus::Ok || sr.start != want) {
          n.bad++;
          fprintf(stderr, "  ray %d from an offset point: %s\n", ray, segment_status_name(sr.status));
          continue;
        }
        check_hits<C>(o, fq, out, q, std::is_same_v<C, geom::Lattice>, n);
        if (ray == 0) {
          transmitted += hs.size() && hs[0].face == f && hs[0].before == want;
          n.bad += !(hs.size() && hs[0].face == f);
        }
        if (ray == 1) {
          bool crossed = false;
          for (const Hit &h : hs) {
            crossed = crossed || h.face == f;
          }
          reflected += !crossed;
          n.bad += crossed;
        }
      }
    }
  }
  printf("  offset_to_side: faces %d/%d, edges %d/%d, corners %d/%d, displaced %d/%d; %d through, %d away\n", ok[0],
         tried[0], ok[1], tried[1], ok[2], tried[2], ok[3], tried[3], transmitted, reflected);
  print("rays from offset points", n);
  UT_CHECK(n.bad == 0);
  UT_CHECK(ok[0] == tried[0] && ok[3] == tried[3] && ok[1] > tried[1] / 3 && ok[2] > tried[2] / 5);
  UT_CHECK(transmitted > 100 && reflected > 100);
}

/* a slab 2 thick: the side inside it is within reach; 1 thick, the lattice
 * has no point inside */
template <geom::CoordType C> void test_thin_wall()
{
  for (const int64_t th : {2, 1}) {
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {100, 100, th});
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
    FaceBvh<C> bvh;
    bvh.build(k);
    const FaceQuery<C> fq(k, bvh);
    const uint32_t top = face_where<C>(k, +[](const I3 &v) { return v[2] != 0; });
    UT_CHECK(top != NONE);
    const uint32_t in = k.region(FaceRef(top), 0).i != 0 ? 0 : 1;
    const double u = test::unit<C>();
    geom::Point<C> out;
    const geom::Point<C> p = test::pt<C>({50, 50, th});
    const OffsetStatus st = fq.offset_to_side(FaceRef(top), int(in), p, 4 * u, out);
    const double z = geom::CoordTraits<C>::to_double(out[2]) / u;
    if (std::is_same_v<C, geom::Lattice> && th == 1) {
      UT_CHECK(st == OffsetStatus::BadStart);
    }
    else {
      UT_CHECK(st == OffsetStatus::Ok && z > 0 && z < double(th) && out[0] == p[0] && out[1] == p[1]);
    }
    UT_CHECK(fq.offset_to_side(FaceRef(top), int(1 - in), p, 4 * u, out) == OffsetStatus::Ok &&
             geom::CoordTraits<C>::to_double(out[2]) / u > double(th));
    /* not at the face */
    UT_CHECK(fq.offset_to_side(FaceRef(top), int(in), test::pt<C>({50, 50, th + 10}), 4 * u, out) == OffsetStatus::BadStart);
    /* beside the slab, in the top face's plane: moved strictly above it */
    UT_CHECK(fq.offset_to_side(FaceRef(top), int(1 - in), test::pt<C>({101, 50, th}), 4 * u, out) == OffsetStatus::Ok &&
             geom::CoordTraits<C>::to_double(out[2]) / u > double(th));
    /* below the floor at z = 0: the smallest step keeps the coordinate in
     * the predicates' exact domain (not a subnormal), so a ray up from
     * there crosses the floor */
    const uint32_t floor = face_where<C>(k, +[](const I3 &v) { return v[2] == 0; });
    const uint32_t below = k.region(FaceRef(floor), 0).i == 0 ? 0 : 1;
    UT_CHECK(fq.offset_to_side(FaceRef(floor), int(below), test::pt<C>({50, 50, 0}), 4 * u, out) == OffsetStatus::Ok);
    const double zb = geom::CoordTraits<C>::to_double(out[2]);
    UT_CHECK(zb < 0 && (std::is_same_v<C, geom::Lattice> || zb == -0x1.0p-149));
    HitVec hs;
    const SegmentResult r = fq.ordered_hits(out, test::pt<C>({50, 50, th + 5}), RegionRef(0), hs);
    UT_CHECK(r.status == SegmentStatus::Ok && hs.size() == 2 && hs[0].face.i == floor && hs[1].face == FaceRef(top));
  }
}

/* WrongStart, NoStart, Inconsistent, Stale, RegionsDirty, OutOfRange, and
 * Incomplete */
template <geom::CoordType C> void test_status()
{
  using P = geom::Point<C>;
  test::Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {4, 4, 4}));
  Complex<C> &k = fx.k;
  FaceBvh<C> bvh;
  bvh.build(k);
  HitVec hs;
  {
    const FaceQuery<C> fq(k, bvh);
    const P a = test::pt<C>({1, 2, 2}), b = test::pt<C>({9, 2, 2});
    SegmentResult r = fq.ordered_hits(a, b, RegionRef(), hs);
    const RegionRef box = r.start;
    UT_CHECK(r.status == SegmentStatus::Ok && box.i != 0 && hs.size() == 1 && hs[0].before == box && hs[0].after.i == 0);
    UT_CHECK(std::abs(hs[0].t - 3.0 / 8.0) < 1e-15 && hs[0].side == 1 && hs[0].normal[0] == 1.0);
    UT_CHECK(fq.ordered_hits(a, b, RegionRef(0), hs).status == SegmentStatus::WrongStart && hs.size() == 0);
    /* in the top face's plane, both ends on it: nothing decides */
    const P c = test::pt<C>({1, 1, 4}), d = test::pt<C>({3, 2, 4});
    UT_CHECK(fq.ordered_hits(c, d, RegionRef(), hs).status == SegmentStatus::NoStart);
    r = fq.ordered_hits(c, d, box, hs);
    UT_CHECK(r.status == SegmentStatus::Ok && r.start == box && hs.size() == 0);
    /* ending on the face, from either side: left out */
    UT_CHECK(fq.ordered_hits(a, test::pt<C>({4, 2, 2}), RegionRef(), hs).status == SegmentStatus::Ok && hs.size() == 0);
    UT_CHECK(fq.ordered_hits(b, test::pt<C>({4, 2, 2}), RegionRef(), hs).status == SegmentStatus::Ok && hs.size() == 0);
    /* from the face: the first crossing decides */
    r = fq.ordered_hits(test::pt<C>({4, 2, 2}), test::pt<C>({-3, 2, 2}), RegionRef(), hs);
    UT_CHECK(r.status == SegmentStatus::Ok && r.start == box && hs.size() == 1 && hs[0].after.i == 0);
    /* OutOfRange */
    if constexpr (std::is_same_v<C, geom::Lattice>) {
      const P far(geom::Lattice(int64_t(1) << 31), geom::Lattice(0), geom::Lattice(0));
      UT_CHECK(fq.ordered_hits(a, far, RegionRef(), hs).status == SegmentStatus::OutOfRange);
      UT_CHECK(fq.any_blocking(a, far, pass_all) == SegmentStatus::OutOfRange);
    }
    else {
      const P far(C(INFINITY), C(0), C(0));
      UT_CHECK(fq.ordered_hits(a, far, RegionRef(), hs).status == SegmentStatus::OutOfRange);
    }
  }
  k.regions_dirty = true;
  {
    const FaceQuery<C> fq(k, bvh);
    const P a = test::pt<C>({1, 2, 2}), b = test::pt<C>({9, 2, 2});
    UT_CHECK(fq.ordered_hits(a, b, RegionRef(), hs).status == SegmentStatus::RegionsDirty);
    UT_CHECK(fq.any_blocking(a, b, some_block) != SegmentStatus::RegionsDirty);
    geom::Point<C> out;
    UT_CHECK(fq.offset_to_side(FaceRef(0), 0, a, 1.0, out) == OffsetStatus::RegionsDirty);
  }
  k.regions_dirty = false;
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({9, 9, 9}), test::pid(9200)), EditCode::Ok);
  {
    const FaceQuery<C> fq(k, bvh);
    UT_CHECK(fq.ordered_hits(test::pt<C>({1, 2, 2}), test::pt<C>({9, 2, 2}), RegionRef(), hs).status == SegmentStatus::Stale);
    UT_CHECK(fq.any_blocking(test::pt<C>({1, 2, 2}), test::pt<C>({9, 2, 2}), pass_all) == SegmentStatus::Stale);
    geom::Point<C> out;
    UT_CHECK(fq.offset_to_side(FaceRef(0), 0, test::pt<C>({1, 2, 2}), 1.0, out) == OffsetStatus::Stale);
  }

  /* Inconsistent: two boxes, the side of their shared wall facing the first
   * relabelled as the outside */
  {
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {4, 4, 4});
    g.box({4, 0, 0}, {8, 4, 4});
    Complex<C> k2;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(g.b.build(k2, br) && build_regions(k2, rr));
    FaceBvh<C> b2;
    b2.build(k2);
    const P a = test::pt<C>({-2, 2, 2}), b = test::pt<C>({10, 2, 2});
    {
      const FaceQuery<C> fq(k2, b2);
      UT_CHECK(fq.ordered_hits(a, b, RegionRef(), hs).status == SegmentStatus::Ok && hs.size() == 3);
    }
    const uint32_t wall = face_where<C>(k2, +[](const I3 &v) { return v[0] == 4; });
    UT_CHECK(wall != NONE);
    const RegionRef first = locate(k2, b2, test::pt<C>({2, 2, 2})).region;
    auto &fr = k2.faces.template get<".f.region">();
    U32x2 rs = fr[wall];
    rs[rs[0] == first.i ? 0 : 1] = 0;
    fr.set(wall, rs);
    const FaceQuery<C> fq(k2, b2);
    const SegmentResult r = fq.ordered_hits(a, b, RegionRef(), hs);
    UT_CHECK(r.status == SegmentStatus::Inconsistent && r.index == 1 && hs.size() == 0);
    litestl::util::Vector<Span, 8> sp;
    UT_CHECK(fq.spans(a, b, RegionRef(), pass_all, sp).status == SegmentStatus::Inconsistent && sp.size() == 0);
  }

  /* Incomplete: a star has no T(f) */
  {
    test::GridBuilder<C> g;
    g.face({{{59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}, {0, 100, 0}}});
    g.box({200, 0, 0}, {300, 100, 100});
    Complex<C> k3;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(g.b.build(k3, br) && build_regions(k3, rr));
    FaceBvh<C> b3;
    b3.build(k3);
    const FaceQuery<C> fq(k3, b3);
    const P a = test::pt<C>({0, 0, 10}), b = test::pt<C>({0, 0, -10});
    UT_CHECK(fq.ordered_hits(a, b, RegionRef(), hs).status == SegmentStatus::Incomplete);
    UT_CHECK(fq.any_blocking(a, b, pass_all) == SegmentStatus::Incomplete);
    const uint32_t star = face_where<C>(k3, +[](const I3 &v) { return v[2] == 0 && v[0] < 200; });
    geom::Point<C> out;
    UT_CHECK(star != NONE && fq.offset_to_side(FaceRef(star), 0, test::pt<C>({0, 0, 0}), 4.0, out) == OffsetStatus::Incomplete);
    /* beside the star, through the box */
    UT_CHECK(fq.ordered_hits(test::pt<C>({250, 50, 150}), test::pt<C>({250, 50, -50}), RegionRef(), hs).status ==
                 SegmentStatus::Ok &&
             hs.size() == 2);
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_city<double>();
  test_city<float>();
  test_city<geom::Lattice>();
  test_room_corner<double>();
  test_room_corner<geom::Lattice>();
  test_terrain_and_curve<double>();
  test_terrain_and_curve<geom::Lattice>();
  test_octahedron<double>();
  test_octahedron<geom::Lattice>();
  test_sheet_fan<double>();
  test_sheet_fan<float>();
  test_sheet_fan<geom::Lattice>();
  test_grazing<double>();
  test_grazing<float>();
  test_grazing<geom::Lattice>();
  test_offset<double>();
  test_offset<geom::Lattice>();
  test_thin_wall<double>();
  test_thin_wall<float>();
  test_thin_wall<geom::Lattice>();
  test_status<double>();
  test_status<float>();
  test_status<geom::Lattice>();
  return ut_test_end();
}
