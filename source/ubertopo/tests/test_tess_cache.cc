/* TessCache (plan 2026-12-02-uv-generation §4.3, W1):
 *  - every face of the fixtures as FaceTess makes it (tess_cache_check.h):
 *    rooms with windows (holes), projected terrain quads, a strip with an
 *    arc (Curved), the terrain sheet (Surfaced, interior points; Curved once
 *    a face loses its surface), and faces without T(f);
 *  - each TessStatus, from FaceTess and in the cache: NotProjectable (a
 *    pentagram the builder accepts), HoleOrientation, NoAxis and BadLoops
 *    (columns written by hand: the builder refuses them), with the points
 *    gathered before a failed loop walk kept;
 *  - copies: read on other threads while the owner updates; the copy's pages
 *    and contents stay as they were, and an update that changes nothing
 *    copies no page;
 *  - an entry that grows moves, and leaves every other slot and entry byte
 *    for byte; one that shrinks stays;
 *  - update reports exactly the faces whose entries changed, keeps the
 *    others' generations, drops dead rows, ignores rows out of range, and
 *    matches a fresh build;
 *  - staleness: each stamped column; a region rebuild doesn't count;
 *  - build and update give the same bytes at 1, 2, 4 and 12 bands;
 *  - numbering() and compact(). */

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include "gen/bench_models.h"
#include "litestl/util/task.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "support/tess_cache_check.h"
#include "support/terrain_sheet.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/tess_cache.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::I3;
namespace util = litestl::util;

namespace {

using Loops = std::vector<std::vector<I3>>;

template <geom::CoordType C> util::Vector<uint32_t> all_rows(const Complex<C> &k)
{
  util::Vector<uint32_t> out;
  for (uint32_t f = 0; f < k.faces.capacity(); f++) {
    out.append(f);
  }
  return out;
}
std::span<const uint32_t> sp(const util::Vector<uint32_t> &v)
{
  return std::span<const uint32_t>(v.data(), v.size());
}

/* rooms with windows, or a terrain of projected quads */
template <geom::CoordType C> bool build_model(Complex<C> &k, int model)
{
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("tess-cache")));
  if (model == 0) {
    test::gen::GridOpts g;
    g.nx = 6;
    g.ny = 5;
    g.windows = 1;
    test::gen::room_grid(m, {0, 0, 0}, g);
  }
  else {
    m.policy.allow_projectable_faces = true;
    SplitMix64 r(7);
    std::vector<int64_t> h(21 * 21);
    for (int64_t &z : h) {
      z = int64_t(r.below(40));
    }
    for (int j = 0; j < 20; j++) {
      for (int i = 0; i < 20; i++) {
        const auto p = [&](int a, int b) { return I3{a * 100, b * 100, h[size_t(b) * 21 + a]}; };
        m.face({{p(i, j), p(i + 1, j), p(i + 1, j + 1), p(i, j + 1)}}, m.outside(), m.outside());
      }
    }
  }
  BuildReport br;
  RegionReport rr;
  return m.b.build(k, br, m.policy) && build_regions(k, rr);
}

/* a box, and a strip with an arc on one edge: the strip is Curved */
template <geom::CoordType C> bool build_strip(test::Fixture<C> &fx, FaceRef *strip)
{
  if (!fx.box({0, 0, 0}, {256, 256, 256})) {
    return false;
  }
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  VertRef v[4];
  const double xy[4][2] = {{600, 0}, {900, 0}, {900, 40}, {600, 40}};
  for (int i = 0; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 500), test::pid(7800 + uint64_t(i)), &v[i]),
                EditCode::Ok);
  }
  ed.begin("strip");
  EdgeRef e;
  EXPECT_EDIT(ed, ed.make_edge(v[0], v[1], ident::kNoId, &e), EditCode::Ok);
  for (int i = 1; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
  }
  const uint32_t sizes[1] = {4};
  EXPECT_EDIT(ed, ed.make_face(v, sizes, test::pid(7900), 0, ident::kNoId, ident::kNoId, strip), EditCode::Ok);
  UT_CHECK(ed.commit() == EditCode::Ok);
  litestl::attr::PoolRef arc;
  double s = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, v[0], v[1], 1.2, &arc, &s), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(e, arc, 0, s), EditCode::Ok);
  return true;
}

