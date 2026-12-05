/* TessCache's shared-cache extras (plan 2026-12-02-uv-generation §4.3, W1b):
 *  - refresh(k): the first refresh builds, bit for bit as build() does, at
 *    any band count; with nothing changed it does nothing; a vertex moved
 *    triangulates and reports exactly the faces at it;
 *  - a face deleted and made again over the same edges with new coedge rows
 *    is reported, with its new coedge map (Spatial's key, without coedge
 *    rows, would miss it);
 *  - curves: an edit that interns a new curve doesn't drop the keys and
 *    flattens one edge; a collect that frees a slot a later intern reuses
 *    drops them, and so does a tolerance change; moving an arc's end vertex
 *    onto its last flattening point flattens the arc again (the drop rule);
 *  - changed_since: two readers at different generations get independent,
 *    exact answers, with new and deleted faces, against snapshots; every
 *    "all" trigger that exists at this layer answers "all": the first
 *    build, build(), an update or refresh that builds, drop(), compact(), an
 *    update that compacts, a collect or tolerance drop, a generation from
 *    the future; an ordinary update, refresh and undo answer exact lists.
 *    The editor's triggers (Global marks, rebuild_if_used,
 *    invalidate/check_index_stamp) are W1c's EditTess, which reaches them
 *    through build() and drop(), both tested here;
 *  - update() and refresh() mixed, and a copy (which has no keys) refreshed;
 *  - update()'s keys (W1c): a row given again whose key is unchanged isn't
 *    triangulated; a row refresh wrote since isn't skipped on its old key,
 *    even when the complex is back to that key; curve edits, a collect that
 *    reuses a curve's slot and a tolerance change through update() match a
 *    fresh build;
 *  - the box and the area-weighted normal of every entry (check_cache), and
 *    a moved face's box moves with it. */

#include <algorithm>
#include <cstdint>
#include <cstring>

#include "litestl/util/task.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "support/tess_cache_check.h"
#include "support/tess_cache_fixtures.h"
#include "support/terrain_sheet.h"
#include "ubertopo/topo/tess_cache.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::all_rows;
using test::build_model;
using test::faces_at;
using test::same_face;
using test::sp;
namespace util = litestl::util;

namespace {

bool same_list(const util::Vector<uint32_t> &a, const util::Vector<uint32_t> &b)
{
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin());
}

bool contains(const util::Vector<uint32_t> &a, uint32_t x)
{
  return std::find(a.begin(), a.end(), x) != a.end();
}

void print_list(const char *what, const util::Vector<uint32_t> &a)
{
  fprintf(stderr, "  %s:", what);
  for (const uint32_t x : a) {
    fprintf(stderr, " %u", x);
  }
  fprintf(stderr, "\n");
}

/* a freshly built cache has the same entries */
template <geom::CoordType C> bool matches_fresh(const Complex<C> &k, const TessCache<C> &tc)
{
  TessCache<C> fresh;
  fresh.build(k);
  return tc.same_entries(fresh) && test::check_cache<C>(k, tc) == 0;
}

/* moves vertex @p v by @p d along x, writing the column */
template <geom::CoordType C> void nudge(Complex<C> &k, VertRef v, int64_t d)
{
  auto p = k.pos(v);
  p[0] = p[0] + test::pt<C>({d, 0, 0})[0];
  k.verts.template get<"pos">().set(v.i, p);
}

/* ---- the first refresh, and nothing changed ---- */

template <geom::CoordType C> void check_first(const Complex<C> &k)
{
  TessCache<C> tc;
  const TessRefresh r = tc.refresh(k);
  UT_CHECK(r.full && !r.dropped && r.rebuilt.size() == 0 && r.changed.size() == 0 && tc.built() && tc.current(k));
  TessCache<C> b;
  b.build(k);
  UT_CHECK(tc.same_as(b));
  UT_CHECK(test::check_cache<C>(k, tc) == 0);
  const uint64_t g = tc.generation();
  const TessRefresh r2 = tc.refresh(k);
  UT_CHECK(!r2.full && r2.rebuilt.size() == 0 && r2.changed.size() == 0 && r2.flattened == 0);
  UT_CHECK(tc.generation() == g && tc.same_as(b));
}

