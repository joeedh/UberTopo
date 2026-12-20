/* Spatial and Invalidation of complex blocks (plan 2026-12-01-complex-spatial,
 * stage SP1): bounds and nearest elements against fresh scans, the cache
 * through commands, the notices that keep coredcc's scene current, and the
 * scene itself. */

#include "dcc_rig.h"
#include "dcc_test_access.h"
#include "spatial_check.h"

#include "../support/curve_fixture.h"
#include "../support/terrain_sheet.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/scene/builtins.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/nearest.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include <random>

namespace {

namespace sd = dcc::spatial_detail;
using d3 = litestl::math::double3;

/* ---- oracles: a fresh scan, by other routes than the cache's ---- */

using test::entries_fresh;
using test::fresh_bounds;
using test::same_box;

/* The nearest point of every element, given to a sink without pruning, in
 * ascending rows: what closestElements must leave in its sink. */
void brute_nearest(const Complex<C> &k, const cd::NearQuery &q, cd::NearSink &sink)
{
  const d3 &p = q.point();
  Skeleton<C> sk(k);
  auto nearest_of = [&](const std::vector<d3> &pts, bool tris) {
    d3 best = pts[0];
    double bd = sd::dist2(best, p);
    const size_t step = tris ? 3 : 2;
    for (size_t i = 0; i + step <= pts.size(); i += step) {
      const d3 c = tris ? sd::closest_on_triangle(p, pts[i], pts[i + 1], pts[i + 2])
                        : sd::closest_on_segment(p, pts[i], pts[i + 1]);
      if (sd::dist2(c, p) < bd) {
        bd = sd::dist2(c, p);
        best = c;
      }
    }
    return best;
  };
  switch (q.domain()) {
    case cd::ElementDomain::Point:
      k.verts.for_each_live([&](uint32_t v) { sink.add(int32_t(v), geom::to_double3<C>(k.pos(VertRef(v)))); });
      break;
    case cd::ElementDomain::Edge:
      k.edges.for_each_live([&](uint32_t e) {
        std::vector<d3> pts;
        const auto chain = wire_chain(k, sk, e);
        for (size_t i = 0; i + 1 < chain.size(); i++) {
          pts.push_back(geom::to_double3<C>(sk.pos(chain[i])));
          pts.push_back(geom::to_double3<C>(sk.pos(chain[i + 1])));
        }
        sink.add(int32_t(e), nearest_of(pts, false));
      });
      break;
    case cd::ElementDomain::Face:
      k.faces.for_each_live([&](uint32_t f) {
        FaceTess<C> tess;
        std::vector<d3> pts;
        bool tris = tess.build(k, FaceRef(f), sk) == topo::TessStatus::Ok && !tess.triangles().empty();
        if (tris) {
          for (const geom::Triangle &t : tess.triangles()) {
            for (int i = 0; i < 3; i++) {
              pts.push_back(geom::to_double3<C>(tess.corner(t, i)));
            }
          }
        }
        else {
          const FacePoints<C> &fp = tess.points();
          for (uint32_t l = 0; l + 1 < fp.off.size(); l++) {
            for (uint32_t i = fp.off[l]; i < fp.off[l + 1]; i++) {
              pts.push_back(geom::to_double3<C>(fp.pts[i]));
              pts.push_back(geom::to_double3<C>(fp.pts[i + 1 < fp.off[l + 1] ? i + 1 : fp.off[l]]));
            }
          }
        }
        if (!pts.empty()) {
          sink.add(int32_t(f), nearest_of(pts, tris));
        }
      });
      break;
    default:
      break;
  }
}

cd::mat4d identity()
{
  cd::mat4d m;
  m.identity();
  return m;
}

/* A world with the Spatial slots registered, and blocks made from complexes. */
struct World {
  cd::Runtime rt;
  cd::Library lib{&rt};
  World()
  {
    UT_CHECK(dcc::register_complex(rt).ok());
  }
  cd::BlockHandle add(Complex<C> &&k, const char *name = "K")
  {
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(lib, name, std::move(k));
    UT_CHECK(h.ok());
    return *h;
  }
  const ComplexBlock<C> &block(cd::BlockHandle h)
  {
    return *dcc::complex_block<C>(lib, h);
  }
  cd::Spatial spatial(cd::BlockHandle h)
  {
    return lib.query<cd::Spatial>(h);
  }
};

/* ---- the complexes ---- */

Complex<C> box_complex()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box());
  return std::move(fx.k);
}