template <geom::CoordType C> bool build_loops(Complex<C> &k, const std::vector<Loops> &faces, bool projectable)
{
  test::GridBuilder<C> g;
  for (const Loops &l : faces) {
    g.face(l);
  }
  BuildPolicy opt;
  opt.allow_projectable_faces = projectable;
  BuildReport rep;
  return g.b.build(k, rep, opt);
}

/* ---- every face as FaceTess makes it ---- */

template <geom::CoordType C> void test_fixtures()
{
  for (int model = 0; model < 2; model++) {
    Complex<C> k;
    UT_CHECK(build_model<C>(k, model));
    TessCache<C> tc;
    UT_CHECK(!tc.current(k) && tc.status(0) == TessFaceStatus::Unbuilt);
    tc.build(k);
    test::TessCounts n;
    UT_CHECK(test::check_cache<C>(k, tc, &n) == 0);
    UT_CHECK(tc.current(k) && n[TessFaceStatus::Ok] == k.faces.live_count() && n.tris >= n.corners / 2);
    UT_CHECK(tc.rows() == k.faces.capacity() && tc.dead_bytes() == 0 && tc.live_bytes() > 0);
  }
  {
    test::Fixture<C> fx;
    FaceRef strip;
    UT_CHECK(build_strip<C>(fx, &strip));
    TessCache<C> tc;
    tc.build(fx.k);
    test::TessCounts n;
    UT_CHECK(test::check_cache<C>(fx.k, tc, &n) == 0);
    UT_CHECK(n[TessFaceStatus::Curved] == 1 && n[TessFaceStatus::Ok] == 6);
    UT_CHECK(tc.status(strip.i) == TessFaceStatus::Curved && tc.face(strip.i).pts.size() > 12);
    /* a curved edge's flattening points map to its coedge */
    const auto co = tc.coedges(strip.i);
    uint32_t repeats = 0;
    for (size_t i = 1; i < co.size(); i++) {
      repeats += co[i] == co[i - 1];
    }
    UT_CHECK(repeats + 4 == co.size());
  }
}

/* the terrain sheet: Surfaced faces with interior points; a face that loses
 * its surface keeps its drape edges and is Curved */
void test_terrain()
{
  test::TerrainSheet ts;
  UT_CHECK(test::build_terrain(ts));
  Complex<double> &k = ts.k();
  TessCache<double> tc;
  tc.build(k);
  test::TessCounts n;
  UT_CHECK(test::check_cache<double>(k, tc, &n) == 0);
  UT_CHECK(n[TessFaceStatus::Surfaced] == 16 && n.faces_with_interior == 16 && n.interior_points >= 16 * 16);
  const FaceRef f = ts.f[1][2];
  const TessFace<double> e = tc.face(f.i);
  UT_CHECK(e.loop_end() < e.pts.size() && e.coedges[e.pts.size() - 1] == NONE);
  {
    Editor<double> ed(k, &ts.fx.j);
    ed.options().validate = ValidateMode::None;
    UT_CHECK(ed.begin() == EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_face_surface(f, litestl::attr::PoolRef(), false), EditCode::Ok);
    EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  }
  UT_CHECK(!tc.current(k));
  const TessUpdate up = tc.update(k, sp(all_rows(k)));
  UT_CHECK(up.changed.size() == 1 && up.changed[0] == f.i && tc.current(k));
  test::TessCounts m;
  UT_CHECK(test::check_cache<double>(k, tc, &m) == 0);
  UT_CHECK(m[TessFaceStatus::Surfaced] == 15 && m[TessFaceStatus::Curved] == 1);
  UT_CHECK(tc.status(f.i) == TessFaceStatus::Curved && tc.loop_end(f.i) == tc.positions(f.i).size());
}

/* ---- each TessStatus ---- */

/* the row's status in a cache and from FaceTess, and FaceBvh's bad block */
template <geom::CoordType C> bool expect_reason(const Complex<C> &k, uint32_t f, TessStatus want)
{
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  bool ok = tess.build(k, FaceRef(f), sk) == want && tess.status() == want && tess.triangles().empty();
  TessCache<C> tc;
  tc.build(k);
  ok = ok && tc.status(f) == TessFaceStatus::NoTess && tc.reason(f) == want && tc.triangles(f).empty();
  ok = ok && test::check_cache<C>(k, tc) == 0;
  FaceBvh<C> b;
  b.build(k);
  ok = ok && b.bad_faces() == 1;
  if (!ok) {
    fprintf(stderr, "expected %s, FaceTess says %s, the cache %s/%s\n", tess_status_name(want),
            tess_status_name(tess.status()), tess_face_status_name(tc.status(f)), tess_status_name(tc.reason(f)));
  }
  return ok;
}

