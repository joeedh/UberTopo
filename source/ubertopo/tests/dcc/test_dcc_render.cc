/* The complex as coredcc's RenderGeometry (plan 2026-12-20-b3-render-geometry),
 * read through GeometryBuffers as a renderer does, against a walk of FaceTess
 * over each face made here. */

#include "dcc_rig.h"

#include "../support/terrain_sheet.h"
#include "../support/tess_cache_check.h"
#include "../support/tess_cache_fixtures.h"

#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/geometry_buffers.h"

#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

namespace {

using litestl::math::double3;
using litestl::math::float2;

cd::GeometryAttribute attribute(const char *name, int n)
{
  cd::GeometryAttribute a;
  a.name = name;
  a.componentCount = n;
  return a;
}

/* A block, and buffers asking for everything. */
struct World {
  Rig r;
  cd::BlockHandle h;
  cd::GeometryBuffers g;
  enum { Normal, Face, Main, Colon, Missing, Bare, Color };

  explicit World(Complex<C> &&k)
  {
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "K", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
    r.lib.setFlag(h, cd::BlockFlags::FakeUser, true);
    init(g);
  }
  static void init(cd::GeometryBuffers &g)
  {
    const cd::GeometryAttribute want[] = {attribute("normal", 3),     attribute("face", 1), attribute("uv:main", 2),
                                          attribute("uv:a:b.1", 2),   attribute("uv:none", 2), attribute("uv", 2),
                                          attribute("color", 4)};
    UT_CHECK(g.init(want).ok());
  }
  const ComplexBlock<C> &block()
  {
    return r.data(h);
  }
  const Complex<C> &k()
  {
    return block().complex();
  }
  double version()
  {
    const cd::RenderGeometry rg = r.lib.query<cd::RenderGeometry>(h);
    UT_CHECK(bool(rg));
    return rg ? rg.version() : 0;
  }
  void update()
  {
    const ident::PersistentId before = content_hash(k());
    const uint32_t undo = r.journal(h).undo_count(), redo = r.journal(h).redo_count();
    const double v = version();
    const cd::Status s = g.update(r.ctx, h);
    UT_CHECK(s.ok());
    if (!s.ok()) {
      fprintf(stderr, "  update: %s\n", s.message());
    }
    UT_CHECK(g.valid() && g.validate().ok());
    /* reading changes nothing */
    UT_CHECK(content_hash(k()) == before && version() == v);
    UT_CHECK(r.journal(h).undo_count() == undo && r.journal(h).redo_count() == redo);
  }
  cd::Status run_unwrap(std::string_view layout)
  {
    const cd::CommandDef *def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexUnwrapCommand);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, h)).ok());
    UT_CHECK(in.set("layout", cd::PropValue::ofString(layout)).ok());
    return r.ex.run(r.ctx, *def, std::move(in)).status();
  }
};

struct Counts {
  uint32_t drawn = 0, skipped = 0, approximated = 0, unset = 0, inner = 0, smooth = 0;
};