/* A square face with one curved edge (an arc bulging past the square), above
 * a box. */
Complex<C> curved_complex()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {256, 256, 256}));
  {
    Editor<C> ed(fx.k, &fx.j);
    ed.options().validate = ValidateMode::None;
    VertRef v[4];
    const double xy[4][2] = {{600, 0}, {900, 0}, {900, 40}, {600, 40}};
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 500), test::pid(7800 + uint64_t(i)), &v[i]),
                  EditCode::Ok);
    }
    ed.begin("square");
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
  }
  return std::move(fx.k);
}

/* A box, a lone vertex far off, a wire, and two dead vertex rows. */
Complex<C> loose_complex()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box());
  {
    Editor<C> ed(fx.k, &fx.j);
    VertRef a, b, dead1, dead2;
    EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({-30, 2, 2}), test::pid(8001), &dead1), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({40, 50, 60}), test::pid(8002), &a), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({10, -9, 3}), test::pid(8003), &b), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({2, 2, 90}), test::pid(8004), &dead2), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_edge(a, b), EditCode::Ok);
    EXPECT_EDIT(ed, ed.kill_vertex(dead1), EditCode::Ok);
    EXPECT_EDIT(ed, ed.kill_vertex(dead2), EditCode::Ok);
  }
  return std::move(fx.k);
}

Complex<C> terrain_complex()
{
  test::TerrainSheet ts;
  UT_CHECK(test::build_terrain(ts));
  return std::move(ts.k());
}

struct Case {
  const char *name;
  Complex<C> (*make)();
};
const Case kCases[] = {
    {"box", box_complex},
    {"curved", curved_complex},
    {"loose", loose_complex},
    {"terrain", terrain_complex},
    {"empty", [] { return Complex<C>(); }},
};

/* ---- bounds ---- */

void test_bounds()
{
  for (const Case &c : kCases) {
    World w;
    const cd::BlockHandle h = w.add(c.make());
    const Complex<C> &k = w.block(h).complex();
    cd::Spatial sp = w.spatial(h);
    UT_CHECK(bool(sp));
    const cd::Box3d got = sp.localBounds();
    if (!same_box(got, fresh_bounds(k))) {
      UT_CHECK(!"bounds differ from a fresh scan");
      fprintf(stderr, "  case %s\n", c.name);
    }
    uint32_t live = 0;
    k.verts.for_each_live([&](uint32_t) { live++; });
    UT_CHECK(got.empty() == (live == 0));
    UT_CHECK(sp.domains() == 7u);
  }
  /* the curved edge's flattening points stick out of the vertices' box */
  {
    World w;
    const cd::BlockHandle h = w.add(curved_complex());
    const Complex<C> &k = w.block(h).complex();
    cd::Box3d verts;
    k.verts.for_each_live([&](uint32_t v) {
      const d3 p = geom::to_double3<C>(k.pos(VertRef(v)));
      verts.include(p[0], p[1], p[2]);
    });
    const cd::Box3d got = w.spatial(h).localBounds();
    UT_CHECK(got.min[1] < verts.min[1] || got.max[1] > verts.max[1]);
  }
  /* the heightfield's interior samples are in the box */
  {
    World w;
    const cd::BlockHandle h = w.add(terrain_complex());
    const Complex<C> &k = w.block(h).complex();
    double top = -INFINITY;
    k.verts.for_each_live([&](uint32_t v) { top = std::max(top, geom::to_double3<C>(k.pos(VertRef(v)))[2]); });
    UT_CHECK(w.spatial(h).localBounds().max[2] > top);
  }
  /* the frame's origin isn't added (§2.2) */
  {
    World w;
    Complex<C> k = box_complex();
    k.frame.origin = d3(1000, -2000, 30);
    const cd::Box3d want = fresh_bounds(k);
    const cd::BlockHandle h = w.add(std::move(k));
    UT_CHECK(same_box(w.spatial(h).localBounds(), want));
    UT_CHECK(want.max[0] < 100);
  }
}