template <geom::CoordType C> void test_first()
{
  for (int model = 0; model < 2; model++) {
    Complex<C> k;
    UT_CHECK(build_model<C>(k, model));
    check_first<C>(k);
  }
  test::Fixture<C> fx;
  test::Strip st;
  UT_CHECK(test::build_strip<C>(fx, &st));
  check_first<C>(fx.k);
}

/* ---- a vertex moved: exactly the faces at it ---- */

template <geom::CoordType C> void test_drag()
{
  for (int model = 0; model < 2; model++) {
    Complex<C> k;
    UT_CHECK(build_model<C>(k, model));
    TessCache<C> tc;
    tc.refresh(k);
    SplitMix64 r(29 + uint64_t(model));
    for (int step = 0; step < 10; step++) {
      const TessCache<C> old = tc;
      const VertRef v(uint32_t(r.below(k.verts.capacity())));
      const util::Vector<uint32_t> at = faces_at<C>(k, v);
      nudge<C>(k, v, 1 + step);
      const uint64_t g = tc.generation();
      const TessRefresh rf = tc.refresh(k);
      UT_CHECK(!rf.full && same_list(rf.rebuilt, at) && same_list(rf.changed, at) && rf.flattened == 0);
      UT_CHECK(matches_fresh<C>(k, tc) && tc.current(k));
      int bad = 0;
      for (uint32_t f = 0; f < tc.rows(); f++) {
        const bool moved = contains(at, f);
        bad += moved == same_face<C>(tc, old, f);
        bad += tc.generation(f) != (moved ? g + 1 : old.generation(f));
      }
      UT_CHECK(bad == 0 && tc.generation() == (at.size() ? g + 1 : g));
      /* the box moved with the faces: it holds v where it is now */
      for (const uint32_t f : at) {
        const TessFace<C> e = tc.face(f);
        for (int ax = 0; ax < 3; ax++) {
          UT_CHECK(geom::CoordTraits<C>::compare(e.box_min, k.pos(v), ax) <= 0 &&
                   geom::CoordTraits<C>::compare(k.pos(v), e.box_max, ax) <= 0);
        }
      }
    }
  }
}

/* ---- a face made again with new coedge rows ---- */

void test_remade()
{
  using C = double;
  test::Fixture<C> fx;
  test::Strip st;
  UT_CHECK(test::build_strip<C>(fx, &st));
  Complex<C> &k = fx.k;
  TessCache<C> tc;
  tc.refresh(k);
  const TessCache<C> before = tc;
  const uint64_t g0 = tc.generation();
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  /* the strip goes; a box edge split takes its freed coedge rows; the strip
   * comes back in the same face row over the same edges */
  EXPECT_EDIT(ed, ed.kill_face(st.face), EditCode::Ok);
  const EdgeRef be = fx.edge_between({0, 0, 0}, {256, 0, 0});
  UT_CHECK(be.i != NONE);
  EXPECT_EDIT(ed, ed.split_edge(be, test::pt<C>({128, 0, 0})), EditCode::Ok);
  const uint32_t sizes[1] = {4};
  FaceRef again;
  EXPECT_EDIT(ed, ed.make_face(st.v, sizes, test::pid(7901), 0, ident::kNoId, ident::kNoId, &again), EditCode::Ok);
  UT_CHECK(again == st.face);
  const TessFace<C> a = before.face(st.face.i);
  const TessRefresh r = tc.refresh(k);
  const TessFace<C> b = tc.face(st.face.i);
  /* what Spatial's key reads is unchanged: positions and loops */
  UT_CHECK(a.pts.size() == b.pts.size() && memcmp(a.pts.data(), b.pts.data(), a.pts.size_bytes()) == 0);
  UT_CHECK(a.loop_off.size() == b.loop_off.size() &&
           memcmp(a.loop_off.data(), b.loop_off.data(), a.loop_off.size_bytes()) == 0);
  /* the coedge rows aren't, and the face is reported with its new map */
  UT_CHECK(a.coedges.size() == b.coedges.size() && memcmp(a.coedges.data(), b.coedges.data(), a.coedges.size_bytes()) != 0);
  UT_CHECK(contains(r.rebuilt, st.face.i) && contains(r.changed, st.face.i));
  UT_CHECK(matches_fresh<C>(k, tc));
  const TessChanges ch = tc.changed_since(g0);
  UT_CHECK(!ch.all && contains(ch.changed, st.face.i) && !contains(ch.added, st.face.i));
}