/* updates, and compares every value with the faces' own */
Counts check(World &w)
{
  w.update();
  const Complex<C> &k = w.k();
  const cd::GeometryBuffers &g = w.g;
  Counts n;
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  const uv::LayoutView main = uv::LayoutView::of(k, "main"), colon = uv::LayoutView::of(k, "a:b.1");
  size_t v = 0, i = 0;
  int wrong = 0;
  const auto expect = [&](bool ok, const char *what, uint32_t f) {
    if (!ok && wrong++ < 5) {
      fprintf(stderr, "  face %u: %s\n", f, what);
    }
  };
  k.faces.for_each_live([&](uint32_t f) {
    if (tess.build(k, FaceRef(f), sk) != TessStatus::Ok) {
      n.skipped++;
      return;
    }
    n.drawn++;
    const bool surfaced = !(k.faces.get<".f.surface">()[f] == litestl::attr::PoolRef());
    bool curved = false;
    k.for_each_loop(FaceRef(f), [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) { curved = curved || !(k.edges.get<".e.curve">()[k.edge_of(c).i] == litestl::attr::PoolRef()); });
    });
    n.approximated += surfaced || curved;
    const auto &pts = tess.points().pts;
    const auto &owner = tess.points().owner;
    const size_t np = pts.size();
    if (v + np > g.vertexCount() || i + 3 * tess.triangles().size() > g.indexCount()) {
      expect(false, "past the arrays", f);
      return;
    }
    std::vector<double3> sum(np + 1, double3(0, 0, 0)); /* the last: the whole face's */
    for (const geom::Triangle &t : tess.triangles()) {
      double3 p[3];
      for (int j = 0; j < 3; j++) {
        expect(g.indices()[int(i++)] == v + t[j], "an index", f);
        p[j] = geom::to_double3<C>(pts[int(t[j])]);
      }
      const double3 a = p[1] - p[0], b = p[2] - p[0];
      const double3 c(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
      for (int j = 0; j < 3; j++) {
        sum[t[j]] += c;
      }
      sum[np] += c;
    }
    bool vertices = true;
    for (size_t j = 0; j < np; j++) {
      vertices = vertices && uint32_t(owner[int(j)]) != NONE && (j == 0 || owner[int(j)] != owner[int(j - 1)]);
    }
    const auto uvs = [&](const uv::LayoutView &l, int a, bool count) {
      bool set = bool(l) && vertices;
      for (size_t j = 0; j < np && set; j++) {
        set = l.has_uv(uint32_t(owner[int(j)]));
      }
      if (count && l) {
        n.inner += !vertices;
        n.unset += vertices && !set;
      }
      for (size_t j = 0; j < np; j++) {
        const float2 want = set ? l.uv(uint32_t(owner[int(j)])) : float2(0, 0);
        const auto &got = g.attribute(a);
        expect(got[int(2 * (v + j))] == want[0] && got[int(2 * (v + j) + 1)] == want[1], "a UV", f);
      }
    };
    uvs(main, World::Main, true);
    uvs(colon, World::Colon, false);
    bool same = true;
    for (size_t j = 0; j < np; j++) {
      const double3 p = geom::to_double3<C>(pts[int(j)]);
      double3 m = surfaced ? sum[j] : sum[np];
      m = m / std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
      for (int c = 0; c < 3; c++) {
        const auto &gn = g.attribute(World::Normal);
        expect(g.positions()[int(3 * (v + j)) + c] == float(p[c]), "a position", f);
        expect(std::fabs(gn[int(3 * (v + j)) + c] - m[c]) < 1e-6, "a normal", f);
        same = same && gn[int(3 * (v + j)) + c] == gn[int(3 * v) + c];
      }
      expect(g.attribute(World::Face)[int(v + j)] == float(f), "a face number", f);
    }
    expect(same || surfaced, "a flat face with more than one normal", f);
    n.smooth += !same;
    v += np;
  });
  UT_CHECK(wrong == 0);
  UT_CHECK(v == g.vertexCount() && i == g.indexCount());
  UT_CHECK(g.skipped() == n.skipped && g.approximated() == n.approximated);
  if (v > 0) {
    using S = cd::AttributeSource;
    UT_CHECK(g.attributeSource(World::Normal) == S::Given && g.attributeSource(World::Face) == S::Given);
    UT_CHECK(g.attributeSource(World::Main) == (main ? S::Given : S::Default));
    UT_CHECK(g.attributeSource(World::Colon) == (colon ? S::Given : S::Default));
    UT_CHECK(g.attributeSource(World::Missing) == S::Default && g.attributeSource(World::Bare) == S::Default);
    UT_CHECK(g.attributeSource(World::Color) == S::Default);
  }
  const dcc::RenderReport rep = dcc::render_report(w.block(), "main");
  UT_CHECK(rep.drawn == n.drawn && rep.skipped == n.skipped && rep.approximated == n.approximated);
  UT_CHECK(rep.unnumbered == 0 && rep.layout_found == bool(main) && rep.uv_unset == n.unset && rep.uv_inner == n.inner);
  return n;
}