/* ---- nearest ---- */

void test_nearest()
{
  std::mt19937_64 rng(42);
  for (const Case &c : kCases) {
    World w;
    const cd::BlockHandle h = w.add(c.make());
    const Complex<C> &k = w.block(h).complex();
    cd::Spatial sp = w.spatial(h);
    const cd::Box3d box = sp.localBounds();
    const double span = box.empty() ? 10 : std::max({box.max[0] - box.min[0], box.max[1] - box.min[1], 1.0});
    const double mid[3] = {box.empty() ? 0 : (box.min[0] + box.max[0]) / 2,
                           box.empty() ? 0 : (box.min[1] + box.max[1]) / 2,
                           box.empty() ? 0 : (box.min[2] + box.max[2]) / 2};
    std::uniform_real_distribution<double> u(-1, 1);
    int checked = 0, mismatched = 0;
    for (int i = 0; i < 60; i++) {
      const d3 p(mid[0] + u(rng) * span, mid[1] + u(rng) * span, mid[2] + u(rng) * span);
      const double radius = i % 3 == 0 ? INFINITY : span * (0.05 + 0.5 * (u(rng) + 1));
      for (cd::ElementDomain d : {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face}) {
        for (int32_t max_count : {1, 5}) {
          /* faces by scanning them all, and through the face BVH */
          w.block(h).spatial_cache().face_search = i % 2 ? dcc::FaceSearch::Tree : dcc::FaceSearch::Scan;
          cd::NearestOptions o;
          o.domain = d;
          o.maxCount = max_count;
          const cd::NearQuery q(p, radius, o, identity());
          cd::NearSink got(q), want(q);
          sp.closestElements(q, got);
          brute_nearest(k, q, want);
          checked++;
          bool same = got.hits().size() == want.hits().size();
          for (size_t j = 0; same && j < size_t(got.hits().size()); j++) {
            same = got.hits()[j].element == want.hits()[j].element &&
                   got.hits()[j].distance == want.hits()[j].distance;
          }
          if (!same) {
            mismatched++;
          }
          for (const cd::NearHit &hit : got.hits()) {
            UT_CHECK(box.contains(hit.point));
          }
        }
      }
    }
    UT_CHECK(mismatched == 0);
    if (mismatched) {
      fprintf(stderr, "  case %s: %d of %d queries differ\n", c.name, mismatched, checked);
    }
  }
  /* a face whose T(f) fails is still found, by its loops: the loose
   * complex's box faces all triangulate, so check a dead domain instead */
  {
    World w;
    const cd::BlockHandle h = w.add(box_complex());
    cd::NearestOptions o;
    o.domain = cd::ElementDomain::None;
    const cd::NearQuery q(d3(0, 0, 0), INFINITY, o, identity());
    cd::NearSink s(q);
    w.spatial(h).closestElements(q, s);
    UT_CHECK(s.hits().size() == 0);
  }
}

/* ---- the cache ---- */

cd::Status begin_drag(Rig &r, int64_t n)
{
  cd::PropertyBag in = r.drag_def->newInputs();
  UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
  UT_CHECK(in.set("n", cd::PropValue::ofInt(n)).ok());
  return r.ex.beginInteractive(r.ctx, *r.drag_def, std::move(in));
}

uint64_t fills(const ComplexBlock<C> &b)
{
  return b.spatial_cache().fills;
}

void test_cache_reuse_and_invalidate()
{
  World w;
  const cd::BlockHandle h = w.add(box_complex());
  cd::Spatial sp = w.spatial(h);
  (void)sp.localBounds();
  const uint64_t f0 = fills(w.block(h));
  (void)sp.localBounds();
  cd::NearestOptions o;
  const cd::NearQuery q(d3(1, 1, 1), INFINITY, o, identity());
  cd::NearSink s(q);
  sp.closestElements(q, s);
  UT_CHECK(fills(w.block(h)) == f0); /* nothing changed: kept */
  cd::Invalidation inv = w.lib.query<cd::Invalidation>(h);
  UT_CHECK(bool(inv));
  inv.invalidate(uint32_t(cd::InvalidateKinds::Positions));
  (void)sp.localBounds();
  UT_CHECK(fills(w.block(h)) == f0 + 1);
}

