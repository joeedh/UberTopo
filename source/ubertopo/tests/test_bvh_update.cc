/* FaceBvh::update and Treelets::update (plan 2026-11-26-bvh-stage-b W11a,
 * §3.2, §4).
 *  - Random edits through the Editor on a city (vertices moved, faces killed
 *    and added, edges split, arcs set, undo and redo, lone vertices), at
 *    treelet sizes 8 and 96, double and Lattice. After each, the faces whose
 *    blocks changed (found by comparing with a fresh build) and some that
 *    didn't are given to update. Then a structural oracle: the sorted blocks,
 *    lo/hi, bad_faces() and block count equal a fresh build's;
 *    check_invariants; the map equals one refilled from the treelets; the tree
 *    is current. Every few steps all queries against a fresh tree. Splits,
 *    merges, drops, additions, refits and compactions must all happen.
 *  - The same edits at 1 band and at the default: the same trees, byte for
 *    byte, after every update.
 *  - Copies of the tree and the complex taken before updates answer as a
 *    fresh tree of the copied complex, also while another thread queries them
 *    during the updates, and after compaction.
 *  - Cases: a refused map; a global update and one over the threshold build
 *    in full; a lone vertex moved changes no block; a face losing and
 *    regaining T(f); a face moved far leaving its treelet; quality growing
 *    under scrambling moves, and degraded() following it. */

#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

#include "gen/buildings.h"
#include "litestl/util/task.h"
#include "support/bvh_compare.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/locate_oracle.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/regions.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using spatial::OwnerMap;
using test::grid_of;
using test::I3;

namespace {

constexpr BvhUpdateOptions kNoFull{false, 2.0}; /* never a full build: updates even of small complexes */

template <geom::CoordType C> using Blk = typename FaceBvh<C>::Block;

template <geom::CoordType C> bool by_face(const Blk<C> &a, const Blk<C> &b)
{
  return a.face != b.face ? a.face < b.face : a.tri[0] < b.tri[0];
}

template <geom::CoordType C> std::vector<Blk<C>> sorted_blocks(const FaceBvh<C> &b)
{
  std::vector<Blk<C>> v;
  b.for_each_block([&](const Blk<C> &x) { v.push_back(x); });
  std::sort(v.begin(), v.end(), by_face<C>);
  return v;
}

template <geom::CoordType C> bool same_blocks(std::vector<Blk<C>> a, std::vector<Blk<C>> b)
{
  std::sort(a.begin(), a.end(), by_face<C>);
  std::sort(b.begin(), b.end(), by_face<C>);
  return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(Blk<C>)) == 0);
}

template <geom::CoordType C> std::vector<Blk<C>> owner_blocks(const FaceBvh<C> &b, const OwnerMap &m, uint32_t f)
{
  litestl::util::Vector<Blk<C>> v;
  b.treelets().owner_blocks(f, m, v);
  return std::vector<Blk<C>>(v.begin(), v.end());
}

/* the faces whose blocks differ from a fresh build's */
template <geom::CoordType C> std::vector<uint32_t> changed_faces(const Complex<C> &k, const FaceBvh<C> &b, const OwnerMap &m)
{
  FaceBvh<C> f;
  OwnerMap fm;
  f.build(k, b.treelet_blocks(), fm);
  const uint32_t n = std::max(k.faces.capacity(), uint32_t(m.first.size()));
  std::vector<uint32_t> out;
  for (uint32_t o = 0; o < n; o++) {
    if (!same_blocks<C>(owner_blocks<C>(b, m, o), owner_blocks<C>(f, fm, o))) {
      out.push_back(o);
    }
  }
  return out;
}

/* the structural oracle: the number of differences from a fresh build */
template <geom::CoordType C> int oracle(const Complex<C> &k, const FaceBvh<C> &b, const OwnerMap &m)
{
  FaceBvh<C> f;
  f.build(k, b.treelet_blocks());
  int bad = 0;
  const auto x = sorted_blocks<C>(b), y = sorted_blocks<C>(f);
  bad += !(x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof(Blk<C>)) == 0));
  bad += b.lo() != f.lo() || b.hi() != f.hi() || b.bad_faces() != f.bad_faces() || b.block_count() != f.block_count();
  bad += b.treelets().check_invariants(b.treelet_blocks());
  OwnerMap m2;
  b.treelets().fill_map(m2, k.faces.capacity());
  bad += !m2.same_as(m);
  bad += !b.current(k);
  return bad;
}

