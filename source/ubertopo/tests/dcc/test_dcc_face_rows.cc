/* Spatial's Face queries through the editor's face BVH (plan
 * 2026-12-20-spatial-face-bvh): the tree's answers against the scan's on
 * sheets large enough for many treelets, with faces without T(f) among them;
 * ties; edits, undo, deleted faces and open transactions; and when a query
 * takes the tree. The small fixtures' oracles (test_dcc_pick,
 * test_dcc_region, test_dcc_spatial) run both ways too. */

#include "pick_fixtures.h"

#include "../gen/bench_models.h"

#include <algorithm>
#include <tuple>

namespace {

using dcc::FaceSearch;
using Kept = std::vector<std::tuple<int, int32_t, double, double>>;
using Near = std::vector<std::pair<int32_t, double>>;
using Rows = std::vector<int32_t>;

dcc::SpatialCache<C> &cache(PickScene &s)
{
  return s.block().spatial_cache();
}

/** A sheet of n x n quads of 256 units, random heights. */
Complex<C> sheet(int n)
{
  Complex<C> k;
  UT_CHECK(test::bench::build_terrain(k, n));
  return k;
}

/* Model's integer coordinates are in units of this many metres. */
double unit()
{
  return test::gen::gpt<C>({1024, 0, 0})[0] / 1024;
}

/** n x n flat quads of 256 units about the origin, @p gap apart (0: sharing
 * their edges). */
Complex<C> flat(int n, int gap = 0)
{
  Complex<C> k;
  test::gen::Model<double> m(ident::derive(ident::tag::TestOnly, std::string_view("flat-sheet")));
  const int64_t step = 256 + gap;
  for (int j = 0; j < n; j++) {
    for (int i = 0; i < n; i++) {
      const int64_t x = (i - n / 2) * step, y = (j - n / 2) * step;
      m.face({{{x, y, 0}, {x + 256, y, 0}, {x + 256, y + 256, 0}, {x, y + 256, 0}}}, m.outside(), m.outside());
    }
  }
  UT_CHECK(test::bench::finish(m, k));
  return k;
}

/** The live faces without T(f). */
int bad_faces(PickScene &s)
{
  const dcc::SpatialCache<C> &sc = sd::current(s.block());
  int n = 0;
  s.k().faces.for_each_live([&](uint32_t f) { n += !sd::FaceShapes<C>(sc, f).tris; });
  return n;
}

/** Makes every @p step-th face of flat(n, gap) cross itself, as bowtie()
 * does: its lower right corner goes over its upper side. */
void cross_some(PickScene &s, uint32_t step)
{
  std::vector<uint32_t> corners;
  s.k().faces.for_each_live([&](uint32_t f) {
    if (f % step != step / 2) {
      return;
    }
    const std::vector<d3> l = outer_loop(s.k(), f);
    const d3 *low = &l[0];
    for (const d3 &p : l) {
      low = p[0] - p[1] > (*low)[0] - (*low)[1] ? &p : low;
    }
    corners.push_back(vertex_at(s.k(), *low));
  });
  edit(s.block(), [&](Editor<C> &ed) {
    for (uint32_t v : corners) {
      const d3 p = pos(ed.complex(), v);
      const EditCode c =
          ed.set_position(VertRef(v), test::fpt<C>(p[0] - 128 * unit(), p[1] + 320 * unit(), p[2]));
      if (c != EditCode::Ok) {
        fprintf(stderr, "  set_position: %s\n", topo::edit_code_name(c));
        return c;
      }
    }
    return EditCode::Ok;
  });
}

struct Counts {
  int pick_hits = 0, region_some = 0, region_rows = 0, near_hits = 0, differ = 0;
};

/** The three queries by scan, by tree, and by tree within the budget, from @p rounds random views. */
Counts compare(PickScene &s, int rounds, uint64_t seed)
{
  const cd::Box3d box = sd::current(s.block()).box;
  d3 mid, ext;
  for (int a = 0; a < 3; a++) {
    mid[a] = (box.min[a] + box.max[a]) / 2;
    ext[a] = box.max[a] - box.min[a];
  }
  const double size = std::max({ext[0], ext[1], ext[2]});
  std::mt19937_64 rng(seed);
  auto uni = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
  const ComplexBlock<C> &b = s.block();
  auto both = [&](auto &&query) {
    cache(s).face_search = FaceSearch::Scan;
    const auto want = query();
    cache(s).face_search = FaceSearch::Tree;
    auto got = query();
    cache(s).face_search = FaceSearch::Auto;
    if (got == want) {
      got = query(); /* the tree is there: now with the budget */
    }
    return std::make_pair(want, got);
  };
  Counts n;
  for (int round = 0; round < rounds; round++) {
    Cam c;
    c.ortho = rng() % 3 == 0;
    c.target = d3(mid[0] + uni(-0.4, 0.4) * ext[0], mid[1] + uni(-0.4, 0.4) * ext[1], mid[2]);
    const double dist = size * uni(0.05, 1.5);
    c.eye = d3(c.target[0] + uni(-1, 1) * dist, c.target[1] + uni(-1, 1) * dist, c.target[2] + uni(0.2, 1) * dist);
    c.up = d3(0.1, 1, 0.05);
    c.half = size * uni(0.05, 0.6);
    c.z_near = c.ortho ? -size * 2 : size * 1e-4;
    c.z_far = rng() % 2 ? dist * uni(0.5, 2) : size * 100;
    const cd::ViewMath view = view_of(c);

    cd::PickOptions o = options(uni(0, 12), rng() % 2 ? ~0u : bit(cd::ElementDomain::Point), rng() % 4 != 0);
    const cd::PickCursor cur(view, uni(0, 800), uni(0, 600), o);
    const cd::PickQuery pq(cur, identity());
    const auto [pw, pg] = both([&] {
      cd::PickSink sink(pq);
      sd::pick(b, pq, sink);
      Kept kept;
      for (const auto &x : sink.kept()) {
        kept.emplace_back(int(x.hit.domain), x.hit.element, x.hit.distance, x.hit.viewDistance);
      }
      kept.emplace_back(-1, -1, sink.occluder().viewDistance, sink.occluder().behind);
      return kept;
    });
    n.pick_hits += pw.size() > 1;
    n.differ += pw != pg;

    const double hw = std::pow(10.0, uni(0, 2.6)), hh = std::pow(10.0, uni(0, 2.6));
    const double x = uni(0, 800), y = uni(0, 600);
    const cd::RegionQuery rq(view.regionFromRect(x - hw, y - hh, x + hw, y + hh), identity());
    const auto [rw, rg] = both([&] {
      const auto v = sd::elements_in_region(b, rq, cd::ElementDomain::Face);
      return Rows(v.begin(), v.end());
    });
    n.region_some += !rw.empty();
    n.region_rows += int(rw.size());
    n.differ += rw != rg;
    UT_CHECK(std::is_sorted(rg.begin(), rg.end()));

    cd::NearestOptions no;
    no.domain = cd::ElementDomain::Face;
    no.maxCount = 1 + int(rng() % 6);
    const d3 p(mid[0] + uni(-0.6, 0.6) * ext[0], mid[1] + uni(-0.6, 0.6) * ext[1], mid[2] + uni(-0.1, 0.1) * size);
    const double radius = rng() % 4 == 0 ? INFINITY : size * std::pow(10.0, uni(-2, 1));
    const cd::NearQuery nq(p, radius, no, identity());
    const auto [nw, ng] = both([&] {
      cd::NearSink sink(nq);
      sd::closest_elements(b, nq, sink);
      Near hits;
      for (const cd::NearHit &h : sink.hits()) {
        hits.emplace_back(h.element, h.distance);
      }
      return hits;
    });
    n.near_hits += !nw.empty();
    n.differ += nw != ng;
  }
  UT_CHECK(cache(s).has_faces);
  return n;
}

/* ---- B2: many faces, some without T(f) ---- */

void test_many_faces()
{
  PickScene hills(sheet(50));
  UT_CHECK(compare(hills, 150, 70).differ == 0);
  PickScene s(flat(50, 144));
  cross_some(s, 101);
  const int bad = bad_faces(s);
  UT_CHECK(bad >= 10);
  const Counts n = compare(s, 250, 71);
  UT_CHECK(cache(s).faces.treelets().treelet_count() > 8);
  UT_CHECK(cache(s).faces.bad_faces() == uint32_t(bad));
  printf("  sheet of 2500: %d without T(f); %d picks with hits, %d regions with %d rows, %d nearest with hits\n", bad,
         n.pick_hits, n.region_some, n.region_rows, n.near_hits);
  UT_CHECK(n.differ == 0);
  UT_CHECK(n.pick_hits >= 60 && n.region_some >= 60 && n.near_hits >= 60);

  /* the faces without T(f) are found by their loops, through the tree */
  cache(s).face_search = FaceSearch::Tree;
  int found = 0;
  std::vector<uint32_t> rows;
  s.k().faces.for_each_live([&](uint32_t f) { rows.push_back(f); });
  for (uint32_t f : rows) {
    const sd::FaceShapes<C> r(sd::current(s.block()), f);
    if (r.tris) {
      continue;
    }
    d3 on(0, 0, 0);
    r.each([&](const d3 *p) {
      on = p[0];
      return false;
    });
    cd::NearestOptions no;
    no.domain = cd::ElementDomain::Face;
    no.maxCount = 64;
    const cd::NearQuery q(on, unit(), no, identity());
    cd::NearSink sink(q);
    sd::closest_elements(s.block(), q, sink);
    for (const cd::NearHit &h : sink.hits()) {
      found += h.element == int32_t(f);
    }
  }
  UT_CHECK(found == bad);
}

/* Few faces of many blocks: every search meets a face many times, and wide
 * ones spend their budget and scan the rest. */
void test_large_faces()
{
  PickScene s(terrain());
  const Counts n = compare(s, 150, 72);
  const uint32_t rows = cache(s).tess.rows(), blocks = cache(s).faces.block_count();
  printf("  terrain of %u: %u blocks; %d picks with hits, %d regions with %d rows, %d nearest with hits\n", rows, blocks,
         n.pick_hits, n.region_some, n.region_rows, n.near_hits);
  UT_CHECK(n.differ == 0);
  UT_CHECK(blocks > 20 * rows);
  UT_CHECK(cache(s).faces.treelets().top().node_count() * 4 > rows * 4 / sd::kRowsPerNode); /* past the budget */
  UT_CHECK(n.pick_hits >= 30 && n.region_some >= 30 && n.near_hits >= 30);
}

/* ---- B3: ties go to the lowest rows ---- */

void test_ties()
{
  /* 4 x 4 separate unit squares, 3 apart: every one's plane is z = 0, and the
   * middle is as far from four of them */
  PickScene s(build([](Editor<C> &ed) {
    for (int i = 0; i < 16; i++) {
      square(ed, 3 * (i % 4), 3 * (i / 4), 0, 1, 1000 + 20 * uint64_t(i), true);
    }
  }));
  for (const FaceSearch how : {FaceSearch::Scan, FaceSearch::Tree}) {
    (void)sd::current(s.block());
    cache(s).face_search = how;
    for (const double z : {0.0, 2.0}) {
      for (int count : {1, 2, 3, 4}) {
        cd::NearestOptions no;
        no.domain = cd::ElementDomain::Face;
        no.maxCount = count;
        const cd::NearQuery q(d3(5, 5, z), 10, no, identity());
        cd::NearSink sink(q);
        sd::closest_elements(s.block(), q, sink);
        Rows got;
        for (const cd::NearHit &h : sink.hits()) {
          got.push_back(h.element);
        }
        const Rows middle = {5, 6, 9, 10}; /* faces are made in row order */
        UT_CHECK(got == Rows(middle.begin(), middle.begin() + count));
      }
    }
  }
}

/** At a vertex of four quads, at the origin: every distance is 0, and the
 * sink's radius is exactly that once it is full, so a face that is as near
 * is found only if it isn't skipped. */
void test_ties_at_a_vertex()
{
  PickScene s(flat(40));
  (void)sd::current(s.block());
  cd::NearestOptions no;
  no.domain = cd::ElementDomain::Face;
  Rows around;
  for (const FaceSearch how : {FaceSearch::Scan, FaceSearch::Tree}) {
    cache(s).face_search = how;
    for (int count : {8, 4, 3, 2, 1}) {
      no.maxCount = count;
      const cd::NearQuery q(d3(0, 0, 0), 10 * unit(), no, identity());
      cd::NearSink sink(q);
      sd::closest_elements(s.block(), q, sink);
      Rows got;
      for (const cd::NearHit &h : sink.hits()) {
        got.push_back(h.element);
      }
      if (around.empty()) {
        around = got;
        UT_CHECK(around.size() == 4 && std::is_sorted(around.begin(), around.end()));
      }
      UT_CHECK(got == Rows(around.begin(), around.begin() + std::min<size_t>(size_t(count), around.size())));
      UT_CHECK(count == 8 || sink.radius() == 0);
    }
  }
}

/* ---- B4: after edits, undo, a deleted face, and inside a transaction ---- */

void test_edits()
{
  PickScene s(flat(24, 144));
  ComplexBlock<C> &b = s.block();
  UT_CHECK(compare(s, 20, 81).differ == 0);
  cross_some(s, 97);
  UT_CHECK(!sd::current(b).has_faces); /* a refill drops the tree */
  UT_CHECK(compare(s, 20, 82).differ == 0);
  {
    auto ed = dcc::test_access::mutable_editor(b);
    UT_CHECK(ed->undo() == EditCode::Ok);
  }
  UT_CHECK(bad_faces(s) == 0 && compare(s, 20, 83).differ == 0);
  uint32_t dead = UINT32_MAX;
  s.k().faces.for_each_live([&](uint32_t f) { dead = dead == UINT32_MAX && f >= 100 ? f : dead; });
  edit(b, [&](Editor<C> &ed) { return ed.kill_face(FaceRef(dead)); });
  UT_CHECK(compare(s, 20, 84).differ == 0);

  /* a drag: an open transaction, and a savepoint set and rolled back at each
   * tick. The tree follows by updates: nothing is built again. */
  const uint32_t trees = b.editor().face_bvh_builds(), caches = b.editor().tess_builds();
  uint32_t v = 0, seen = 0;
  s.k().verts.for_each_live([&](uint32_t x) { v = seen++ == 300 ? x : v; });
  const d3 p = pos(s.k(), v);
  auto ed = dcc::test_access::mutable_editor(b);
  ed->options().validate = ValidateMode::None;
  UT_CHECK(ed->begin("drag") == EditCode::Ok);
  for (int tick = 0; tick < 6; tick++) {
    UT_CHECK(ed->begin("live") == EditCode::Ok);
    UT_CHECK(ed->set_position(VertRef(v), test::fpt<C>(p[0] + 5 * (tick + 1) * unit(), p[1], p[2])) == EditCode::Ok);
    UT_CHECK(compare(s, 4, 90 + uint64_t(tick)).differ == 0);
    UT_CHECK(b.editor().face_bvh_last_faces() > 0 && b.editor().face_bvh_last_faces() <= 4);
    UT_CHECK(ed->rollback() == EditCode::Ok);
    UT_CHECK(compare(s, 4, 190 + uint64_t(tick)).differ == 0);
  }
  UT_CHECK(ed->rollback() == EditCode::Ok);
  UT_CHECK(compare(s, 10, 85).differ == 0);
  UT_CHECK(b.editor().face_bvh_builds() == trees && b.editor().tess_builds() == caches);
  UT_CHECK(ed->face_bvh_consistent());
}

/* ---- B5: when a query takes the tree ---- */

void face_query(PickScene &s)
{
  cd::NearestOptions no;
  no.domain = cd::ElementDomain::Face;
  const cd::NearQuery q(d3(0, 0, 0), 1.0, no, identity());
  cd::NearSink sink(q);
  sd::closest_elements(s.block(), q, sink);
}

void test_policy()
{
  PickScene small(two_triangles());
  for (uint32_t i = 0; i < 2 * sd::kScansFirst + 2; i++) {
    face_query(small);
  }
  UT_CHECK(!cache(small).has_faces && small.block().editor().face_bvh_builds() == 0);

  PickScene s(sheet(50));
  ComplexBlock<C> &b = s.block();
  const auto bump = [&] {
    const d3 p = pos(s.k(), 5);
    edit(b, [&](Editor<C> &ed) { return ed.set_position(VertRef(5), test::fpt<C>(p[0], p[1], p[2] + 1)); });
    (void)sd::local_bounds(b);
    UT_CHECK(!cache(s).has_faces && cache(s).face_scans == 0); /* a refill drops the tree */
  };
  UT_CHECK(sd::current(b).tess.rows() == 2500 && cache(s).tris == 5000);
  /* built once the scans have cost as much, edits between them or not */
  const int scans = int(sd::kBuildRows * 5000 / 2500);
  for (int i = 0; i < scans; i++) {
    if (i == scans / 2) {
      bump();
    }
    face_query(s);
    UT_CHECK(!cache(s).has_faces && b.editor().face_bvh_builds() == 0);
  }
  face_query(s);
  UT_CHECK(cache(s).has_faces && b.editor().face_bvh_builds() == 1);
  /* then taken again after each refill, once a few queries have scanned */
  for (int round = 0; round < 2; round++) {
    bump();
    for (uint32_t i = 0; i < sd::kScansFirst; i++) {
      face_query(s);
      (void)sd::local_bounds(b);
      UT_CHECK(!cache(s).has_faces);
    }
    face_query(s);
    UT_CHECK(cache(s).has_faces && b.editor().face_bvh_builds() == 1);
  }
  sd::invalidate(b, 0);
  UT_CHECK(!cache(s).has_faces && cache(s).face_scans == 0);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_many_faces();
  test_large_faces();
  test_ties();
  test_ties_at_a_vertex();
  test_edits();
  test_policy();
  return ut_test_end();
}
