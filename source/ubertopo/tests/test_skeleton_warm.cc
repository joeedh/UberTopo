/* Skeleton::warm() and TessCache::build() prepare each curve and surface once
 * and work in parallel (plan 2026-12-25-terrain-and-road, stage 1). Here they
 * are compared, bit for bit, with the slow way: a skeleton that is read edge
 * by edge and face by face, so that each read prepares its own evaluator.
 *  - positions, ids, owners, failures, at 1, 2 and 8 bands; triangles against
 *    FaceTess; the spaces at 1 and 8 bands;
 *  - on tiles of ground with a road and slopes, a road's sheet, a sheet on a
 *    heightfield, strips and wires with arcs that share a curve;
 *  - on wrong curve and surface refs, whose issues stay as they were;
 *  - faces prepared before their edges are flattened;
 *  - after an edit, its undo and its redo. */

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "gen/terrain_tile.h"
#include "litestl/util/task.h"
#include "support/curve_fixture.h"
#include "support/edit_fixture.h"
#include "support/road_sheet.h"
#include "support/terrain_sheet.h"
#include "support/tess_cache_check.h"
#include "support/tess_cache_fixtures.h"
#include "ubertopo/topo/face_skeleton.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/tess_cache.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::attr::PoolRef;
namespace util = litestl::util;
namespace tile = test::gen::tile;