template <geom::CoordType C> void test_statuses()
{
  const std::vector<I3> square = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
  /* NotProjectable: a pentagram, which the builder accepts */
  {
    Complex<C> k;
    UT_CHECK(build_loops<C>(k, {{{{0, 100, 0}, {59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}}}}, false));
    UT_CHECK(expect_reason<C>(k, 0, TessStatus::NotProjectable));
    TessCache<C> tc;
    tc.build(k);
    UT_CHECK(tc.positions(0).size() == 5 && tc.loop_end(0) == 5);
  }
  /* HoleOrientation: the hole mirrored in x by hand, so it winds like the
   * outer loop (the builder refuses that) */
  {
    Complex<C> k;
    UT_CHECK(build_loops<C>(k, {{square, {{40, 40, 0}, {40, 60, 0}, {60, 50, 0}}}}, false));
    for (uint32_t v = 0; v < k.verts.capacity(); v++) {
      const auto p = k.pos(VertRef(v));
      for (const I3 &q : {I3{40, 40, 0}, I3{40, 60, 0}, I3{60, 50, 0}}) {
        if (geom::lex_compare<C>(p, test::pt<C>(q)) == 0) {
          k.verts.template get<"pos">().set(v, test::pt<C>({100 - q[0], q[1], 0}));
        }
      }
    }
    UT_CHECK(expect_reason<C>(k, 0, TessStatus::HoleOrientation));
  }
  /* NoAxis: a triangle made collinear by hand */
  {
    Complex<C> k;
    UT_CHECK(build_loops<C>(k, {{{{0, 0, 0}, {4, 0, 0}, {4, 4, 0}}}}, false));
    for (uint32_t v = 0; v < 3; v++) {
      k.verts.template get<"pos">().set(v, test::pt<C>({int64_t(v), int64_t(v), int64_t(v)}));
    }
    UT_CHECK(expect_reason<C>(k, 0, TessStatus::NoAxis));
  }
  /* BadLoops: a loop walk cut short; the points gathered before stay */
  {
    Complex<C> k;
    UT_CHECK(build_loops<C>(k, {{square}, {{{0, 0, 10}, {4, 0, 10}, {4, 4, 10}}}}, false));
    FacePoints<C> full;
    UT_CHECK(full.gather(k, FaceRef(0)) && full.pts.size() == 4);
    const CoedgeRef c0 = k.first_coedge(k.first_loop(FaceRef(0)));
    const CoedgeRef c1 = k.next(c0);
    k.coedges.template get<".c.next">().set(c1.i, NONE);
    UT_CHECK(expect_reason<C>(k, 0, TessStatus::BadLoops));
    TessCache<C> tc;
    tc.build(k);
    const TessFace<C> e = tc.face(0);
    UT_CHECK(e.pts.size() == 2 && e.loop_count() == 1 && e.loop_end() == 2);
    UT_CHECK(memcmp(e.pts.data(), full.pts.data(), 2 * sizeof(geom::Point<C>)) == 0);
    UT_CHECK(e.coedges.size() == 2 && e.coedges[0] == c0.i && e.coedges[1] == c1.i);
    UT_CHECK(tc.status(1) == TessFaceStatus::Ok);
    /* FaceBvh's bad block is the box of those points */
    FaceBvh<C> b;
    b.build(k);
    int boxes = 0;
    b.for_each_block([&](const auto &blk) {
      if (blk.face == 0) {
        boxes++;
        UT_CHECK(blk.bad() && geom::lex_compare<C>(FaceBvh<C>::point(blk, 0), full.pts[0]) == 0 &&
                 geom::lex_compare<C>(FaceBvh<C>::point(blk, 1), full.pts[1]) == 0);
      }
    });
    UT_CHECK(boxes == 1);
  }
}

/* ---- copies and threads ---- */