/* ---- readers ---- */

/* changed_since(@p since) against a snapshot of the cache taken at @p since:
 * every row whose entry differs is listed, as changed (an entry then and now,
 * the row not made again since), added (no entry then, or made again since)
 * or deleted (none now); rows with the same entry aren't listed. */
template <geom::CoordType C> int check_changes(const TessCache<C> &snap, const TessCache<C> &tc, uint64_t since)
{
  const TessChanges ch = tc.changed_since(since);
  int bad = ch.all || ch.generation != tc.generation();
  util::Vector<uint32_t> changed, added, deleted;
  for (uint32_t f = 0; f < std::max(snap.rows(), tc.rows()); f++) {
    const bool had = snap.status(f) != TessFaceStatus::Unbuilt, has = tc.status(f) != TessFaceStatus::Unbuilt;
    if (had && has && !same_face<C>(snap, tc, f)) {
      (tc.born(f) > since ? added : changed).append(f);
    }
    else if (!had && has) {
      added.append(f);
    }
    else if (had && !has) {
      deleted.append(f);
    }
  }
  bad += !same_list(ch.changed, changed) || !same_list(ch.added, added) || !same_list(ch.deleted, deleted);
  if (bad) {
    print_list("changed", ch.changed);
    print_list("want", changed);
    print_list("added", ch.added);
    print_list("want", added);
    print_list("deleted", ch.deleted);
    print_list("want", deleted);
  }
  /* reading again gives the same answer: nothing is consumed */
  const TessChanges again = tc.changed_since(since);
  bad += !same_list(again.changed, ch.changed) || !same_list(again.added, ch.added) ||
         !same_list(again.deleted, ch.deleted);
  return bad;
}