namespace {


/* the slow way: every edge, then every face, each read by itself, by row */
template <geom::CoordType C> void read_all(const Complex<C> &k, Skeleton<C> &sk)
{
  k.edges.for_each_live([&](uint32_t e) { (void)sk.interior(EdgeRef(e)); });
  k.faces.for_each_live([&](uint32_t f) { (void)sk.face_points(FaceRef(f)); });
}

bool same_ids(std::span<const uint32_t> a, std::span<const uint32_t> b)
{
  return a.size() == b.size() && (a.empty() || memcmp(a.data(), b.data(), a.size_bytes()) == 0);
}

/* the number of differences between two skeletons that have read everything */
template <geom::CoordType C> int differences(const Complex<C> &k, Skeleton<C> &a, Skeleton<C> &b)
{
  if (a.extra_count() != b.extra_count()) {
    return 1;
  }
  int bad = a.failed() != b.failed();
  for (uint32_t i = 0; i < a.extra_count(); i++) {
    const uint32_t id = a.vertex_count() + i;
    bad += memcmp(&a.pos(id), &b.pos(id), sizeof(geom::Point<C>)) != 0;
    bad += a.edge_of(id) != b.edge_of(id) || a.face_of_point(id) != b.face_of_point(id);
  }
  k.edges.for_each_live([&](uint32_t e) {
    bad += !same_ids(a.interior(EdgeRef(e)), b.interior(EdgeRef(e)));
    bad += a.edge_failed(EdgeRef(e)) != b.edge_failed(EdgeRef(e));
  });
  k.faces.for_each_live([&](uint32_t f) { bad += !same_ids(a.face_points(FaceRef(f)), b.face_points(FaceRef(f))); });
  return bad;
}

/* everything about k's current state; returns the skeleton's extra points.
 * brief leaves out the faces prepared before their edges, slow on a tile */
template <geom::CoordType C> uint32_t check(const Complex<C> &k, const char *what, bool brief = false)
{
  Skeleton<C> slow(k);
  read_all(k, slow);
  TessCache<C> first;
  int bad = 0;
  for (const int n : {1, 2, 8}) {
    const litestl::task::ScopedBandCount bands(n);
    Skeleton<C> sk(k);
    sk.warm();
    sk.freeze(); /* nothing is missing: a read would abort */
    bad += differences(k, slow, sk);
    TessCache<C> tc;
    tc.build(k);
    if (n == 1) {
      bad += test::check_cache<C>(k, tc);
      first = tc;
    }
    bad += !tc.same_as(first);
  }
  /* faces before edges: each face flattens its own, in the order of the list */
  if (!brief) {
    std::vector<uint32_t> faces;
    k.faces.for_each_live([&](uint32_t f) { faces.push_back(f); });
    Skeleton<C> by_face(k), listed(k);
    for (const uint32_t f : faces) {
      (void)by_face.face_points(FaceRef(f));
    }
    listed.prepare_face_points(faces);
    bad += differences(k, by_face, listed);
  }
  UT_CHECK(bad == 0);
  if (bad) {
    fprintf(stderr, "  -> %s: %d differences\n", what, bad);
  }
  return slow.extra_count();
}

/* a complex's spaces are the same at 1 and 8 bands: the issues and the bytes */
template <geom::CoordType C> void check_regions(const Complex<C> &k, const char *what)
{
  litestl::io::ByteWriter w[2];
  RegionReport rep[2];
  for (int i = 0; i < 2; i++) {
    const litestl::task::ScopedBandCount bands(i ? 8 : 1);
    Complex<C> c = k;
    (void)build_regions(c, rep[i]);
    k.faces.for_each_live([&](uint32_t f) {
      for (int side = 0; side < 2; side++) {
        w[i].u32(c.region(FaceRef(f), side).i);
        w[i].u32(c.shell(FaceRef(f), side).i);
      }
    });
    (void)try_write(c, w[i]); /* false, and nothing written, with a wrong ref */
  }
  bool same = w[0].size() == w[1].size() && memcmp(w[0].data(), w[1].data(), size_t(w[0].size())) == 0;
  same = same && rep[0].issues.size() == rep[1].issues.size() && rep[0].regions == rep[1].regions;
  for (int i = 0; same && i < int(rep[0].issues.size()); i++) {
    same = rep[0].issues[i].code == rep[1].issues[i].code && rep[0].issues[i].index == rep[1].issues[i].index;
  }
  UT_CHECK(same);
  if (!same) {
    fprintf(stderr, "  -> the spaces of %s\n", what);
  }
}

void test_tiles()
{
  tile::TileOptions a, b;
  a.blocks = 8;
  a.wave = 3;
  a.wave_length = 260;
  b = a;
  b.solid = false;
  b.wave = 5;
  b.wave_length = 190;
  b.verge = 2;
  for (const tile::TileOptions &o : {a, b}) {
    tile::TilePlan p;
    const char *e = tile::plan_tile(o, p);
    UT_CHECK(e == nullptr);
    Complex<geom::Lattice> k;
    e = e ? e : tile::build_tile(p, k);
    UT_CHECK(e == nullptr);
    if (e) {
      fprintf(stderr, "  -> %s\n", e);
      return;
    }
    RegionReport rr;
    UT_CHECK(build_regions(k, rr));
    UT_CHECK(rr.regions == (o.solid ? 2u : 1u));
    UT_CHECK(check(k, "a tile", true) > 5000);
    check_regions(k, "a tile");
    if (!o.solid) { /* the tile itself is sound; the solid one takes longer */
      const ValidationReport v = validate(k, ValidateLevel::Embedding);
      UT_CHECK(v.ok());
      if (!v.ok()) {
        v.print(stderr);
      }
    }
  }
}

/* gives every face the surface @p field and every edge a curve on it, in one
 * transaction. Unlike build_terrain it doesn't validate, which takes long */
void lay_on(test::TerrainSheet &ts, PoolRef field)
{
  Editor<double> ed(ts.k(), &ts.fx.j);
  ed.options().validate = ValidateMode::None;
  UT_CHECK(ed.begin() == EditCode::Ok);
  for (const EdgeRef e : ts.all_edges()) {
    EXPECT_EDIT(ed, ed.set_edge_curve(e, ts.drape(e, field), 0, 1), EditCode::Ok);
  }
  for (const auto &column : ts.f) {
    for (const FaceRef f : column) {
      EXPECT_EDIT(ed, ed.set_face_surface(f, field, false), EditCode::Ok);
    }
  }
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
}

void test_sheets(test::TerrainSheet &ts)
{
  test::Sheet sh;
  UT_CHECK(test::build_sheet(sh));
  UT_CHECK(check(sh.k(), "a road's sheet") > 50);
  check_regions(sh.k(), "a road's sheet");
  UT_CHECK(check(ts.k(), "a sheet on a heightfield") > 100);
  check_regions(ts.k(), "a sheet on a heightfield");
}

/* a strip with an arc, and three wires: two on one curve, one on its own */
template <geom::CoordType C> void test_wires()
{
  test::Fixture<C> fx;
  test::Strip st;
  UT_CHECK(test::build_strip<C>(fx, &st));
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  VertRef v[4];
  const double x[4] = {600, 700, 800, 900};
  for (int i = 0; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(x[i], 200, 500), test::pid(8100 + uint64_t(i)), &v[i]), EditCode::Ok);
  }
  PoolRef shared, own;
  double len = 0, len2 = 0;
  EXPECT_EDIT(ed, test::arc_carrier(ed, v[0], v[1], 0.8, &shared, &len), EditCode::Ok);
  EXPECT_EDIT(ed, test::arc_carrier(ed, v[2], v[3], -0.5, &own, &len2), EditCode::Ok);
  EdgeRef e[3];
  EXPECT_EDIT(ed, ed.make_edge(v[0], v[1], ident::kNoId, &e[0]), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_edge(v[1], v[2], ident::kNoId, &e[1]), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_edge(v[2], v[3], ident::kNoId, &e[2]), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(e[0], shared, 0, len), EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_edge_curve(e[2], own, 0, len2), EditCode::Ok);
  /* the second use of the shared curve, backwards. Its ends lie elsewhere,
   * which only validation minds */
  fx.k.edges.template get<".e.curve">().set(e[1].i, shared);
  fx.k.edges.template get<".e.range">().set(e[1].i, litestl::math::double2(len, 0));
  UT_CHECK(check(fx.k, "wires") > 10);
  check_regions(fx.k, "wires");
}