void test_copies()
{
  using C = double;
  Complex<C> k;
  UT_CHECK(build_model<C>(k, 0));
  TessCache<C> tc;
  tc.build(k);
  /* an update that changes nothing copies no page, with a copy held */
  {
    const TessCache<C> copy = tc;
    const TessUpdate up = tc.update(k, sp(all_rows(k)));
    UT_CHECK(up.changed.size() == 0 && !up.full && tc.same_as(copy));
    for (uint32_t p = 0; p < tc.page_count(); p++) {
      UT_CHECK(tc.page_id(p) == copy.page_id(p));
    }
    for (uint32_t p = 0; p < tc.slot_page_count(); p++) {
      UT_CHECK(tc.slot_page_id(p) == copy.slot_page_id(p));
    }
  }
  /* readers on other threads, each with its own copy, while the owner moves
   * vertices and updates */
  const TessCache<C> before = tc;
  const uint64_t want = test::cache_digest<C>(before);
  util::Vector<const void *> ids, slot_ids;
  for (uint32_t p = 0; p < before.page_count(); p++) {
    ids.append(before.page_id(p));
  }
  for (uint32_t p = 0; p < before.slot_page_count(); p++) {
    slot_ids.append(before.slot_page_id(p));
  }
  std::atomic<int> wrong{0}, reads{0};
  std::vector<std::thread> readers;
  for (int t = 0; t < 4; t++) {
    readers.emplace_back([copy = TessCache<C>(tc), want, &wrong, &reads]() mutable {
      for (int i = 0; i < 40; i++) {
        wrong += test::cache_digest<C>(copy) != want;
        reads++;
      }
      copy = TessCache<C>(); /* drops its pages here, on this thread */
    });
  }
  SplitMix64 r(3);
  uint32_t changed = 0;
  for (int step = 0; step < 20; step++) {
    const uint32_t v = uint32_t(r.below(k.verts.capacity()));
    auto p = k.pos(VertRef(v));
    p[2] = p[2] + C(1 + step);
    k.verts.template get<"pos">().set(v, p);
    changed += uint32_t(tc.update(k, sp(all_rows(k))).changed.size());
  }
  for (std::thread &t : readers) {
    t.join();
  }
  UT_CHECK(wrong == 0 && reads == 160 && changed > 20);
  UT_CHECK(test::check_cache<C>(k, tc) == 0);
  /* the copy taken before kept its pages and contents */
  UT_CHECK(test::cache_digest<C>(before) == want);
  bool same_ids = before.page_count() == uint32_t(ids.size()), moved = false;
  for (uint32_t p = 0; same_ids && p < before.page_count(); p++) {
    same_ids = before.page_id(p) == ids[int(p)];
    moved = moved || tc.page_id(p) != ids[int(p)];
  }
  for (uint32_t p = 0; same_ids && p < before.slot_page_count(); p++) {
    same_ids = before.slot_page_id(p) == slot_ids[int(p)];
  }
  UT_CHECK(same_ids && moved);
}

/* ---- an entry that grows moves ---- */