Complex<C> box_complex()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {8, 4, 2});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br));
  UT_CHECK(build_regions(k, rr));
  return k;
}

void test_shapes()
{
  for (int model = 0; model < 2; model++) {
    Complex<C> k;
    UT_CHECK(test::build_model(k, model)); /* walls with windows; projected quads */
    World w(std::move(k));
    const Counts n = check(w);
    UT_CHECK(n.drawn > 50 && n.skipped == 0);
  }
  {
    test::Fixture<C> fx;
    test::Strip s;
    UT_CHECK(test::build_strip(fx, &s));
    UT_CHECK(uv::create_layout(fx.k, "main"));
    World w(std::move(fx.k));
    const Counts n = check(w);
    UT_CHECK(n.drawn == 7 && n.approximated == 1 && n.inner == 1 && n.unset == 6);
  }
  {
    test::TerrainSheet ts;
    UT_CHECK(test::build_terrain(ts));
    UT_CHECK(uv::create_layout(ts.k(), "main"));
    World w(std::move(ts.k()));
    const Counts n = check(w);
    UT_CHECK(n.approximated == 16 && n.inner == 16 && n.smooth > 0);
  }
  {
    /* a pentagram has no triangles; the box beside it is drawn */
    test::GridBuilder<C> g;
    g.face({{{0, 100, 50}, {59, -81, 50}, {-95, 31, 50}, {95, 31, 50}, {-59, -81, 50}}});
    g.box({0, 0, 0}, {8, 4, 2});
    Complex<C> k;
    BuildReport br;
    UT_CHECK(g.b.build(k, br));
    World w(std::move(k));
    const Counts n = check(w);
    UT_CHECK(n.drawn == 6 && n.skipped == 1);
  }
  {
    World w{Complex<C>()};
    const Counts n = check(w);
    UT_CHECK(n.drawn == 0 && w.g.vertexCount() == 0 && w.version() > 0);
  }
}

/* A wall 1.4 km out with a corner 0.1 mm off a straight edge: from the float
 * positions, that corner's normal is wrong. */
void test_far_wall()
{
  const double x = 1000.3, y = 1000.7, s = std::sqrt(0.5);
  const auto on = [&](double along, double z) { return test::fpt<C>(x + along * s, y + along * s, z); };
  test::Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  const geom::Point<C> p[5] = {on(0, 0), on(2.3, -0.0001), on(5, 0), on(5, 3), on(0, 3)};
  std::vector<VertRef> v(5);
  FaceRef f;
  UT_CHECK(ed.begin("wall") == EditCode::Ok);
  for (int i = 0; i < 5; i++) {
    UT_CHECK(ed.make_vertex(p[i], test::pid(8000 + uint64_t(i)), &v[size_t(i)]) == EditCode::Ok);
  }
  for (int i = 0; i < 5; i++) {
    UT_CHECK(ed.make_edge(v[size_t(i)], v[size_t((i + 1) % 5)]) == EditCode::Ok);
  }
  const uint32_t five = 5;
  UT_CHECK(ed.make_face(v, {&five, 1}, test::pid(8010), 0, ident::kNoId, ident::kNoId, &f) == EditCode::Ok);
  UT_CHECK(ed.commit() == EditCode::Ok);
  World w(std::move(fx.k));
  check(w);
  int seen = 0;
  for (uint32_t i = 0; i < w.g.vertexCount(); i++) {
    if (w.g.attribute(World::Face)[int(i)] == float(f.i)) {
      const auto &n = w.g.attribute(World::Normal);
      seen++;
      UT_CHECK(std::fabs(std::fabs(n[int(3 * i)]) - s) < 1e-5 && std::fabs(n[int(3 * i) + 2]) < 1e-5);
    }
  }
  UT_CHECK(seen == 5);
}