/* wrong refs and ranges: the edges that fail, and validation's issues */
void test_wrong_inputs(test::TerrainSheet &ts)
{
  using V = ValidateCode;
  struct Issue {
    V code;
    uint32_t index;
  };
  const uint32_t f = ts.f[1][2].i, f2 = ts.f[3][3].i;
  const uint32_t e = ts.edge(ts.v[1][1], ts.v[1][2]).i, e2 = ts.edge(ts.v[2][1], ts.v[2][2]).i;
  const std::vector<Issue> want[5] = {
      {{V::SurfaceKind, f}, {V::SurfaceKind, f2}},
      {{V::CurveKind, e}, {V::CurveKind, e2}, {V::SkeletonDegenerate, e}, {V::SkeletonDegenerate, e2}},
      {{V::SurfaceKind, f}},
      {{V::CurveKind, e}, {V::SkeletonDegenerate, e}},
      {{V::CurveRange, e}, {V::SkeletonDegenerate, e}}};
  for (int which = 0; which < 5; which++) {
    Complex<double> k = ts.k();
    auto &surf = k.faces.get<".f.surface">();
    auto &curve = k.edges.get<".e.curve">();
    bool fails = false;
    PoolRef dead_surface = ts.field, dead_curve = curve[e];
    dead_surface.slot = 1000;
    dead_curve.slot = 1000;
    if (which == 0) { /* a surface that isn't there, on two faces */
      surf.set(f, dead_surface);
      surf.set(f2, dead_surface);
    }
    else if (which == 1) { /* a curve that isn't there, on two edges */
      curve.set(e, dead_curve);
      curve.set(e2, dead_curve);
      fails = true;
    }
    else if (which == 2) { /* a curve as a surface */
      surf.set(f, curve[e]);
    }
    else if (which == 3) { /* a surface as a curve */
      curve.set(e, ts.field);
      fails = true;
    }
    else { /* an empty range */
      k.edges.get<".e.range">().set(e, litestl::math::double2(0.5, 0.5));
      fails = true;
    }
    check(k, "wrong inputs");
    check_regions(k, "wrong inputs");
    Skeleton<double> sk(k);
    sk.warm();
    UT_CHECK(sk.failed() == fails && sk.edge_failed(EdgeRef(e)) == fails);
    const ValidationReport v = validate(k, ValidateLevel::Global);
    bool same = v.total == want[which].size();
    for (uint32_t i = 0; same && i < v.total; i++) {
      same = v.issues[int(i)].code == want[which][i].code && v.issues[int(i)].index == want[which][i].index;
    }
    UT_CHECK(same);
    if (!same) {
      fprintf(stderr, "  -> wrong input %d\n", which);
      v.print(stderr);
    }
  }
}

/* an edit that interns a curve and a surface, its undo and its redo */
void test_edits(test::TerrainSheet &ts)
{
  auto &k = ts.k();
  TessCache<double> kept;
  kept.refresh(k);
  auto matches = [&](const char *what) {
    check(k, what);
    TessCache<double> fresh;
    fresh.build(k);
    kept.refresh(k);
    UT_CHECK(kept.same_entries(fresh));
    return test::cache_digest(fresh);
  };
  const uint64_t before = matches("before the edit");
  lay_on(ts, ts.intern_field(1));
  const uint64_t after = matches("after the edit");
  UT_CHECK(after != before);
  Editor<double> ed(k, &ts.fx.j);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(matches("after undo") == before);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(matches("after redo") == after);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_tiles();
  test::TerrainSheet ts;
  UT_CHECK(test::build_terrain(ts, false));
  ts.field = ts.intern_field();
  lay_on(ts, ts.field);
  test_sheets(ts);
  test_wires<double>();
  test_wires<float>();
  test_wires<geom::Lattice>();
  test_wrong_inputs(ts);
  test_edits(ts);
  return ut_test_end();
}