/* closestElements against brute_nearest, from 20 points around the bounds,
 * unbounded, the 5 nearest. */
bool nearest_matches(cd::Spatial &sp, const Complex<C> &k, cd::ElementDomain d)
{
  const cd::Box3d box = sp.localBounds();
  bool ok = true;
  for (int i = 0; i < 20; i++) {
    const double t = (i + 0.5) / 20;
    const d3 p(box.min[0] + t * (box.max[0] - box.min[0]), box.min[1] + (1 - t) * (box.max[1] - box.min[1]),
               box.max[2] + 0.1 * (box.max[2] - box.min[2]));
    cd::NearestOptions o;
    o.domain = d;
    o.maxCount = 5;
    const cd::NearQuery q(p, INFINITY, o, identity());
    cd::NearSink got(q), want(q);
    sp.closestElements(q, got);
    brute_nearest(k, q, want);
    ok = ok && got.hits().size() == want.hits().size();
    for (size_t j = 0; ok && j < size_t(got.hits().size()); j++) {
      ok = got.hits()[j].element == want.hits()[j].element && got.hits()[j].distance == want.hits()[j].distance;
    }
  }
  return ok;
}

/* One edit through the block's own editor, unvalidated (these tests are about
 * the cache, and a moved terrain vertex leaves its heightfield). */
template <class Fn> void edit(ComplexBlock<C> &b, Fn &&fn)
{
  auto ed = dcc::test_access::mutable_editor(b);
  ed->options().validate = ValidateMode::None;
  UT_CHECK(ed->begin("edit") == EditCode::Ok);
  const EditCode c = fn(*ed);
  UT_CHECK(c == EditCode::Ok);
  if (c != EditCode::Ok) {
    fprintf(stderr, "  edit refused: %s (%s)\n", edit_code_name(c), ed->report().detail ? ed->report().detail : "");
  }
  UT_CHECK((c == EditCode::Ok ? ed->commit() : ed->rollback()) == EditCode::Ok);
}

void undo(ComplexBlock<C> &b)
{
  UT_CHECK(dcc::test_access::mutable_editor(b)->undo() == EditCode::Ok);
}

/* Kept edges and faces (§2.3): a refill flattens and samples again only what
 * changed, and everything it keeps equals a fresh skeleton's. */