/* ---- random edits ---- */

template <geom::CoordType C> uint32_t random_live(SplitMix64 &r, uint32_t cap, auto &&live)
{
  for (int tries = 0; cap && tries < 64; tries++) {
    const uint32_t i = uint32_t(r.below(cap));
    if (live(i)) {
      return i;
    }
  }
  return 0xffffffffu;
}

/* a loose triangle with a corner at grid point @p c; its face, or none */
template <geom::CoordType C> FaceRef add_triangle(Editor<C> &ed, const I3 &c, uint64_t &next_id)
{
  ed.begin("triangle");
  VertRef v[3];
  const I3 d[3] = {{0, 0, 0}, {6, 0, 0}, {0, 5, 3}};
  bool ok = true;
  for (int i = 0; i < 3 && ok; i++) {
    ok = ed.make_vertex(test::pt<C>({c[0] + d[i][0], c[1] + d[i][1], c[2] + d[i][2]}), test::pid(next_id++), &v[i]) ==
         EditCode::Ok;
  }
  for (int i = 0; i < 3 && ok; i++) {
    ok = ed.make_edge(v[i], v[(i + 1) % 3]) == EditCode::Ok;
  }
  const uint32_t sizes[1] = {3};
  FaceRef f;
  ok = ok && ed.make_face(v, sizes, test::pid(next_id++), 0, ident::kNoId, ident::kNoId, &f) == EditCode::Ok;
  return ed.commit() == EditCode::Ok && ok ? f : FaceRef();
}

/* the vertices of face @p f, once each */
template <geom::CoordType C> std::vector<uint32_t> face_verts(const Complex<C> &k, FaceRef f)
{
  std::vector<uint32_t> vs;
  k.for_each_loop(f, [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef c) { vs.push_back(k.start_vert(c).i); }); });
  std::sort(vs.begin(), vs.end());
  vs.erase(std::unique(vs.begin(), vs.end()), vs.end());
  return vs;
}

/* one random edit; returns its kind */
template <geom::CoordType C> int random_edit(Editor<C> &ed, SplitMix64 &r, uint64_t &next_id)
{
  Complex<C> &k = ed.complex();
  const int kind = int(r.below(9));
  const auto vlive = [&](uint32_t v) { return k.verts.live(v); };
  const auto flive = [&](uint32_t f) { return k.faces.live(f); };
  const auto elive = [&](uint32_t e) { return k.edges.live(e); };
  switch (kind) {
    case 0: { /* move a vertex a little (a building's: planarity often refuses) */
      const uint32_t v = random_live<C>(r, k.verts.capacity(), vlive);
      if (v != 0xffffffffu) {
        I3 g = grid_of<C>(k.pos(VertRef(v)));
        for (size_t i = 0; i < 3; i++) {
          g[i] += r.range(-3, 3);
        }
        (void)ed.set_position(VertRef(v), test::pt<C>(g));
      }
      break;
    }
    case 1: { /* move a loose triangle's corner, near or far */
      const uint32_t f = random_live<C>(r, k.faces.capacity(), flive);
      if (f != 0xffffffffu) {
        const std::vector<uint32_t> vs = face_verts<C>(k, FaceRef(f));
        if (vs.size() == 3) {
          const int64_t far = r.below(3) == 0 ? 400 : 4;
          I3 g = grid_of<C>(k.pos(VertRef(vs[size_t(r.below(3))])));
          for (size_t i = 0; i < 3; i++) {
            g[i] += r.range(-far, far);
          }
          (void)ed.set_position(VertRef(vs[0]), test::pt<C>(g));
        }
      }
      break;
    }
    case 2: { /* kill a face */
      const uint32_t f = random_live<C>(r, k.faces.capacity(), flive);
      if (f != 0xffffffffu) {
        (void)ed.kill_face(FaceRef(f));
      }
      break;
    }
    case 3: { /* split an edge at its middle, when that is a grid point */
      const uint32_t e = random_live<C>(r, k.edges.capacity(), elive);
      if (e != 0xffffffffu && k.edges.template get<".e.curve">()[e].none()) {
        const auto vs = k.edge_verts(EdgeRef(e));
        const I3 a = grid_of<C>(k.pos(vs[0])), b = grid_of<C>(k.pos(vs[1]));
        I3 m;
        bool ok = true;
        for (size_t i = 0; i < 3; i++) {
          ok = ok && (a[i] + b[i]) % 2 == 0;
          m[i] = (a[i] + b[i]) / 2;
        }
        if (ok) {
          (void)ed.split_edge(EdgeRef(e), test::pt<C>(m));
        }
      }
      break;
    }
    case 4: { /* an arc on an edge */
      const uint32_t e = random_live<C>(r, k.edges.capacity(), elive);
      if (e != 0xffffffffu) {
        const auto vs = k.edge_verts(EdgeRef(e));
        litestl::attr::PoolRef a;
        double s = 0;
        if (test::arc_carrier(ed, vs[0], vs[1], 0.2 + 0.1 * double(r.below(5)), &a, &s) == EditCode::Ok) {
          (void)ed.set_edge_curve(EdgeRef(e), a, 0, s);
        }
      }
      break;
    }
    case 5:
      (void)ed.undo();
      break;
    case 6:
      (void)ed.redo();
      break;
    case 7: { /* a new triangle somewhere */
      I3 c;
      for (size_t i = 0; i < 3; i++) {
        c[i] = r.range(-40, 400);
      }
      (void)add_triangle<C>(ed, c, next_id);
      break;
    }
    case 8: { /* a lone vertex, moved */
      VertRef v;
      if (ed.make_vertex(test::pt<C>({r.range(0, 300), r.range(0, 300), 900}), test::pid(next_id++), &v) == EditCode::Ok) {
        (void)ed.set_position(v, test::pt<C>({r.range(0, 300), r.range(0, 300), 901}));
      }
      break;
    }
  }
  return kind;
}