void test_readers()
{
  using C = double;
  test::Fixture<C> fx;
  test::GridBuilder<C> gb;
  gb.box({0, 0, 0}, {8, 8, 8});
  gb.box({8, 0, 0}, {16, 8, 8});
  BuildReport br;
  RegionReport rr;
  UT_CHECK(gb.b.build(fx.k, br) && build_regions(fx.k, rr));
  Complex<C> &k = fx.k;
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  TessCache<C> tc;
  tc.refresh(k);
  /* reader 1 reads here */
  const TessCache<C> s1 = tc;
  const uint64_t g1 = tc.generation();
  /* an edge of the second box split: the two faces on it change */
  const EdgeRef se = fx.edge_between({16, 8, 8}, {16, 0, 8});
  UT_CHECK(se.i != NONE);
  const util::Vector<uint32_t> at = faces_at<C>(k, fx.vert_at({16, 8, 8}));
  util::Vector<uint32_t> on;
  for (const uint32_t f : at) {
    if (contains(faces_at<C>(k, fx.vert_at({16, 0, 8})), f)) {
      on.append(f);
    }
  }
  UT_CHECK(on.size() == 2);
  EXPECT_EDIT(ed, ed.split_edge(se, test::pt<C>({16, 4, 8})), EditCode::Ok);
  TessRefresh r = tc.refresh(k);
  UT_CHECK(same_list(r.changed, on));
  /* reader 2 reads here */
  const TessCache<C> s2 = tc;
  const uint64_t g2 = tc.generation();
  UT_CHECK(g2 > g1);
  /* a face away from the split edge deleted, then a face split: the new face
   * may take the deleted face's row */
  const VertRef w = fx.vert_at({0, 0, 0});
  const util::Vector<uint32_t> at_w = faces_at<C>(k, w);
  FaceRef gone;
  for (const uint32_t f : at_w) {
    if (!contains(on, f)) {
      gone = FaceRef(f);
      break;
    }
  }
  UT_CHECK(gone.i != NONE);
  EXPECT_EDIT(ed, ed.kill_face(gone), EditCode::Ok);
  r = tc.refresh(k);
  UT_CHECK(same_list(r.changed, util::Vector<uint32_t>{gone.i}) && tc.status(gone.i) == TessFaceStatus::Unbuilt);
  /* split a quad of the second box along a diagonal */
  FaceRef split;
  const VertRef a = fx.vert_at({8, 0, 0}), c = fx.vert_at({16, 0, 8});
  k.faces.for_each_live([&](uint32_t f) {
    bool ha = false, hc = false;
    k.for_each_loop(FaceRef(f), [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef e) {
        ha = ha || k.start_vert(e) == a;
        hc = hc || k.start_vert(e) == c;
      });
    });
    if (ha && hc && split.i == NONE) {
      split = FaceRef(f);
    }
  });
  UT_CHECK(split.i != NONE);
  FaceRef other;
  EXPECT_EDIT(ed, ed.split_face(split, a, c, &other), EditCode::Ok);
  r = tc.refresh(k);
  UT_CHECK(contains(r.changed, split.i) && contains(r.changed, other.i));
  UT_CHECK(matches_fresh<C>(k, tc));
  /* each reader gets its own answer, exact against its snapshot */
  UT_CHECK(check_changes<C>(s1, tc, g1) == 0);
  UT_CHECK(check_changes<C>(s2, tc, g2) == 0);
  const TessChanges c1 = tc.changed_since(g1), c2 = tc.changed_since(g2);
  UT_CHECK(contains(c1.changed, split.i) && contains(c2.changed, split.i));
  UT_CHECK(contains(c1.added, other.i) && contains(c2.added, other.i));
  if (other.i == gone.i) {
    /* made again in the deleted face's row: new, not deleted */
    UT_CHECK(!contains(c1.deleted, gone.i) && !contains(c2.deleted, gone.i));
  }
  else {
    UT_CHECK(contains(c1.deleted, gone.i) && contains(c2.deleted, gone.i));
  }
  /* the split edge's faces only for reader 1 */
  for (const uint32_t f : on) {
    UT_CHECK(f == split.i || (contains(c1.changed, f) && !contains(c2.changed, f)));
  }
  /* an undo restores rows: an exact list, not "all" */
  const TessCache<C> s3 = tc;
  const uint64_t g3 = tc.generation();
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  r = tc.refresh(k);
  UT_CHECK(!r.full && r.changed.size() > 0 && matches_fresh<C>(k, tc));
  UT_CHECK(check_changes<C>(s3, tc, g3) == 0);
  const TessChanges c3 = tc.changed_since(g3);
  UT_CHECK(contains(c3.changed, split.i) && contains(c3.deleted, other.i));
}

/* ---- "all" ---- */