void test_kept_entries()
{
  auto all_fresh = [](cd::Spatial &sp, const ComplexBlock<C> &b, const char *where) {
    const bool bounds = same_box(sp.localBounds(), fresh_bounds(b.complex()));
    const bool kept = entries_fresh(b);
    const bool faces = nearest_matches(sp, b.complex(), cd::ElementDomain::Face);
    const bool edges = nearest_matches(sp, b.complex(), cd::ElementDomain::Edge);
    const bool points = nearest_matches(sp, b.complex(), cd::ElementDomain::Point);
    UT_CHECK(bounds && kept && faces && edges && points);
    if (!(bounds && kept && faces && edges && points)) {
      fprintf(stderr, "  %s: bounds %d, kept entries %d, faces %d, edges %d, points %d\n", where, bounds, kept, faces,
              edges, points);
    }
  };

  /* the terrain: a vertex of a surfaced face moved inward, then undone */
  {
    World w;
    const cd::BlockHandle h = w.add(terrain_complex());
    ComplexBlock<C> &b = *dcc::complex_block<C>(w.lib, h);
    const Complex<C> &k = b.complex();
    const dcc::SpatialCache<C> &sc = b.spatial_cache();
    cd::Spatial sp = w.spatial(h);
    all_fresh(sp, b, "terrain, filled"); /* fills every face's T(f) too */
    uint32_t surfaced = 0, face = UINT32_MAX;
    const auto &surf = k.faces.template get<".f.surface">();
    k.faces.for_each_live([&](uint32_t f) {
      if (!surf[f].none()) {
        surfaced++;
        face = face == UINT32_MAX ? f : face;
      }
    });
    UT_CHECK(face != UINT32_MAX && surfaced > 4);
    FacePoints<C> fp;
    UT_CHECK(fp.gather(k, FaceRef(face)));
    const VertRef v = k.start_vert(CoedgeRef(fp.owner[0]));
    d3 mid(0, 0, 0);
    for (uint32_t i = 0; i < fp.off[1]; i++) {
      const d3 p = geom::to_double3<C>(fp.pts[i]);
      for (int j = 0; j < 3; j++) {
        mid[j] += p[j] / fp.off[1];
      }
    }
    const d3 p0 = geom::to_double3<C>(k.pos(v));
    geom::Point<C> p1;
    round_point<C>(d3(p0[0] + 0.25 * (mid[0] - p0[0]), p0[1] + 0.25 * (mid[1] - p0[1]), p0[2]), p1);
    /* the curved edges at v: their ends are in their keys (review 2) */
    uint32_t curved_at_v = 0;
    const auto &cv = k.edges.template get<".e.curve">();
    k.edges.for_each_live([&](uint32_t e) {
      const auto vs = k.edge_verts(EdgeRef(e));
      curved_at_v += !cv[e].none() && (vs[0] == v || vs[1] == v);
    });
    const uint64_t e0 = sc.edge_flattens;
    edit(b, [&](Editor<C> &ed) { return ed.set_position(v, p1); });
    all_fresh(sp, b, "terrain, vertex moved");
    /* the editor's cache made again its faces only (W1c) */
    const topo::TessUpdate &tu = b.editor().tess_last_update();
    UT_CHECK(!tu.full && tu.changed.size() > 0 && tu.changed.size() < surfaced);
    UT_CHECK(sc.edge_flattens == e0 + curved_at_v);
    undo(b);
    all_fresh(sp, b, "terrain, undone");
    /* the face's surface cleared, its loops unchanged: its samples go */
    edit(b, [&](Editor<C> &ed) { return ed.set_face_surface(FaceRef(face), litestl::attr::PoolRef(), false); });
    all_fresh(sp, b, "terrain, surface cleared");
    undo(b);
    all_fresh(sp, b, "terrain, surface restored");
  }

  /* a lone vertex made, then killed: only `.live` moves */
  {
    World w;
    const cd::BlockHandle h = w.add(box_complex());
    ComplexBlock<C> &b = *dcc::complex_block<C>(w.lib, h);
    cd::Spatial sp = w.spatial(h);
    VertRef lone;
    edit(b, [&](Editor<C> &ed) { return ed.make_vertex(test::pt<C>({40, 50, 60}), test::pid(8100), &lone); });
    all_fresh(sp, b, "lone vertex made");
    edit(b, [&](Editor<C> &ed) { return ed.kill_vertex(lone); });
    all_fresh(sp, b, "lone vertex killed");
  }

  /* the curved complex's square made a bowtie in its own plane (the editor
   * refuses a non-planar face even unvalidated): it loses T(f) and is
   * reported by its loop (§2.2) */
  {
    World w;
    const cd::BlockHandle h = w.add(curved_complex());
    ComplexBlock<C> &b = *dcc::complex_block<C>(w.lib, h);
    const Complex<C> &k = b.complex();
    cd::Spatial sp = w.spatial(h);
    all_fresh(sp, b, "square, filled");
    VertRef corner;
    k.verts.for_each_live([&](uint32_t v) {
      if (geom::lex_compare<C>(k.pos(VertRef(v)), test::fpt<C>(900, 0, 500)) == 0) {
        corner = VertRef(v);
      }
    });
    /* (600, 0) -> (750, 80) crosses (900, 40) -> (600, 40) */
    edit(b, [&](Editor<C> &ed) { return ed.set_position(corner, test::fpt<C>(750, 80, 500)); });
    uint32_t no_tf = 0;
    Skeleton<C> sk(k);
    k.faces.for_each_live([&](uint32_t f) {
      FaceTess<C> tess;
      no_tf += !(tess.build(k, FaceRef(f), sk) == topo::TessStatus::Ok && !tess.triangles().empty());
    });
    UT_CHECK(no_tf > 0);
    all_fresh(sp, b, "square made a bowtie");
  }

  /* the curved complex: the arc's range changed (no new pool entry), then
   * the edge made straight, then both undone */
  {
    World w;
    const cd::BlockHandle h = w.add(curved_complex());
    ComplexBlock<C> &b = *dcc::complex_block<C>(w.lib, h);
    const Complex<C> &k = b.complex();
    const dcc::SpatialCache<C> &sc = b.spatial_cache();
    cd::Spatial sp = w.spatial(h);
    all_fresh(sp, b, "curved, filled");
    uint32_t e = UINT32_MAX;
    const auto &cv = k.edges.template get<".e.curve">();
    k.edges.for_each_live([&](uint32_t x) {
      if (!cv[x].none()) {
        e = x;
      }
    });
    UT_CHECK(e != UINT32_MAX);
    const litestl::attr::PoolRef arc = cv[e];
    const auto rg = k.edges.template get<".e.range">()[e];
    const uint64_t g0 = k.geom.version(), e0 = sc.edge_flattens;
    edit(b, [&](Editor<C> &ed) { return ed.set_edge_curve(EdgeRef(e), arc, rg[0], rg[1] * 0.5); });
    UT_CHECK(k.geom.version() == g0); /* the keys, not the drop, see this one */
    all_fresh(sp, b, "curved, range halved");
    UT_CHECK(sc.edge_flattens == e0 + 1);
    edit(b, [&](Editor<C> &ed) { return ed.set_edge_curve(EdgeRef(e), litestl::attr::PoolRef(), 0, 0); });
    all_fresh(sp, b, "curved, made straight");
    undo(b);
    all_fresh(sp, b, "curved, straight undone");
    undo(b);
    all_fresh(sp, b, "curved, range undone");
    /* an end vertex moved onto the arc's first flattening point, which
     * flattening then drops (review 2): no new pool entry, no range change */
    Skeleton<C> sk(k);
    const auto in = sk.interior(EdgeRef(e));
    UT_CHECK(in.size() > 1);
    const VertRef a = k.edge_verts(EdgeRef(e))[0];
    const geom::Point<C> onto = sk.pos(in[0]);
    edit(b, [&](Editor<C> &ed) { return ed.set_position(a, onto); });
    all_fresh(sp, b, "curved, end on a flattening point");
    undo(b);
    all_fresh(sp, b, "curved, end moved back");
  }
}