template <geom::CoordType C> struct City {
  test::Fixture<C> fx;
  Editor<C> ed;
  uint64_t next_id = 1u << 20;
  explicit City(uint64_t seed, int buildings) : ed(fx.k, &fx.j)
  {
    test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("bvh update")));
    test::gen::random_city(m, seed, buildings);
    BuildReport br;
    RegionReport rr;
    UT_CHECK(m.b.build(fx.k, br, m.policy) && build_regions(fx.k, rr));
    ed.options().validate = ValidateMode::None;
  }
};

/* the faces to give update: the changed ones, and a few that aren't */
template <geom::CoordType C>
std::vector<uint32_t> faces_to_give(const Complex<C> &k, const FaceBvh<C> &b, const OwnerMap &m, SplitMix64 &r)
{
  std::vector<uint32_t> f = changed_faces<C>(k, b, m);
  for (int i = 0; i < 3; i++) {
    f.push_back(uint32_t(r.below(k.faces.capacity() + 2)));
  }
  return f;
}

struct Stats {
  uint32_t updates = 0, unchanged = 0, splits = 0, merges = 0, dropped = 0, added = 0, refits = 0, compactions = 0,
           bad = 0;
};

template <geom::CoordType C> Stats test_random(uint32_t size, int steps)
{
  City<C> city(5, 10);
  Complex<C> &k = city.fx.k;
  FaceBvh<C> b;
  OwnerMap map;
  b.build(k, size, map);
  SplitMix64 r(size * 7 + 1);
  Stats st;
  int bad = oracle<C>(k, b, map), qbad = 0;
  for (int s = 0; s < steps; s++) {
    random_edit<C>(city.ed, r, city.next_id);
    const std::vector<uint32_t> f = faces_to_give<C>(k, b, map, r);
    const BvhUpdate u = b.update(k, std::span<const uint32_t>(f.data(), f.size()), map, kNoFull);
    bad += u.refused || u.full;
    st.updates++;
    st.unchanged += u.treelets.unchanged;
    st.splits += u.treelets.splits;
    st.merges += u.treelets.merges;
    st.dropped += u.treelets.dropped;
    st.added += u.treelets.added;
    st.refits += u.treelets.refit;
    st.compactions += u.treelets.compacted;
    bad += oracle<C>(k, b, map);
    if (s % 8 == 7) {
      FaceBvh<C> fresh;
      fresh.build(k, size);
      qbad += test::compare_queries<C>(k, fresh, b, uint64_t(s), 40);
    }
  }
  printf("  size %u: %u updates, %u faces unchanged, %u splits, %u merges, %u dropped, %u added, %u refits, %u "
         "compactions; %u faces, %u treelets, %u buffers; %d broken, %d queries differ\n",
         size, st.updates, st.unchanged, st.splits, st.merges, st.dropped, st.added, st.refits, st.compactions,
         k.faces.live_count(), b.treelets().treelet_count(), b.treelets().buffer_count(), bad, qbad);
  UT_CHECK(bad == 0 && qbad == 0);
  return st;
}