template <geom::CoordType C> void test_all()
{
  Complex<C> k;
  UT_CHECK(build_model<C>(k, 0));
  TessCache<C> tc;
  UT_CHECK(tc.changed_since(0).all); /* not built */
  tc.refresh(k);                     /* the first refresh builds */
  UT_CHECK(tc.changed_since(0).all && !tc.changed_since(tc.generation()).all);
  const TessChanges none = tc.changed_since(tc.generation());
  UT_CHECK(none.changed.size() == 0 && none.added.size() == 0 && none.deleted.size() == 0);
  /* a generation from the future (another cache's) */
  UT_CHECK(tc.changed_since(tc.generation() + 1).all);
  /* an ordinary refresh, and an ordinary update: exact lists */
  uint64_t g = tc.generation();
  VertRef v(0);
  while (faces_at<C>(k, v).size() == 0) {
    v = VertRef(v.i + 1);
  }
  nudge<C>(k, v, 1);
  const TessRefresh r = tc.refresh(k);
  TessChanges ch = tc.changed_since(g);
  UT_CHECK(!ch.all && same_list(ch.changed, r.changed) && r.changed.size() > 0 && ch.added.size() == 0);
  g = tc.generation();
  nudge<C>(k, v, 1);
  const TessUpdate up = tc.update(k, sp(faces_at<C>(k, v)));
  ch = tc.changed_since(g);
  UT_CHECK(!up.full && !ch.all && same_list(ch.changed, up.changed) && up.changed.size() > 0);
  /* compact() */
  g = tc.generation();
  tc.compact();
  UT_CHECK(tc.changed_since(g).all && tc.rebuilt_at() == tc.generation());
  /* build() */
  g = tc.generation();
  tc.build(k);
  UT_CHECK(tc.changed_since(g).all);
  /* drop(): all at once, and after the refresh that builds again */
  g = tc.generation();
  tc.drop();
  UT_CHECK(!tc.built() && !tc.current(k) && tc.status(0) == TessFaceStatus::Unbuilt && tc.changed_since(g).all);
  const uint64_t gd = tc.generation();
  UT_CHECK(gd > g && tc.refresh(k).full && tc.changed_since(g).all && tc.changed_since(gd).all);
  UT_CHECK(matches_fresh<C>(k, tc));
  /* an update that builds */
  g = tc.generation();
  tc.drop();
  UT_CHECK(tc.update(k, sp(all_rows(k))).full && tc.changed_since(g).all && matches_fresh<C>(k, tc));
  /* an update that compacts: rows killed and revived until it does */
  bool compacted = false;
  for (int step = 0; step < 20000 && !compacted; step++) {
    const uint32_t f = uint32_t(step) % k.faces.capacity();
    if (!k.faces.live(f)) {
      continue;
    }
    g = tc.generation();
    attr::set_bool(k.faces.template get<".live">(), f, false);
    compacted = tc.update(k, std::span<const uint32_t>(&f, 1)).compacted;
    attr::set_bool(k.faces.template get<".live">(), f, true);
    if (!compacted) {
      g = tc.generation();
      compacted = tc.update(k, std::span<const uint32_t>(&f, 1)).compacted;
    }
  }
  UT_CHECK(compacted && tc.changed_since(g).all);
  tc.update(k, sp(all_rows(k)));
  UT_CHECK(matches_fresh<C>(k, tc));
}

/* ---- curves: what drops the keys ---- */

/* the last flattening point of the run of coedge corner 0 and the vertex
 * after it */
template <geom::CoordType C> bool last_flat_point(const Complex<C> &k, const TessFace<C> &e, geom::Point<C> &p, VertRef &next)
{
  uint32_t i = 0;
  while (i + 1 < e.loop_end() && e.coedges[i + 1] == e.coedges[0]) {
    i++;
  }
  if (i == 0 || i + 1 >= e.loop_end()) {
    return false;
  }
  p = e.pts[i];
  next = k.start_vert(CoedgeRef(e.coedges[i + 1]));
  return true;
}

