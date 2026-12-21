/* The editor's face BVH (plan 2026-11-26-bvh-stage-b W11b, §3.3, §4).
 *  - Random edits through the Editor on a city, and on the road over
 *    terrain (projected quads, a road surface with pcurves), (vertices moved, faces
 *    killed and added, edges split, arcs, undo and redo, sensors, a face
 *    attribute, wires, side hints), double and Lattice: after each,
 *    face_bvh() equals a fresh build (face_bvh_consistent: blocks, bounds,
 *    bad faces, invariants, the map, current), and every few edits all
 *    queries agree with a fresh tree. The faces come from the editor's own
 *    marks: a missing mark shows as a difference. Once with a flush after
 *    every edit, once after every third, undo and redo among them.
 *  - A face added, queried, undone and queried; the same inside a
 *    transaction, queried before its rollback.
 *  - Full builds counted: none for rebuild_regions or its undo; one for
 *    compact, one for its undo and one for its redo; one after a write from outside the
 *    editor, and one after an outside write of the skeleton tolerance.
 *  - A sensor moved gives update no face.
 *  - One cache (W1c): an attribute-only edit and its undo make no entry of
 *    the editor's TessCache again and rebuild no treelet; a vertex move
 *    makes exactly its faces again, and the BVH follows those rows only.
 *    The random runs check the cache against a fresh build too.
 *  - Copies from face_bvh(), with copies of the complex, answer as fresh
 *    trees of the copies after many more edits, and while another thread
 *    queries one the editor keeps editing.
 *  - A Global mark builds in full (no editor path writes the global group
 *    today, so EditBvh is driven directly).
 *  - Quality: scrambling loose triangles degrades the tree; with
 *    bvh_rebuild_degraded the flush rebuilds and counts it, without it the
 *    tree says degraded() and the caller's rebuild_face_bvh() clears it. */

#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

#include "gen/road_terrain.h"
#include "support/bvh_compare.h"
#include "support/bvh_edits.h"
#include "ubertopo/topo/edit/editor.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::bvh_edits;
using litestl::test::SplitMix64;
namespace rt = ubertopo::test::gen::rt;