void test_uvs_and_undo()
{
  World w(box_complex());
  Counts n = check(w);
  UT_CHECK(n.drawn == 6 && !dcc::render_report(w.block(), "main").layout_found);
  UT_CHECK(!dcc::render_report(w.block(), "").layout_found);
  /* two unwraps, their undo and redo, with no renderer asking between; then
   * the buffers filled before each step are filled again */
  UT_CHECK(w.run_unwrap("main").ok());
  UT_CHECK(w.r.ex.undo(w.r.ctx).ok());
  check(w);
  UT_CHECK(w.r.ex.redo(w.r.ctx).ok());
  n = check(w);
  UT_CHECK(n.unset == 0 && n.inner == 0);
  UT_CHECK(w.run_unwrap("a:b.1").ok());
  check(w);
  bool any = false;
  for (float x : w.g.attribute(World::Colon)) {
    any = any || x != 0.0f;
  }
  UT_CHECK(any);
  UT_CHECK(w.r.ex.undo(w.r.ctx).ok());
  check(w);
}

void test_unset_corner()
{
  Complex<C> k = box_complex();
  auto *c = uv::ensure<"coord">(k, "main");
  k.coedges.for_each_live([&](uint32_t i) { c->set(i, float2(0.25f, float(i))); });
  const CoedgeRef one = k.first_coedge(k.first_loop(FaceRef(2)));
  c->set(one.i, uv::unset_uv());
  const CoedgeRef two = k.first_coedge(k.first_loop(FaceRef(4)));
  c->set(two.i, float2(0.5f, INFINITY)); /* a fault reads as unset */
  World w(std::move(k));
  const Counts n = check(w);
  UT_CHECK(n.unset == 2 && n.inner == 0);
}

void test_face_refs()
{
  World w(box_complex());
  check(w);
  const double v = w.version();
  w.k().faces.for_each_live([&](uint32_t f) {
    const cd::StableRef ref = dcc::render_face_ref(w.r.lib, w.h, v, float(f));
    ident::PersistentId id{};
    UT_CHECK(ref.key.size() == 2 && ref.owner == cd::OwnerKey::ofBlock(w.r.lib.get(w.h)->id()));
    UT_CHECK(ref.key.size() == 2 && dcc::parse_id_key(std::string_view(ref.key[1].text.c_str()), &id));
    UT_CHECK(id == w.k().face_id(FaceRef(f)));
  });
  const auto none = [&](double version, float number) {
    return dcc::render_face_ref(w.r.lib, w.h, version, number).key.size() == 0;
  };
  /* another type of block has no faces */
  UT_CHECK(cd::registerSceneTypes(w.r.rt).ok());
  cd::Result<cd::BlockHandle> ob = cd::newObject(w.r.lib, "Ob", cd::kTrsTransform);
  UT_CHECK(ob.ok() && dcc::render_face_ref(w.r.lib, *ob, v, 0.0f).key.size() == 0);
  UT_CHECK(none(v, -1.0f) && none(v, 1.5f) && none(v, 6.0f) && none(v, NAN) && none(v, 2e7f) && none(v + 1, 0.0f));
  /* an edit ends the numbers; its undo needn't give them back */
  UT_CHECK(w.r.run(w.r.sheet, w.h, 1).ok());
  UT_CHECK(none(v, 0.0f) && !none(w.version(), 6.0f));
  check(w);
  /* numbers past coredcc's largest */
  UT_CHECK(dcc::render_face_number(16777215u) == 16777215.0f && dcc::render_face_number(16777216u) == -1.0f);
}