/* the same edits at one band and at the default: the same trees */
template <geom::CoordType C> void test_bands()
{
  City<C> a(9, 8), c(9, 8);
  FaceBvh<C> ba, bc;
  OwnerMap ma, mc;
  ba.build(a.fx.k, 8, ma);
  {
    litestl::task::ScopedBandCount one(1);
    bc.build(c.fx.k, 8, mc);
  }
  SplitMix64 ra(3), rc(3), sa(4), sc(4);
  int differ = !ba.same_as(bc);
  for (int s = 0; s < 40; s++) {
    random_edit<C>(a.ed, ra, a.next_id);
    random_edit<C>(c.ed, rc, c.next_id);
    const auto fa = faces_to_give<C>(a.fx.k, ba, ma, sa);
    const auto fc = faces_to_give<C>(c.fx.k, bc, mc, sc);
    ba.update(a.fx.k, std::span<const uint32_t>(fa.data(), fa.size()), ma, kNoFull);
    {
      litestl::task::ScopedBandCount one(1);
      bc.update(c.fx.k, std::span<const uint32_t>(fc.data(), fc.size()), mc, kNoFull);
    }
    differ += !ba.same_as(bc);
  }
  printf("  bands: %d of 41 trees differ\n", differ);
  UT_CHECK(differ == 0);
}

/* copies taken before updates answer for their complex */
template <geom::CoordType C> void test_copies()
{
  City<C> city(13, 10);
  Complex<C> &k = city.fx.k;
  FaceBvh<C> b;
  OwnerMap map;
  b.build(k, 96, map);
  SplitMix64 r(21);
  for (int s = 0; s < 6; s++) {
    random_edit<C>(city.ed, r, city.next_id);
    const auto f = faces_to_give<C>(k, b, map, r);
    b.update(k, std::span<const uint32_t>(f.data(), f.size()), map, kNoFull);
  }
  const Complex<C> kc = k;
  const FaceBvh<C> copy = b;
  FaceBvh<C> fresh;
  fresh.build(kc, 96);
  /* another thread queries the copy while this one updates the original */
  std::atomic<bool> stop{false};
  std::atomic<int> thread_bad{0}, rounds{0};
  std::thread t([&] {
    while (!stop.load()) {
      thread_bad += test::compare_queries<C>(kc, fresh, copy, uint64_t(rounds.load()), 10);
      rounds++;
    }
  });
  uint32_t compactions = 0;
  for (int s = 0; s < 60; s++) {
    random_edit<C>(city.ed, r, city.next_id);
    const auto f = faces_to_give<C>(k, b, map, r);
    compactions += b.update(k, std::span<const uint32_t>(f.data(), f.size()), map, kNoFull).treelets.compacted;
  }
  stop = true;
  t.join();
  const int after = test::compare_queries<C>(kc, fresh, copy, 99, 100);
  printf("  copies: %d rounds on another thread, %d differ; %d differ after %u compactions\n", rounds.load(),
         thread_bad.load(), after, compactions);
  UT_CHECK(thread_bad == 0 && after == 0 && rounds > 0 && compactions > 0 && copy.current(kc));
}

/* from an empty complex at treelet size 4: the first faces make the first
 * treelet, a far cluster splits it, killing that cluster drops its treelet,
 * and the next split reuses the freed ID */