/* Through commands: after each, the bounds equal a fresh scan. */
void test_cache_through_commands()
{
  Rig r;
  auto check = [&](const char *where) {
    const ComplexBlock<C> &b = *dcc::complex_block<C>(r.lib, r.a);
    cd::Spatial sp = r.lib.query<cd::Spatial>(r.a);
    if (!same_box(sp.localBounds(), fresh_bounds(b.complex()))) {
      UT_CHECK(!"bounds differ from a fresh scan");
      fprintf(stderr, "  after %s\n", where);
    }
  };
  auto run = [&](const cd::CommandDef *def, int64_t n, int64_t fail) { return r.run(def, r.a, n, fail); };
  check("start");
  UT_CHECK(run(r.add, 30, 0).ok()); /* a vertex at x = 50 */
  check("exec");
  UT_CHECK(r.undo().ok());
  check("undo");
  UT_CHECK(r.redo().ok());
  check("redo");
  UT_CHECK(!run(r.two, 60, 1).ok()); /* fails after a commit: taken back */
  check("a failed exec");
  /* a drag: live updates, then a cancel */
  UT_CHECK(begin_drag(r, 900).ok());
  for (int pos = 0; pos < 4; pos++) {
    UT_CHECK(r.ex.updateInteractive(r.ctx, [&](cd::Context &c, cd::Command &cmd) {
                   return cmd.as<Drag>()->move_to(c, 100 + 10 * pos, false);
                 }).ok());
    check("a live update");
  }
  UT_CHECK(r.ex.cancel(r.ctx).ok());
  check("a cancel");
}

/* ---- notices (§2.5) ---- */

struct Heard {
  cd::ScopedConnection l;
  int n = 0;
  Heard(cd::Runtime &rt, cd::Library &lib, cd::BlockHandle h)
  {
    const cd::BlockId id = lib.get(h)->id();
    l = rt.ext<cd::ChangeBus>().addChangeListener([this, id](const cd::BusChange &c) {
      if (c.owner && c.owner->kind == cd::OwnerKey::Kind::Block && c.owner->block == id) {
        n++;
      }
    });
  }
};