void test_spaces()
{
  using S = dcc::RenderSpaces::State;
  {
    World w(box_complex());
    const dcc::RenderSpaces s = dcc::render_spaces(w.block());
    UT_CHECK(s.state == S::NotStated && s.occupancy.size() == 0 && s.sides.size() == 0);
    ident::PersistentId id = w.k().face_id(FaceRef(0));
    UT_CHECK(w.r.run_occupancy(w.h, id, int(BACK), Occupancy::Solid).ok());
    for (int dirty = 0; dirty < 2; dirty++) {
      const dcc::RenderSpaces t = dcc::render_spaces(w.block());
      UT_CHECK(w.k().regions_dirty == (dirty == 1));
      UT_CHECK(t.state == S::Known && t.sides.size() == 2 * w.k().faces.capacity());
      for (uint32_t f = 0; f < 6 && t.state == S::Known; f++) {
        const uint32_t behind = t.sides[int(2 * f)], front = t.sides[int(2 * f + 1)];
        UT_CHECK(front == 0 && behind != 0 && t.occupancy[int(behind)] == Occupancy::Solid);
        UT_CHECK(t.occupancy[0] == Occupancy::Empty);
      }
      if (dirty == 0) {
        UT_CHECK(w.r.run(w.r.sheet, w.h, 1).ok()); /* dirties the regions */
      }
      else {
        UT_CHECK(w.k().regions_dirty); /* built on a copy */
      }
    }
  }
  {
    /* a face lying on the box, with no contact recorded: no regions */
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {8, 8, 8});
    g.face({{{3, 3, 8}, {4, 3, 8}, {3, 4, 8}}});
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(g.b.build(k, br));
    UT_CHECK(!build_regions(k, rr));
    litestl::attr::ensure<RegionOccupancy>(k.regions.group());
    World w(std::move(k));
    const dcc::RenderSpaces s = dcc::render_spaces(w.block());
    UT_CHECK(s.state == S::Lost && s.occupancy.size() == 0 && s.sides.size() == 0);
  }
}

/* core.attribute.setActive works on a complex now, and a bare `uv` finds the
 * active layout. The unwrap made "main" active (plan
 * 2026-12-22-unwrap-active-uv-set), so the command sets "light" */
void test_active_set()
{
  World w(box_complex());
  UT_CHECK(cd::registerSceneTypes(w.r.rt).ok());
  UT_CHECK(cd::registerActiveAttributeCommands(w.r.rt).ok());
  UT_CHECK(w.run_unwrap("main").ok() && w.run_unwrap("light").ok());
  std::string name;
  cd::resolveGeometryName(w.r.lib, w.h, "uv", name);
  UT_CHECK(name == "uv:main");
  const cd::CommandDef *def = w.r.rt.ext<cd::CommandRegistry>().find(cd::kSetActiveAttributeCommand);
  UT_CHECK(def != nullptr);
  if (!def) {
    return;
  }
  cd::PropertyBag in = def->newInputs();
  UT_CHECK(in.set("block", cd::detail::pointerTo(w.r.lib, w.h)).ok());
  UT_CHECK(in.set("set", cd::PropValue::ofString("light")).ok());
  const cd::Status s = w.r.ex.run(w.r.ctx, *def, std::move(in)).status();
  UT_CHECK(s.ok());
  if (!s.ok()) {
    fprintf(stderr, "  setActive: %s\n", s.message());
  }
  cd::resolveGeometryName(w.r.lib, w.h, "uv", name);
  UT_CHECK(name == "uv:light");
}

void test_sizes()
{
  const uint64_t v = cd::kGeometryMaxVertices, i = cd::kGeometryMaxIndices;
  UT_CHECK(dcc::render_sizes_ok(v, i).ok());
  for (const cd::Status &s : {dcc::render_sizes_ok(v + 1, i), dcc::render_sizes_ok(v, i + 1),
                              dcc::render_sizes_ok(uint64_t(1) << 32, 3)})
  {
    UT_CHECK(!s.ok() && s.code() == cd::StatusCode::OutOfRange);
  }
  double3 n;
  UT_CHECK(unit_normal(double3(0, 3e-200, 4e-200), n) && std::fabs(n[1] - 0.6) < 1e-12 && std::fabs(n[2] - 0.8) < 1e-12);
  UT_CHECK(!unit_normal(double3(0, 0, 0), n) && !unit_normal(double3(0, NAN, 1), n) && !unit_normal(double3(1, 0, INFINITY), n));
}

} // namespace

int main()
{
  topo::register_column_types();
  test_shapes();
  test_far_wall();
  test_uvs_and_undo();
  test_unset_corner();
  test_face_refs();
  test_spaces();
  test_active_set();
  test_sizes();
  return ut_test_end();
}