template <geom::CoordType C> void test_empty()
{
  test::Fixture<C> fx;
  Complex<C> &k = fx.k;
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  uint64_t next_id = 1;
  FaceBvh<C> b;
  OwnerMap map;
  b.build(k, 4, map);
  UT_CHECK(b.empty() && oracle<C>(k, b, map) == 0);
  const auto add = [&](std::vector<uint32_t> &fs, const I3 &c) {
    const FaceRef f = add_triangle<C>(ed, c, next_id);
    UT_CHECK(!f.is_none());
    fs.push_back(f.i);
  };
  std::vector<uint32_t> near, far, more;
  for (int i = 0; i < 3; i++) {
    add(near, {10 * i, 0, 0});
  }
  const BvhUpdate u = b.update(k, std::span<const uint32_t>(near.data(), near.size()), map, kNoFull);
  UT_CHECK(!u.full && u.treelets.added == 1 && b.treelets().treelet_count() == 1 && oracle<C>(k, b, map) == 0);
  for (int i = 0; i < 3; i++) {
    add(far, {5000 + 10 * i, 0, 0});
  }
  const BvhUpdate v = b.update(k, std::span<const uint32_t>(far.data(), far.size()), map, kNoFull);
  UT_CHECK(v.treelets.splits == 1 && b.treelets().treelet_count() == 2 && oracle<C>(k, b, map) == 0);
  OwnerMap::Ids ids;
  map.get(far[0], ids);
  const uint32_t far_id = ids.size() == 1 ? ids[0] : 99;
  for (const uint32_t f : far) {
    EXPECT_EDIT(ed, ed.kill_face(FaceRef(f)), EditCode::Ok);
  }
  const BvhUpdate w = b.update(k, std::span<const uint32_t>(far.data(), far.size()), map, kNoFull);
  UT_CHECK(w.treelets.dropped == 1 && b.treelets().treelet_count() == 1 && b.treelets().entry(far_id).free() &&
           oracle<C>(k, b, map) == 0);
  for (int i = 0; i < 2; i++) {
    add(more, {10 * i, 20, 0});
  }
  const BvhUpdate x = b.update(k, std::span<const uint32_t>(more.data(), more.size()), map, kNoFull);
  UT_CHECK(x.treelets.splits == 1 && b.treelets().treelet_count() == 2 && b.treelets().id_count() == 2 &&
           !b.treelets().entry(far_id).free() && oracle<C>(k, b, map) == 0);
}