template <geom::CoordType C> void test_curves()
{
  test::Fixture<C> fx;
  test::Strip st;
  UT_CHECK(test::build_strip<C>(fx, &st));
  Complex<C> &k = fx.k;
  TessCache<C> tc;
  UT_CHECK(tc.refresh(k).full);
  const uint32_t f = st.face.i;
  UT_CHECK(tc.status(f) == TessFaceStatus::Curved);
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  /* a curve edit that interns a new curve: ref_version stays, so nothing is
   * dropped, and only the arc is flattened again (k.geom.version() moved,
   * which Spatial drops on) */
  const uint64_t rv = k.geom.ref_version(), gv = k.geom.version();
  litestl::attr::PoolRef rb;
  double sb = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, st.v[0], st.v[1], 0.6, &rb, &sb), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(st.arc, rb, 0, sb), EditCode::Ok);
  UT_CHECK(k.geom.ref_version() == rv && k.geom.version() != gv);
  uint64_t g = tc.generation();
  TessRefresh r = tc.refresh(k);
  UT_CHECK(!r.full && !r.dropped && same_list(r.rebuilt, util::Vector<uint32_t>{f}) &&
           same_list(r.changed, util::Vector<uint32_t>{f}) && r.flattened == 1);
  UT_CHECK(!tc.changed_since(g).all && matches_fresh<C>(k, tc));
  /* a collect that frees B's slot, and an intern that reuses it for its
   * mirror image (the same length, so the same .e.range): the edge's ref,
   * range and ends are as they were, but its curve isn't */
  EXPECT_EDIT(ed, ed.set_edge_curve(st.arc, st.ref, 0, st.length), EditCode::Ok);
  fx.j.clear();
  EXPECT_EDIT(ed, ed.collect_geometry(), EditCode::Ok);
  UT_CHECK(!k.geom.live(rb) && k.geom.ref_version() != rv);
  litestl::attr::PoolRef rc;
  double sc = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, st.v[0], st.v[1], -0.6, &rc, &sc), EditCode::Ok);
  UT_CHECK(rc == rb && sc == sb);
  EXPECT_EDIT(ed, ed.set_edge_curve(st.arc, rc, 0, sc), EditCode::Ok);
  const TessCache<C> mid = tc;
  g = tc.generation();
  r = tc.refresh(k);
  UT_CHECK(r.full && r.dropped && tc.changed_since(g).all && matches_fresh<C>(k, tc));
  UT_CHECK(!same_face<C>(mid, tc, f)); /* the mirror arc */
  /* an end vertex moved onto the arc's last flattening point: that point
   * is dropped, which only the end positions in the edge's key can see */
  geom::Point<C> q;
  VertRef end;
  UT_CHECK(last_flat_point<C>(k, tc.face(f), q, end));
  const uint32_t n0 = uint32_t(tc.face(f).pts.size());
  EXPECT_EDIT(ed, ed.set_position(end, q), EditCode::Ok);
  r = tc.refresh(k);
  UT_CHECK(!r.full && contains(r.changed, f) && r.flattened == 1 && matches_fresh<C>(k, tc));
  UT_CHECK(tc.face(f).pts.size() == n0 - 1);
  /* the tolerance: dropped */
  g = tc.generation();
  k.global.template get<".g.skeleton_tol">().set(0, k.global.template get<".g.skeleton_tol">()[0] * 0.5);
  r = tc.refresh(k);
  UT_CHECK(r.full && r.dropped && tc.changed_since(g).all && matches_fresh<C>(k, tc));
  UT_CHECK(tc.face(f).pts.size() > n0 - 1);
}

/* ---- threads don't change the bytes ---- */

void check_bands(Complex<double> &k, VertRef v)
{
  const int bands[4] = {1, 2, 4, 12};
  util::Vector<TessCache<double>> caches;
  for (int i = 0; i < 4; i++) {
    litestl::task::ScopedBandCount sc(bands[i]);
    TessCache<double> tc;
    tc.refresh(k);
    UT_CHECK(i == 0 || tc.same_as(caches[0]));
    caches.append(tc);
  }
  auto p = k.pos(v);
  p[2] += 0.5;
  k.verts.template get<"pos">().set(v.i, p);
  for (int i = 0; i < 4; i++) {
    litestl::task::ScopedBandCount sc(bands[i]);
    caches[i].refresh(k);
    UT_CHECK(caches[i].same_as(caches[0]));
  }
  UT_CHECK(matches_fresh<double>(k, caches[3]));
}

void test_bands()
{
  {
    test::Fixture<double> fx;
    test::Strip st;
    UT_CHECK(test::build_strip<double>(fx, &st));
    check_bands(fx.k, st.v[1]);
  }
  {
    test::TerrainSheet ts;
    UT_CHECK(test::build_terrain(ts));
    check_bands(ts.k(), ts.v[2][2]);
  }
}

/* ---- update and refresh mixed; a copy without keys ---- */