namespace {

template <geom::CoordType C> int queries_against_fresh(const Complex<C> &k, const FaceBvh<C> &t, uint64_t seed, int n)
{
  FaceBvh<C> fresh;
  fresh.build(k);
  return test::compare_queries<C>(k, fresh, t, seed, n);
}

/* random edits on @p ed, checked after every @p per_flush; returns the
 * failures */
template <geom::CoordType C>
int random_run(Editor<C> &ed, uint64_t &next_id, uint64_t seed, int steps, int per_flush, int *kinds, int *qbad)
{
  Complex<C> &k = ed.complex();
  SplitMix64 r(seed);
  int bad = !ed.face_bvh_consistent();
  for (int s = 0; s < steps; s++) {
    kinds[random_edit<C>(ed, r, next_id)]++;
    if (s % per_flush == per_flush - 1) {
      bad += !ed.face_bvh_consistent();
      bad += !ed.tess_consistent();
      if (s % (6 * per_flush) == 6 * per_flush - 1) {
        *qbad += queries_against_fresh<C>(k, ed.face_bvh(), uint64_t(s), 30);
      }
    }
  }
  return bad;
}

template <geom::CoordType C> void test_random(int steps, int per_flush)
{
  City<C> city(5, 10);
  Editor<C> &ed = city.ed;
  int qbad = 0, kinds[kEditKinds] = {};
  const int bad = random_run<C>(ed, city.next_id, 31, steps, per_flush, kinds, &qbad);
  printf("  %d edits, %d per flush: %d not consistent, %d queries differ; %u full builds, %u for quality\n", steps,
         per_flush, bad, qbad, ed.face_bvh_builds(), ed.face_bvh_quality_rebuilds());
  UT_CHECK(bad == 0 && qbad == 0 && ed.face_bvh_stale_rebuilds() == 0);
  for (int i = 0; i < kEditKinds; i++) {
    UT_CHECK(kinds[i] > 0);
  }
}

/* the road over terrain: projected quads, a road surface with pcurves */
void test_road()
{
  rt::Plan plan;
  UT_CHECK(rt::plan_road(plan) == nullptr);
  rt::Model<double> m;
  UT_CHECK(rt::build_terrain(m));
  m.k.faces.group().template ensure<litestl::attr::Column<int32_t>>("tag");
  Editor<double> ed(m.k, &m.j);
  ed.options().validate = ValidateMode::None;
  UT_CHECK(rt::place_road(ed, m, plan) == EditCode::Ok);
  uint64_t next_id = 1u << 20;
  int qbad = 0, kinds[kEditKinds] = {};
  const int bad = random_run<double>(ed, next_id, 41, 90, 2, kinds, &qbad);
  printf("  road: 90 edits, 2 per flush: %d not consistent, %d queries differ; %u full builds\n", bad, qbad,
         ed.face_bvh_builds());
  UT_CHECK(bad == 0 && qbad == 0 && ed.face_bvh_stale_rebuilds() == 0);
}

template <geom::CoordType C> void test_transactions()
{
  City<C> city(7, 6);
  Editor<C> &ed = city.ed;
  Complex<C> &k = city.fx.k;
  ed.face_bvh();
  const uint32_t blocks = ed.face_bvh().block_count();
  /* added, queried, undone */
  const FaceRef f = add_triangle<C>(ed, {600, 0, 0}, city.next_id);
  UT_CHECK(!f.is_none() && ed.face_bvh().block_count() == blocks + 1 && ed.face_bvh_consistent());
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(ed.face_bvh().block_count() == blocks && ed.face_bvh_consistent());
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(ed.face_bvh().block_count() == blocks + 1 && ed.face_bvh_consistent());
  /* inside a transaction, then rolled back */
  ed.begin("outer");
  const FaceRef g = add_triangle<C>(ed, {700, 0, 0}, city.next_id);
  UT_CHECK(!g.is_none() && ed.face_bvh().block_count() == blocks + 2 && ed.face_bvh_consistent());
  EXPECT_EDIT(ed, ed.kill_face(f), EditCode::Ok);
  UT_CHECK(ed.face_bvh().block_count() == blocks + 1 && ed.face_bvh_consistent());
  EXPECT_EDIT(ed, ed.rollback(), EditCode::Ok);
  UT_CHECK(ed.face_bvh().block_count() == blocks + 1 && ed.face_bvh_consistent());
  UT_CHECK(queries_against_fresh<C>(k, ed.face_bvh(), 5, 60) == 0);
  UT_CHECK(ed.face_bvh_builds() == 1 && ed.face_bvh_stale_rebuilds() == 0);
}

template <geom::CoordType C> void test_builds()
{
  City<C> city(11, 6);
  Editor<C> &ed = city.ed;
  Complex<C> &k = city.fx.k;
  ed.face_bvh();
  UT_CHECK(ed.face_bvh_builds() == 1);
  EXPECT_EDIT(ed, ed.kill_face(FaceRef(3)), EditCode::Ok);
  EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == 1);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == 1);
  EXPECT_EDIT(ed, ed.compact(), EditCode::Ok);
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == 2);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == 3);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok); /* the barrier again */
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == 4);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == 5);
  /* a write from outside the editor, after a commit */
  EXPECT_EDIT(ed, ed.kill_face(FaceRef(4)), EditCode::Ok);
  ed.face_bvh();
  const uint32_t before = ed.face_bvh_builds();
  k.verts.template get<"pos">().set(0, test::pt<C>({-50, -50, -50}));
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == before + 1);
  /* an edit through the editor, then an outside write before the flush:
   * the marks alone would miss the outside write */
  EXPECT_EDIT(ed, ed.kill_face(FaceRef(5)), EditCode::Ok);
  k.verts.template get<"pos">().set(1, test::pt<C>({-60, -50, -50}));
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == before + 2);
  /* and of the skeleton tolerance, which every curved face reads */
  litestl::attr::PoolRef a;
  double s = 0;
  const EdgeRef e(0);
  const auto vs = k.edge_verts(e);
  EXPECT_EDIT(ed, test::arc_carrier(ed, vs[0], vs[1], 0.4, &a, &s), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(e, a, 0, s), EditCode::Ok);
  UT_CHECK(ed.face_bvh_consistent());
  const uint32_t before2 = ed.face_bvh_builds();
  k.global.template get<".g.skeleton_tol">().set(0, 0x1p-3);
  UT_CHECK(ed.face_bvh_consistent() && ed.face_bvh_builds() == before2 + 1 && ed.face_bvh_stale_rebuilds() == 0);
}