void test_grow()
{
  test::TerrainSheet ts;
  UT_CHECK(test::build_terrain(ts, false)); /* bare faces, straight edges */
  Complex<double> &k = ts.k();
  TessCache<double> tc;
  tc.build(k);
  UT_CHECK(test::check_cache<double>(k, tc) == 0 && tc.page_count() == 1);
  const FaceRef f = ts.f[1][2];
  const TessCache<double> before = tc;
  const auto set_surface = [&](litestl::attr::PoolRef sr) {
    Editor<double> ed(k, &ts.fx.j);
    ed.options().validate = ValidateMode::None;
    UT_CHECK(ed.begin() == EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_face_surface(f, sr, false), EditCode::Ok);
    EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  };
  /* gains interior points: moves to the end of the page */
  set_surface(ts.intern_field());
  const uint64_t g0 = tc.generation();
  const TessUpdate up = tc.update(k, sp(all_rows(k)));
  UT_CHECK(up.changed.size() == 1 && up.changed[0] == f.i && !up.compacted);
  UT_CHECK(tc.generation() == g0 + 1 && tc.generation(f.i) == g0 + 1);
  const TessSlot a = before.slot(f.i), b = tc.slot(f.i);
  UT_CHECK(b.corners > a.corners && b.status == uint8_t(TessFaceStatus::Surfaced));
  UT_CHECK(b.page == a.page && b.offset > a.offset && b.offset >= before.live_bytes());
  int same = 0;
  for (uint32_t g = 0; g < tc.rows(); g++) {
    if (g == f.i) {
      continue;
    }
    const TessSlot x = before.slot(g), y = tc.slot(g);
    const TessFace<double> ex = before.face(g), ey = tc.face(g);
    const size_t bytes = ey.loop_off.empty() ? 0 : size_t(reinterpret_cast<const uint8_t *>(ey.loop_off.data() + ey.loop_off.size()) -
                                                          reinterpret_cast<const uint8_t *>(ey.pts.data()));
    same += memcmp(&x, &y, sizeof(TessSlot)) == 0 &&
            (bytes == 0 || memcmp(ex.pts.data(), ey.pts.data(), bytes) == 0);
  }
  UT_CHECK(same == int(tc.rows()) - 1);
  /* its old place is a hole: the cache held one page, filled to live_bytes */
  UT_CHECK(b.offset == before.live_bytes() && tc.dead_bytes() >= a.corners * sizeof(geom::Point<double>));
  /* the copy still holds the old entry */
  UT_CHECK(before.face(f.i).pts.size() == a.corners && before.status(f.i) == TessFaceStatus::Ok);
  UT_CHECK(test::check_cache<double>(k, tc) == 0);
  /* loses them again: shrinks where it is */
  set_surface(litestl::attr::PoolRef());
  const TessUpdate up2 = tc.update(k, sp(all_rows(k)));
  UT_CHECK(up2.changed.size() == 1 && tc.slot(f.i).page == b.page && tc.slot(f.i).offset == b.offset);
  UT_CHECK(tc.status(f.i) == TessFaceStatus::Ok && test::check_cache<double>(k, tc) == 0);
  UT_CHECK(tc.same_entries(before));
  /* compaction reclaims the holes, keeps the contents and generations */
  const TessCache<double> pre = tc;
  const uint64_t g1 = tc.generation();
  tc.compact();
  UT_CHECK(tc.dead_bytes() == 0 && tc.live_bytes() == pre.live_bytes() && tc.same_entries(pre));
  UT_CHECK(tc.generation() == g1 + 1 && tc.rebuilt_at() == g1 + 1 && tc.generation(f.i) == pre.generation(f.i));
  UT_CHECK(test::cache_digest<double>(pre) != 0 && test::check_cache<double>(k, tc) == 0);
}

/* ---- what update reports ---- */

template <geom::CoordType C> util::Vector<uint32_t> faces_at(const Complex<C> &k, VertRef v)
{
  util::Vector<uint32_t> out;
  k.faces.for_each_live([&](uint32_t f) {
    bool at = false;
    k.for_each_loop(FaceRef(f), [&](LoopRef l) { k.for_each_coedge(l, [&](CoedgeRef c) { at = at || k.start_vert(c) == v; }); });
    if (at) {
      out.append(f);
    }
  });
  return out;
}

template <geom::CoordType C> bool same_face(const TessCache<C> &a, const TessCache<C> &b, uint32_t f)
{
  const TessFace<C> x = a.face(f), y = b.face(f);
  const auto eq = [](auto s, auto t) {
    return s.size() == t.size() && (s.empty() || memcmp(s.data(), t.data(), s.size_bytes()) == 0);
  };
  return x.status == y.status && x.reason == y.reason && eq(x.pts, y.pts) && eq(x.tris, y.tris) &&
         eq(x.coedges, y.coedges) && eq(x.loop_off, y.loop_off);
}