void test_notices()
{
  Rig r;
  Heard heard(r.rt, r.lib, r.a);
  /* a failed exec that took back its first commit */
  {
    const int before = heard.n;
    UT_CHECK(!r.run(r.two, r.a, 60, 1).ok());
    UT_CHECK(heard.n > before);
  }
  /* every live update */
  {
    UT_CHECK(begin_drag(r, 901).ok());
    for (int pos = 0; pos < 3; pos++) {
      const int before = heard.n;
      UT_CHECK(r.ex.updateInteractive(r.ctx, [&](cd::Context &c, cd::Command &cmd) {
                     return cmd.as<Drag>()->move_to(c, 200 + pos, false);
                   }).ok());
      UT_CHECK(heard.n > before);
    }
    UT_CHECK(r.ex.cancel(r.ctx).ok());
  }
}

/* ---- the scene ---- */

void test_scene()
{
  Rig r;
  UT_CHECK(cd::registerSceneTypes(r.rt).ok());
  cd::Result<cd::BlockHandle> scene = cd::newScene(r.lib, "Scene");
  UT_CHECK(scene.ok());
  r.ctx.setScene(*scene);
  cd::Result<cd::BlockHandle> ob = cd::newObject(r.lib, "Ob", cd::kTrsTransform);
  UT_CHECK(ob.ok());
  auto obj = [&]() -> cd::Object & {
    r.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(r.lib.get(*ob)->id()));
    return *static_cast<cd::Object *>(r.lib.get(*ob)->clientData());
  };
  UT_CHECK(r.lib.writeRef(obj().data.cell(), r.lib.get(r.a)->id()).ok());
  UT_CHECK(cd::Scene::of(r.lib, *scene)->add(r.lib, *scene, *ob).ok());

  cd::Spatial sp = r.lib.query<cd::Spatial>(r.a);
  auto evaluated = [&]() {
    UT_CHECK(cd::evaluateScene(r.ctx).ok());
    cd::ObjectEval e;
    UT_CHECK(cd::Scene::of(r.lib, *scene)->evaluated(*ob, e));
    return e;
  };
  auto bounds_follow = [&](const char *where) {
    const cd::ObjectEval e = evaluated();
    const ComplexBlock<C> &b = *dcc::complex_block<C>(r.lib, r.a);
    if (!same_box(e.localBounds, fresh_bounds(b.complex())) || e.localBounds.empty()) {
      UT_CHECK(!"scene bounds differ from a fresh scan");
      fprintf(stderr, "  after %s\n", where);
    }
  };
  bounds_follow("start");
  /* kept between notices: with nothing changed, no refill and no new box */
  {
    const uint64_t f0 = fills(*dcc::complex_block<C>(r.lib, r.a));
    bounds_follow("an idle pass");
    UT_CHECK(fills(*dcc::complex_block<C>(r.lib, r.a)) == f0);
  }
  auto run_add = [&](int64_t n) { return r.run(r.add, r.a, n); };
  const double before = evaluated().localBounds.max[0];
  UT_CHECK(run_add(80).ok()); /* x = 100 grid units: outside the box (4) */
  bounds_follow("exec");
  UT_CHECK(evaluated().localBounds.max[0] > before);
  UT_CHECK(r.undo().ok());
  bounds_follow("undo");
  UT_CHECK(r.redo().ok());
  bounds_follow("redo");
  /* a drag's live updates reach the scene */
  {
    UT_CHECK(begin_drag(r, 902).ok());
    for (int pos = 0; pos < 3; pos++) {
      UT_CHECK(r.ex.updateInteractive(r.ctx, [&](cd::Context &c, cd::Command &cmd) {
                     return cmd.as<Drag>()->move_to(c, 300 + 50 * pos, false);
                   }).ok());
      bounds_follow("a live update");
    }
    UT_CHECK(r.ex.commit(r.ctx).ok());
    bounds_follow("the drag's commit");
  }

  /* nearestInScene finds a vertex by row; then under a non-uniform scale */
  {
    const ComplexBlock<C> &b = *dcc::complex_block<C>(r.lib, r.a);
    const Complex<C> &k = b.complex();
    uint32_t row = UINT32_MAX;
    k.verts.for_each_live([&](uint32_t v) {
      if (geom::lex_compare<C>(k.pos(VertRef(v)), test::pt<C>({4, 4, 4})) == 0) {
        row = v;
      }
    });
    UT_CHECK(row != UINT32_MAX);
    /* the corner (4, 4, 4) in grid units; neighbours are 4 units (g) away */
    const double g = 4.0 / 256;
    litestl::util::Vector<cd::NearHit> hits;
    cd::NearestOptions o;
    UT_CHECK(cd::nearestInScene(r.ctx, *scene, d3(g + 0.001, g, g), g / 4, o, {}, hits).ok());
    UT_CHECK(hits.size() == 1 && hits[0].object == *ob && hits[0].element == int32_t(row));
    {
      cd::Object &o = obj();
      o.channels.set(cd::trs::kScale + 0, 3);
      o.channels.set(cd::trs::kScale + 1, 1);
      o.channels.set(cd::trs::kScale + 2, 0.5);
    }
    (void)evaluated();
    hits.clear();
    /* the corner is at (3g, g, g / 2) in the world */
    UT_CHECK(cd::nearestInScene(r.ctx, *scene, d3(3 * g + 0.002, g, g / 2), g / 4, o, {}, hits).ok());
    UT_CHECK(hits.size() == 1 && hits[0].element == int32_t(row));
    if (hits.size() == 1) {
      UT_CHECK(std::abs(hits[0].distance - 0.002) < 1e-12);
    }
  }
  (void)sp;
}