template <geom::CoordType C> void test_sensor()
{
  City<C> city(13, 4);
  Editor<C> &ed = city.ed;
  ed.face_bvh();
  VertRef v;
  EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({900, 900, 900}), test::pid(city.next_id++), &v), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_position(v, test::pt<C>({901, 900, 900})), EditCode::Ok);
  ed.face_bvh();
  UT_CHECK(ed.face_bvh_last_faces() == 0 && ed.face_bvh_builds() == 1);
  /* many writes to one row between flushes keep few marks */
  for (int i = 0; i < 20000; i++) {
    EXPECT_EDIT(ed, ed.set_position(v, test::pt<C>({900 + i % 7, 900, 900})), EditCode::Ok);
  }
  UT_CHECK(ed.face_bvh_marks() <= 8192);
  UT_CHECK(!ed.face_bvh().treelets().empty() && ed.face_bvh_consistent() && ed.face_bvh_builds() == 1);
}

/* an attribute T(f) doesn't read: no entry made again, no treelet rebuilt */
template <geom::CoordType C> void test_attribute()
{
  City<C> city(29, 6);
  Editor<C> &ed = city.ed;
  Complex<C> &k = city.fx.k;
  ed.face_bvh();
  const uint32_t tb = ed.tess_builds(), bb = ed.face_bvh_builds();
  const uint64_t gen = ed.tess().generation(), bv = ed.face_bvh_bounds_version();
  const int ci = k.faces.group().index_of("tag");
  UT_CHECK(ci >= 0);
  const int32_t v = 7;
  uint8_t bytes[sizeof(v)];
  std::memcpy(bytes, &v, sizeof(v));
  for (const bool undo : {false, true}) {
    if (undo) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    }
    else {
      EXPECT_EDIT(ed, ed.set_attr(Grp::Faces, 2, uint32_t(ci), bytes), EditCode::Ok);
      UT_CHECK(ed.face_bvh_marks() == 0); /* the write marks nothing; its undo does */
      ed.face_bvh();
      UT_CHECK(ed.tess().generation() == gen && ed.tess_builds() == tb && ed.face_bvh_builds() == bb);
      continue;
    }
    ed.face_bvh();
    UT_CHECK(ed.tess_last_update().changed.size() == 0 && !ed.tess_last_update().full);
    UT_CHECK(ed.tess().generation() == gen && ed.face_bvh_last_faces() == 0);
    UT_CHECK(ed.face_bvh_last_update().treelets.rebuilt == 0 && ed.face_bvh_bounds_version() == bv);
    UT_CHECK(ed.tess_builds() == tb && ed.face_bvh_builds() == bb && ed.face_bvh_consistent());
  }
  /* a lone triangle's vertex moved: that face only, in the cache and in the
   * tree (a building's vertex would bend its walls) */
  const FaceRef tri = add_triangle<C>(ed, {600, 600, 50}, city.next_id);
  UT_CHECK(!tri.is_none());
  ed.face_bvh();
  const VertRef at(face_verts<C>(k, tri)[0]);
  I3 g = grid_of<C>(k.pos(at));
  g[2] += 1;
  EXPECT_EDIT(ed, ed.set_position(at, test::pt<C>(g)), EditCode::Ok);
  ed.face_bvh();
  const size_t n = ed.tess_last_update().changed.size();
  UT_CHECK(n == 1 && ed.tess_last_update().changed[0] == tri.i && ed.face_bvh_last_faces() == n && ed.face_bvh_last_update().treelets.rebuilt > 0);
  UT_CHECK(ed.tess_builds() == tb && ed.face_bvh_builds() == bb && ed.face_bvh_consistent() && ed.tess_consistent());
}