template <geom::CoordType C> void test_update()
{
  Complex<C> k;
  UT_CHECK(build_model<C>(k, 0));
  TessCache<C> tc;
  /* never built: update builds */
  const util::Vector<uint32_t> none;
  const TessUpdate first = tc.update(k, sp(none));
  UT_CHECK(first.full && tc.built() && tc.current(k) && test::check_cache<C>(k, tc) == 0);
  SplitMix64 r(17);
  for (int step = 0; step < 12; step++) {
    const TessCache<C> old = tc;
    const VertRef v(uint32_t(r.below(k.verts.capacity())));
    auto p = k.pos(v);
    p[0] = p[0] + test::pt<C>({1 + step, 0, 0})[0];
    k.verts.template get<"pos">().set(v.i, p);
    UT_CHECK(!tc.current(k));
    /* a face left out stays as it was */
    const util::Vector<uint32_t> at = faces_at<C>(k, v);
    UT_CHECK(at.size() >= 2);
    const util::Vector<uint32_t> one = {at[0]};
    TessCache<C> part = old;
    const TessUpdate pu = part.update(k, sp(one));
    UT_CHECK(pu.changed.size() == 1 && part.current(k) && same_face<C>(part, old, at[1]));
    /* every row given: exactly the faces at v */
    const uint64_t g = tc.generation();
    const TessUpdate up = tc.update(k, sp(all_rows(k)));
    UT_CHECK(up.changed.size() == at.size() && std::equal(at.begin(), at.end(), up.changed.begin()));
    TessCache<C> fresh;
    fresh.build(k);
    UT_CHECK(tc.same_entries(fresh) && tc.current(k));
    int bad = 0;
    for (uint32_t f = 0; f < tc.rows(); f++) {
      const bool changed = std::find(at.begin(), at.end(), f) != at.end();
      bad += changed == same_face<C>(tc, old, f);
      bad += tc.generation(f) != (changed ? g + 1 : old.generation(f));
    }
    UT_CHECK(bad == 0 && tc.generation() == g + 1);
  }
  /* a dead row loses its entry; a dead row that stays dead and rows beyond
   * the capacity are no change */
  const uint32_t dead = 3;
  attr::set_bool(k.faces.template get<".live">(), dead, false);
  const util::Vector<uint32_t> rows = {dead, dead, k.faces.capacity() + 5, 1000000};
  TessUpdate up = tc.update(k, sp(rows));
  UT_CHECK(up.changed.size() == 1 && up.changed[0] == dead && tc.status(dead) == TessFaceStatus::Unbuilt);
  UT_CHECK(tc.face(dead).pts.empty() && tc.rows() == k.faces.capacity());
  up = tc.update(k, sp(rows));
  UT_CHECK(up.changed.size() == 0);
  UT_CHECK(test::check_cache<C>(k, tc) == 0);
  /* numbering: prefix sums in row order */
  TessNumbering num;
  tc.numbering(num);
  bool ok = num.tri_off.size() == size_t(tc.rows()) + 1 && num.corner_off.size() == size_t(tc.rows()) + 1;
  for (uint32_t f = 0; ok && f < tc.rows(); f++) {
    ok = num.tri_off[int(f + 1)] - num.tri_off[int(f)] == tc.triangles(f).size() &&
         num.corner_off[int(f + 1)] - num.corner_off[int(f)] == tc.positions(f).size();
  }
  UT_CHECK(ok && num.tri_off[0] == 0 && num.tri_off[int(tc.rows())] > 0);
}

/* updates that leave holes past kCompactMin and the live bytes compact */
void test_auto_compact()
{
  using C = double;
  Complex<C> k;
  UT_CHECK(build_model<C>(k, 1)); /* 400 quads */
  TessCache<C> tc;
  tc.build(k);
  bool compacted = false;
  /* a row killed frees its entry; revived, its entry is appended */
  for (int step = 0; step < 20000 && !compacted; step++) {
    const uint32_t f = uint32_t(step) % k.faces.capacity();
    attr::set_bool(k.faces.template get<".live">(), f, false);
    compacted = tc.update(k, std::span<const uint32_t>(&f, 1)).compacted;
    attr::set_bool(k.faces.template get<".live">(), f, true);
    if (compacted) {
      tc.update(k, std::span<const uint32_t>(&f, 1)); /* appended after the compaction */
    }
    else {
      compacted = tc.update(k, std::span<const uint32_t>(&f, 1)).compacted;
    }
  }
  UT_CHECK(compacted && tc.dead_bytes() == 0 && tc.page_count() == 1 && test::check_cache<C>(k, tc) == 0);
}

/* ---- staleness ---- */