template <geom::CoordType C> void test_mixed()
{
  Complex<C> k;
  UT_CHECK(build_model<C>(k, 1));
  TessCache<C> tc;
  tc.refresh(k);
  const VertRef v(30);
  const util::Vector<uint32_t> at = faces_at<C>(k, v);
  UT_CHECK(at.size() >= 2);
  nudge<C>(k, v, 2);
  /* one face updated by hand: refresh still finds the rest, and the given
   * face is triangulated again (its key was forgotten) but unchanged */
  const util::Vector<uint32_t> one = {at[0]};
  UT_CHECK(same_list(tc.update(k, sp(one)).changed, one));
  TessRefresh r = tc.refresh(k);
  util::Vector<uint32_t> rest;
  for (int i = 1; i < at.size(); i++) {
    rest.append(at[i]);
  }
  UT_CHECK(same_list(r.rebuilt, at) && same_list(r.changed, rest) && matches_fresh<C>(k, tc));
  /* a copy has no keys: its refresh triangulates every row, and reports
   * exactly what changed */
  TessCache<C> copy = tc;
  nudge<C>(k, v, 3);
  r = copy.refresh(k);
  UT_CHECK(!r.full && r.rebuilt.size() == k.faces.capacity() && same_list(r.changed, at));
  r = tc.refresh(k);
  UT_CHECK(same_list(r.rebuilt, at) && same_list(r.changed, at) && copy.same_entries(tc) && matches_fresh<C>(k, tc));
  /* a cache built without keys, likewise */
  TessCache<C> built;
  built.build(k);
  nudge<C>(k, v, 4);
  r = built.refresh(k);
  UT_CHECK(!r.full && r.rebuilt.size() == k.faces.capacity() && same_list(r.changed, at) && matches_fresh<C>(k, built));
  /* dead and revived rows */
  tc.refresh(k);
  const uint64_t g = tc.generation();
  attr::set_bool(k.faces.template get<".live">(), at[0], false);
  r = tc.refresh(k);
  UT_CHECK(same_list(r.changed, one) && tc.status(at[0]) == TessFaceStatus::Unbuilt);
  TessChanges ch = tc.changed_since(g);
  UT_CHECK(same_list(ch.deleted, one) && ch.changed.size() == 0 && ch.added.size() == 0);
  const uint64_t g2 = tc.generation();
  attr::set_bool(k.faces.template get<".live">(), at[0], true);
  r = tc.refresh(k);
  ch = tc.changed_since(g2);
  UT_CHECK(same_list(r.changed, one) && same_list(ch.added, one) && tc.born(at[0]) == tc.generation());
  /* dead, then live again before the reader asks: new to it, not deleted */
  ch = tc.changed_since(g);
  UT_CHECK(same_list(ch.added, one) && ch.deleted.size() == 0 && matches_fresh<C>(k, tc));
}

/* ---- update()'s keys (W1c) ---- */