template <geom::CoordType C> void test_copies()
{
  City<C> city(17, 8);
  Editor<C> &ed = city.ed;
  Complex<C> &k = city.fx.k;
  SplitMix64 r(3);
  std::vector<Complex<C>> ks;
  std::vector<FaceBvh<C>> ts;
  for (int s = 0; s < 60; s++) {
    random_edit<C>(ed, r, city.next_id);
    if (s % 15 == 0) {
      ts.push_back(ed.face_bvh());
      ks.push_back(k);
    }
  }
  int bad = 0;
  for (size_t i = 0; i < ts.size(); i++) {
    bad += !ts[i].current(ks[i]) + queries_against_fresh<C>(ks[i], ts[i], i, 40);
  }
  printf("  copies: %zu taken, %d differ\n", ts.size(), bad);
  UT_CHECK(bad == 0);
  /* queried on another thread while the editor goes on */
  const Complex<C> kc = k;
  const FaceBvh<C> tc = ed.face_bvh();
  FaceBvh<C> fresh;
  fresh.build(kc);
  std::atomic<bool> stop{false};
  std::atomic<int> rounds{0}, tbad{0};
  std::thread th([&] {
    for (uint64_t i = 0; !stop.load(); i++) {
      tbad += test::compare_queries<C>(kc, fresh, tc, i, 10);
      rounds++;
    }
  });
  for (int s = 0; s < 60; s++) {
    random_edit<C>(ed, r, city.next_id);
    ed.face_bvh();
  }
  /* under load the edits can finish before the thread's first round */
  while (rounds.load() == 0) {
    std::this_thread::yield();
  }
  stop = true;
  th.join();
  printf("  copies: %d rounds on another thread, %d differ\n", rounds.load(), tbad.load());
  UT_CHECK(tbad == 0 && rounds > 0 && tc.current(kc) && ed.face_bvh_stale_rebuilds() == 0);
}

template <geom::CoordType C> void test_global()
{
  City<C> city(23, 4);
  const Complex<C> &k = city.fx.k;
  EditTess<C> t; /* the marks are the cache's (W1c) */
  EditBvh<C> b;
  b.flush(k, t, true);
  t.mark(Grp::Global, 0);
  b.flush(k, t, true);
  UT_CHECK(b.builds() == 2 && t.builds() == 2 && b.same_as_fresh(k));
  t.mark(Grp::Shells, 0); /* maps to no face */
  b.flush(k, t, true);
  UT_CHECK(b.builds() == 2 && t.builds() == 2 && b.last_faces() == 0 && b.same_as_fresh(k));
}

template <geom::CoordType C> void test_quality(bool rebuild)
{
  City<C> city(19, 4);
  Editor<C> &ed = city.ed;
  Complex<C> &k = city.fx.k;
  ed.options().bvh_rebuild_degraded = rebuild;
  std::vector<FaceRef> tris;
  for (int i = 0; i < 64; i++) {
    tris.push_back(add_triangle<C>(ed, {700 + 7 * (i % 8), 7 * (i / 8), 50}, city.next_id));
  }
  ed.rebuild_face_bvh();
  SplitMix64 r(5);
  bool degraded = false;
  for (const FaceRef f : tris) {
    const I3 d = {r.range(-3000, 3000), r.range(-3000, 3000), r.range(-300, 300)};
    ed.begin("scramble");
    for (const uint32_t v : face_verts<C>(k, f)) {
      I3 g = grid_of<C>(k.pos(VertRef(v)));
      for (size_t i = 0; i < 3; i++) {
        g[i] += d[i];
      }
      EXPECT_EDIT(ed, ed.set_position(VertRef(v), test::pt<C>(g)), EditCode::Ok);
    }
    UT_CHECK(ed.commit() == EditCode::Ok);
    degraded = degraded || ed.face_bvh().degraded();
  }
  UT_CHECK(ed.face_bvh_consistent());
  printf("  quality, rebuild %d: %u quality rebuilds, degraded seen %d\n", int(rebuild), ed.face_bvh_quality_rebuilds(),
         int(degraded));
  if (rebuild) {
    UT_CHECK(ed.face_bvh_quality_rebuilds() > 0 && !degraded);
  }
  else {
    UT_CHECK(ed.face_bvh_quality_rebuilds() == 0 && degraded);
    ed.rebuild_face_bvh();
    UT_CHECK(!ed.face_bvh().degraded());
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_random<double>(150, 1);
  test_random<double>(150, 3);
  test_random<geom::Lattice>(100, 1);
  test_road();
  test_transactions<double>();
  test_builds<double>();
  test_builds<geom::Lattice>();
  test_sensor<double>();
  test_attribute<double>();
  test_attribute<geom::Lattice>();
  test_copies<double>();
  test_global<double>();
  test_quality<double>(true);
  test_quality<double>(false);
  return ut_test_end();
}