template <geom::CoordType C> void test_stale()
{
  test::Fixture<C> fx;
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {8, 8, 8});
  g.box({8, 0, 0}, {16, 8, 8});
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(fx.k, br) && build_regions(fx.k, rr));
  Complex<C> &k = fx.k;
  TessCache<C> tc;
  tc.build(k);
  UT_CHECK(tc.current(k));
  int stale = 0;
  for (int col = 0; col < 15; col++) {
    Complex<C> x = k;
    UT_CHECK(tc.current(x));
    switch (col) {
      case 0: x.verts.template get<"pos">().set(0, test::pt<C>({1, 2, 3})); break;
      case 1: x.edges.template get<".e.vs">().set(0, x.edges.template get<".e.vs">()[1]); break;
      case 2: x.edges.template get<".e.curve">().set(0, litestl::attr::PoolRef{1, 5}); break;
      case 3: x.edges.template get<".e.range">().set(0, litestl::math::double2(0, 1)); break;
      case 4: x.coedges.template get<".c.e">().set(0, 7); break;
      case 5: x.coedges.template get<".c.v">().set(0, 7); break;
      case 6: x.coedges.template get<".c.next">().set(0, 7); break;
      case 7: x.coedges.template get<".c.flags">().set(0, uint8_t(x.coedges.template get<".c.flags">()[0] ^ 1)); break;
      case 8: x.loops.template get<".l.c">().set(0, 7); break;
      case 9: x.loops.template get<".l.next">().set(0, 1); break;
      case 10: attr::set_bool(x.faces.template get<".live">(), 0, false); break;
      case 11: x.faces.template get<".f.l">().set(0, 1); break;
      case 12: x.faces.template get<".f.flags">().set(0, uint8_t(x.faces.template get<".f.flags">()[0] ^ 1)); break;
      case 13: x.faces.template get<".f.surface">().set(0, litestl::attr::PoolRef{1, 5}); break;
      case 14: x.global.template get<".g.skeleton_tol">().set(0, 0x1p-5); break;
    }
    stale += !tc.current(x);
  }
  UT_CHECK(stale == 15);
  /* a region rebuild that renames regions leaves it current */
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  EXPECT_EDIT(ed, ed.set_side_hint(FaceRef(0), 0, test::pid(4242)), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(tc.current(k));
  /* an edit makes it stale; an update with the faces makes it current */
  EXPECT_EDIT(ed, ed.kill_face(FaceRef(3)), EditCode::Ok);
  UT_CHECK(!tc.current(k));
  const util::Vector<uint32_t> f3 = {3};
  const TessUpdate up = tc.update(k, sp(f3));
  UT_CHECK(tc.current(k) && up.changed.size() == 1 && tc.status(3) == TessFaceStatus::Unbuilt);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(!tc.current(k));
  tc.update(k, sp(f3));
  TessCache<C> fresh;
  fresh.build(k);
  UT_CHECK(tc.current(k) && tc.same_entries(fresh));
}

/* ---- threads don't change the bytes ---- */

template <geom::CoordType C> void test_bands()
{
  for (int model = 0; model < 2; model++) {
    Complex<C> k;
    UT_CHECK(build_model<C>(k, model));
    TessCache<C> want;
    {
      litestl::task::ScopedBandCount one(1);
      want.build(k);
    }
    util::Vector<TessCache<C>> caches;
    for (const int n : {1, 2, 4, 12}) {
      litestl::task::ScopedBandCount sc(n);
      TessCache<C> tc;
      tc.build(k);
      UT_CHECK(tc.same_as(want));
      caches.append(tc);
    }
    /* the same edit, updated at each band count */
    for (uint32_t v = 0; v < k.verts.capacity(); v += 7) {
      auto p = k.pos(VertRef(v));
      p[2] = p[2] + test::pt<C>({0, 0, 3})[2];
      k.verts.template get<"pos">().set(v, p);
    }
    const util::Vector<uint32_t> rows = all_rows(k);
    const int bands[4] = {1, 2, 4, 12};
    for (int i = 0; i < 4; i++) {
      litestl::task::ScopedBandCount sc(bands[i]);
      caches[i].update(k, sp(rows));
      UT_CHECK(caches[i].same_as(caches[0]));
    }
    UT_CHECK(test::check_cache<C>(k, caches[3]) == 0);
  }
}

template <geom::CoordType C> void all()
{
  test_fixtures<C>();
  test_statuses<C>();
  test_update<C>();
  test_stale<C>();
  test_bands<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  all<double>();
  all<float>();
  all<geom::Lattice>();
  test_terrain();
  test_copies();
  test_grow();
  test_auto_compact();
  return ut_test_end();
}