template <geom::CoordType C> void test_cases()
{
  City<C> city(17, 6);
  Complex<C> &k = city.fx.k;
  Editor<C> &ed = city.ed;
  FaceBvh<C> b;
  OwnerMap map;
  /* never built, then a map of another generation */
  {
    const uint32_t f[1] = {0};
    UT_CHECK(b.update(k, f, map).refused);
    b.build(k, 8, map);
    const OwnerMap old = map;
    EXPECT_EDIT(ed, ed.kill_face(FaceRef(0)), EditCode::Ok);
    UT_CHECK(!b.update(k, f, map, kNoFull).refused);
    OwnerMap stale = old;
    UT_CHECK(b.update(k, f, stale, kNoFull).refused && oracle<C>(k, b, map) == 0);
  }
  /* global, and over the threshold: full builds that refill the map */
  {
    const uint32_t f[1] = {1};
    BvhUpdateOptions g;
    g.global = true;
    UT_CHECK(b.update(k, f, map, g).full && oracle<C>(k, b, map) == 0);
    std::vector<uint32_t> many;
    for (uint32_t i = 0; i < k.faces.capacity() / 4; i++) {
      many.push_back(i);
    }
    UT_CHECK(b.update(k, std::span<const uint32_t>(many.data(), many.size()), map).full && oracle<C>(k, b, map) == 0);
  }
  /* a lone vertex moved: no face changes, the tree is current again */
  {
    VertRef v;
    EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({999, 999, 999}), test::pid(city.next_id++), &v), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_position(v, test::pt<C>({998, 999, 999})), EditCode::Ok);
    UT_CHECK(!b.current(k) && changed_faces<C>(k, b, map).empty());
    const uint32_t f[2] = {2, 3};
    const BvhUpdate u = b.update(k, f, map, kNoFull);
    UT_CHECK(u.treelets.unchanged == 2 && u.treelets.rebuilt == 0 && b.current(k) && oracle<C>(k, b, map) == 0);
  }
  /* a quad that loses T(f) when a corner crosses over, and regains it */
  {
    VertRef v[4];
    const I3 at[4] = {{500, 0, 0}, {508, 0, 0}, {508, 8, 0}, {500, 8, 0}};
    ed.begin("quad");
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>(at[i]), test::pid(city.next_id++), &v[i]), EditCode::Ok);
    }
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
    }
    const uint32_t sizes[1] = {4};
    FaceRef q;
    EXPECT_EDIT(ed, ed.make_face(v, sizes, test::pid(city.next_id++), 0, ident::kNoId, ident::kNoId, &q), EditCode::Ok);
    UT_CHECK(ed.commit() == EditCode::Ok);
    const uint32_t f[1] = {q.i};
    b.update(k, f, map, kNoFull);
    const uint32_t bad0 = b.bad_faces();
    EXPECT_EDIT(ed, ed.set_position(v[2], test::pt<C>({496, 8, 0})), EditCode::Ok); /* a bow tie */
    b.update(k, f, map, kNoFull);
    UT_CHECK(b.bad_faces() == bad0 + 1 && oracle<C>(k, b, map) == 0);
    EXPECT_EDIT(ed, ed.set_position(v[2], test::pt<C>({508, 8, 0})), EditCode::Ok);
    b.update(k, f, map, kNoFull);
    UT_CHECK(b.bad_faces() == bad0 && oracle<C>(k, b, map) == 0);
    /* moved far: it leaves its treelet */
    OwnerMap::Ids before, after;
    map.get(q.i, before);
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.set_position(v[i], test::pt<C>({at[i][0] - 2000, at[i][1] + 3000, at[i][2]})), EditCode::Ok);
    }
    b.update(k, f, map, kNoFull);
    map.get(q.i, after);
    UT_CHECK(after.size() == 1 && before.size() == 1 && after[0] != before[0] && oracle<C>(k, b, map) == 0);
  }
  /* scrambling: loose triangles in a cluster, then moved far apart one by
   * one; quality grows */
  {
    SplitMix64 r(77);
    std::vector<FaceRef> tris;
    for (int i = 0; i < 64; i++) {
      const FaceRef f = add_triangle<C>(ed, {700 + 7 * (i % 8), 7 * (i / 8), 50}, city.next_id);
      UT_CHECK(!f.is_none());
      tris.push_back(f);
    }
    b.build(k, 8, map);
    const double r0 = b.treelets().quality();
    for (const FaceRef f : tris) {
      const I3 d = {r.range(-3000, 3000), r.range(-3000, 3000), r.range(-300, 300)};
      for (const uint32_t v : face_verts<C>(k, f)) { /* a triangle stays planar */
        I3 g = grid_of<C>(k.pos(VertRef(v)));
        for (size_t i = 0; i < 3; i++) {
          g[i] += d[i];
        }
        EXPECT_EDIT(ed, ed.set_position(VertRef(v), test::pt<C>(g)), EditCode::Ok);
      }
      const auto fs = changed_faces<C>(k, b, map);
      b.update(k, std::span<const uint32_t>(fs.data(), fs.size()), map, kNoFull);
    }
    const double r1 = b.treelets().quality();
    printf("  quality: %.2f at build, %.2f after scrambling; degraded %d\n", r0, r1, int(b.degraded()));
    UT_CHECK(r1 > 1.5 * r0 && b.degraded() && oracle<C>(k, b, map) == 0);
    b.build(k, 8, map);
    UT_CHECK(!b.degraded());
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  /* every path, over the three runs */
  const Stats a = test_random<double>(8, 120), b = test_random<double>(96, 60), c = test_random<geom::Lattice>(8, 80);
  UT_CHECK(a.unchanged + b.unchanged + c.unchanged > 0 && a.splits + b.splits + c.splits > 0);
  UT_CHECK(a.refits + b.refits + c.refits > 0 && a.compactions + b.compactions + c.compactions > 0);
  UT_CHECK(a.merges + c.merges > 0 && a.dropped + c.dropped > 0);
  test_bands<double>();
  test_copies<double>();
  test_empty<double>();
  test_cases<double>();
  test_cases<geom::Lattice>();
  return ut_test_end();
}