/* ---- an object at the frame's origin (OQ-S3) ---- */

void test_new_object()
{
  Rig r;
  UT_CHECK(cd::registerSceneCommands(r.rt).ok());
  cd::Result<cd::BlockHandle> scene = cd::newScene(r.lib, "Scene");
  UT_CHECK(scene.ok());
  r.ctx.setScene(*scene);
  const d3 origin(1000, -2000, 30);
  Complex<C> k = box_complex();
  k.frame.origin = origin;
  const cd::Box3d local = fresh_bounds(k);
  cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(r.lib, "Tile", std::move(k));
  UT_CHECK(h.ok());

  const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexNewObjectCommand);
  UT_CHECK(def != nullptr);
  auto run = [&](cd::BlockHandle data) {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("data", cd::detail::pointerTo(r.lib, data)).ok());
    UT_CHECK(in.set("select", cd::PropValue::ofBool(true)).ok());
    return r.ex.run(r.ctx, *def, std::move(in));
  };
  cd::Result<cd::PropertyBag> out = run(*h);
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  %s\n", out.status().message());
    return;
  }
  const cd::BlockHandle ob = r.lib.find(out->get("object")->asPointer().owner.block);
  UT_CHECK(ob);
  cd::Scene *sc = cd::Scene::of(r.lib, *scene);
  auto world_box = [&](cd::ObjectEval &e) {
    UT_CHECK(cd::evaluateScene(r.ctx).ok());
    return sc->evaluated(ob, e);
  };
  cd::ObjectEval e;
  UT_CHECK(world_box(e));
  UT_CHECK(e.data == *h);
  UT_CHECK(same_box(e.localBounds, local));
  /* the world box is the local one moved by the origin */
  for (int i = 0; i < 3; i++) {
    UT_CHECK(std::abs(e.bounds.min[i] - (local.min[i] + origin[i])) < 1e-9);
    UT_CHECK(std::abs(e.bounds.max[i] - (local.max[i] + origin[i])) < 1e-9);
  }
  /* undo removes the object; redo puts it back where it was */
  UT_CHECK(r.undo().ok());
  UT_CHECK(!world_box(e));
  UT_CHECK(r.redo().ok());
  UT_CHECK(world_box(e));
  UT_CHECK(std::abs(e.bounds.min[0] - (local.min[0] + origin[0])) < 1e-9);
  /* a block that isn't a complex is refused */
  cd::Result<cd::BlockHandle> other = cd::newObject(r.lib, "NotAComplex", cd::kTrsTransform);
  UT_CHECK(other.ok());
  UT_CHECK(!run(*other).ok());
}

} // namespace

int main()
{
  register_column_types();
  test_bounds();
  test_nearest();
  test_cache_reuse_and_invalidate();
  test_kept_entries();
  test_cache_through_commands();
  test_notices();
  test_scene();
  test_new_object();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