template <geom::CoordType C> void test_keyed()
{
  Complex<C> k;
  UT_CHECK(build_model<C>(k, 1));
  TessCache<C> tc;
  tc.build(k);
  const VertRef v(30), w(31);
  const util::Vector<uint32_t> at = faces_at<C>(k, v);
  util::Vector<uint32_t> more = at;
  for (const uint32_t f : faces_at<C>(k, w)) {
    if (!contains(more, f)) {
      more.append(f);
    }
  }
  std::sort(more.begin(), more.end());
  UT_CHECK(at.size() >= 2 && more.size() > at.size());
  /* the first update of a row has no key: every row given is triangulated */
  TessUpdate u = tc.update(k, sp(more));
  UT_CHECK(u.triangulated == more.size() && u.changed.size() == 0);
  /* v moved: of the rows given, only v's are triangulated again */
  nudge<C>(k, v, 2);
  u = tc.update(k, sp(more));
  UT_CHECK(u.triangulated == at.size() && same_list(u.changed, at) && matches_fresh<C>(k, tc) && tc.current(k));
  u = tc.update(k, sp(more));
  UT_CHECK(u.triangulated == 0 && u.changed.size() == 0 && tc.current(k));
  /* v moved on, refresh writes its rows, then v goes back to where the last
   * update keyed it: the rows refresh wrote aren't skipped on that key */
  const auto p = k.pos(v);
  nudge<C>(k, v, 3);
  const TessRefresh r = tc.refresh(k);
  UT_CHECK(same_list(r.changed, at));
  k.verts.template get<"pos">().set(v.i, p);
  u = tc.update(k, sp(at));
  UT_CHECK(u.triangulated == at.size() && same_list(u.changed, at) && matches_fresh<C>(k, tc));
  /* a row whose entry was dropped by update stays keyed as dead */
  attr::set_bool(k.faces.template get<".live">(), at[0], false);
  u = tc.update(k, sp(at));
  UT_CHECK(u.triangulated == 1 && same_list(u.changed, util::Vector<uint32_t>{at[0]}) && matches_fresh<C>(k, tc));
  attr::set_bool(k.faces.template get<".live">(), at[0], true);
  u = tc.update(k, sp(at));
  UT_CHECK(u.triangulated == 1 && same_list(u.changed, util::Vector<uint32_t>{at[0]}) && matches_fresh<C>(k, tc));
}

/* the strip's arc through update(): kept flattenings, a collect that reuses
 * the curve's slot, a tolerance change */
template <geom::CoordType C> void test_keyed_curves()
{
  test::Fixture<C> fx;
  test::Strip st;
  UT_CHECK(test::build_strip<C>(fx, &st));
  Complex<C> &k = fx.k;
  TessCache<C> tc;
  tc.build(k);
  const uint32_t f = st.face.i;
  const util::Vector<uint32_t> one = {f};
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  UT_CHECK(tc.update(k, sp(one)).triangulated == 1);
  litestl::attr::PoolRef rb;
  double sb = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, st.v[0], st.v[1], 0.6, &rb, &sb), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(st.arc, rb, 0, sb), EditCode::Ok);
  TessUpdate u = tc.update(k, sp(one));
  UT_CHECK(u.triangulated == 1 && same_list(u.changed, one) && matches_fresh<C>(k, tc));
  /* B keyed; then, with no update between, B dropped by a collect and its
   * slot reused for the mirror arc: the same ref, range and ends, another
   * curve. Only ref_version tells, and the keys go with it */
  const TessCache<C> b_arc = tc;
  EXPECT_EDIT(ed, ed.set_edge_curve(st.arc, st.ref, 0, st.length), EditCode::Ok);
  fx.j.clear();
  EXPECT_EDIT(ed, ed.collect_geometry(), EditCode::Ok);
  litestl::attr::PoolRef rc;
  double sc = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, st.v[0], st.v[1], -0.6, &rc, &sc), EditCode::Ok);
  UT_CHECK(rc == rb && sc == sb);
  EXPECT_EDIT(ed, ed.set_edge_curve(st.arc, rc, 0, sc), EditCode::Ok);
  u = tc.update(k, sp(one));
  UT_CHECK(u.triangulated == 1 && same_list(u.changed, one) && !same_face<C>(b_arc, tc, f) && matches_fresh<C>(k, tc));
  /* the tolerance */
  const uint32_t n0 = uint32_t(tc.face(f).pts.size());
  k.global.template get<".g.skeleton_tol">().set(0, k.global.template get<".g.skeleton_tol">()[0] * 0.5);
  u = tc.update(k, sp(one));
  UT_CHECK(u.triangulated == 1 && same_list(u.changed, one) && matches_fresh<C>(k, tc) && tc.face(f).pts.size() > n0);
}

template <geom::CoordType C> void all()
{
  test_first<C>();
  test_drag<C>();
  test_all<C>();
  test_curves<C>();
  test_mixed<C>();
  test_keyed<C>();
  test_keyed_curves<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  all<double>();
  all<float>();
  all<geom::Lattice>();
  test_remade();
  test_readers();
  test_bands();
  return ut_test_end();
}
