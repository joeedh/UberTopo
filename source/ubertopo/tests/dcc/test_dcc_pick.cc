/* Picking complexes (plan 2026-12-02-complex-pick, stage SP2): coredcc's
 * pickScene finds a complex's vertices, edges and faces by row, its faces
 * hide what is behind them, and the slot's culling never changes what the
 * sink keeps. */

#include "dcc_rig.h"
#include "dcc_test_access.h"

#include "../support/curve_fixture.h"
#include "../support/terrain_sheet.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/draw/view.h"
#include "coredcc/scene/builtins.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/pick.h"
#include "coredcc/scene/pick_scene.h"
#include "coredcc/scene/scene.h"

#include <cmath>
#include <random>
#include <tuple>
#include <vector>

namespace {

namespace sd = dcc::spatial_detail;
using d3 = litestl::math::double3;

/* ---- views (after coredcc's tests/scene/pick_fixture.h viewOf) ---- */

struct Cam {
  bool ortho = false;
  double z_near = 0.05, z_far = 1000.0;
  /** Orthographic: half the image's height, in world units. */
  double half = 3.0;
  d3 eye{0, 0, 10}, target{0, 0, 0}, up{0, 1, 0};
};

/** 800 by 600 device pixels; a vertical field of view of 1 (perspective). */
cd::ViewMath view_of(const Cam &c)
{
  cd::View v;
  v.viewport[0] = 0;
  v.viewport[1] = 0;
  v.viewport[2] = 800;
  v.viewport[3] = 600;
  v.depthRange = cd::DepthRange::ZeroToOne;
  v.ortho = c.ortho;
  v.view = litestl::math::lookAt(c.eye, c.target, c.up);
  const double aspect = 800.0 / 600.0;
  v.proj = c.ortho ? litestl::math::orthographic(
                         -c.half * aspect, c.half * aspect, -c.half, c.half, c.z_near, c.z_far, v.depthRange, false)
                   : litestl::math::perspective(1.0, aspect, c.z_near, c.z_far, v.depthRange, false);
  cd::ViewMath m;
  const cd::Status s = m.set(v);
  UT_CHECK(s.ok());
  if (!s.ok()) {
    fprintf(stderr, "  view: %s\n", s.message());
  }
  return m;
}

cd::mat4d identity()
{
  cd::mat4d m;
  m.identity();
  return m;
}

/* ---- a scene with one object showing one complex ---- */

struct PickScene {
  cd::Runtime rt;
  cd::Library lib{&rt};
  cd::Context ctx{&rt, &lib, cd::PointerRef()};
  cd::BlockHandle scene, ob, data;

  explicit PickScene(Complex<C> &&k)
  {
    UT_CHECK(dcc::register_complex(rt).ok());
    UT_CHECK(cd::registerSceneTypes(rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    ctx.setScene(scene);
    cd::Result<cd::BlockHandle> d = dcc::create_complex_block<C>(lib, "K", std::move(k));
    UT_CHECK(d.ok());
    data = *d;
    cd::Result<cd::BlockHandle> o = cd::newObject(lib, "Ob", cd::kTrsTransform);
    UT_CHECK(o.ok());
    ob = *o;
    rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(lib.get(ob)->id()));
    auto &obj = *static_cast<cd::Object *>(lib.get(ob)->clientData());
    UT_CHECK(lib.writeRef(obj.data.cell(), lib.get(data)->id()).ok());
    UT_CHECK(cd::Scene::of(lib, scene)->add(lib, ob).ok());
  }
  ComplexBlock<C> &block()
  {
    return *dcc::complex_block<C>(lib, data);
  }
  const Complex<C> &k()
  {
    return block().complex();
  }
  litestl::util::Vector<cd::PickHit> pick(const cd::ViewMath &view, double x, double y, const cd::PickOptions &o)
  {
    UT_CHECK(cd::evaluateScene(ctx).ok());
    litestl::util::Vector<cd::PickHit> hits;
    UT_CHECK(cd::pickScene(ctx, scene, view, x, y, o, {}, hits).ok());
    return hits;
  }
  litestl::util::Vector<cd::PickHit> pick_at(const cd::ViewMath &view, const d3 &p, const cd::PickOptions &o)
  {
    const cd::ViewPoint vp = view.project(p);
    UT_CHECK(vp.visible && !vp.behind);
    return pick(view, vp.x, vp.y, o);
  }
};

/* ---- complexes ---- */

/** Builds through an unvalidated editor of a fresh fixture. */
template <class Fn> Complex<C> build(Fn &&fn)
{
  test::Fixture<C> fx;
  {
    Editor<C> ed(fx.k, &fx.j);
    ed.options().validate = ValidateMode::None;
    fn(ed);
  }
  return std::move(fx.k);
}

/** A square of side @p s in z = @p z, from (x0, y0), with its four edges and,
 * if @p face, one face wound counterclockwise seen from +z. */
void square(Editor<C> &ed, double x0, double y0, double z, double s, uint64_t id, bool face, VertRef *out = nullptr)
{
  VertRef v[4];
  const double xy[4][2] = {{x0, y0}, {x0 + s, y0}, {x0 + s, y0 + s}, {x0, y0 + s}};
  for (int i = 0; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], z), test::pid(id + uint64_t(i)), &v[i]),
                EditCode::Ok);
  }
  for (int i = 0; i < 4; i++) {
    EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
  }
  if (face) {
    const uint32_t sizes[1] = {4};
    EXPECT_EDIT(ed, ed.make_face(v, sizes, test::pid(id + 10)), EditCode::Ok);
  }
  if (out) {
    for (int i = 0; i < 4; i++) {
      out[i] = v[i];
    }
  }
}

/** Two triangles sharing the diagonal (0,0)-(2,2), in z = 0: A = (0,0) (2,0)
 * (2,2) and B = (0,0) (2,2) (0,2), both counterclockwise seen from +z. */
Complex<C> two_triangles()
{
  return build([](Editor<C> &ed) {
    VertRef v[4];
    const double xy[4][2] = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 0), test::pid(100 + uint64_t(i)), &v[i]),
                  EditCode::Ok);
    }
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
    }
    EXPECT_EDIT(ed, ed.make_edge(v[0], v[2]), EditCode::Ok);
    const uint32_t sizes[1] = {3};
    const VertRef a[3] = {v[0], v[1], v[2]}, b[3] = {v[0], v[2], v[3]};
    EXPECT_EDIT(ed, ed.make_face(a, sizes, test::pid(110)), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_face(b, sizes, test::pid(111)), EditCode::Ok);
  });
}

/** A square face of side 2 in z = 0, and a lone vertex 1 m under its centre. */
Complex<C> sheet_over_vertex()
{
  return build([](Editor<C> &ed) {
    square(ed, 0, 0, 0, 2, 200, true);
    EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(1, 1, -1), test::pid(220)), EditCode::Ok);
  });
}

/** A square face of side 2 whose corner (2, 0) is moved to (1, 2.5), so its
 * loop crosses itself in its own plane and T(f) fails (SP1's bowtie). */
Complex<C> bowtie()
{
  return build([](Editor<C> &ed) {
    VertRef v[4];
    square(ed, 0, 0, 0, 2, 300, true, v);
    EXPECT_EDIT(ed, ed.set_position(v[1], test::fpt<C>(1, 2.5, 0)), EditCode::Ok);
  });
}

Complex<C> terrain()
{
  test::TerrainSheet ts;
  UT_CHECK(test::build_terrain(ts));
  return std::move(ts.k());
}

/* ---- facts about a complex, by other routes than the cache's ---- */

d3 pos(const Complex<C> &k, uint32_t v)
{
  return geom::to_double3<C>(k.pos(VertRef(v)));
}

/** The live vertex row at @p p, or UINT32_MAX. */
uint32_t vertex_at(const Complex<C> &k, const d3 &p)
{
  uint32_t row = UINT32_MAX;
  k.verts.for_each_live([&](uint32_t v) {
    if (sd::dist2(pos(k, v), p) < 1e-18) {
      row = v;
    }
  });
  return row;
}

/** A face's outer loop, as gathered points. */
std::vector<d3> outer_loop(const Complex<C> &k, uint32_t f)
{
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  std::vector<d3> out;
  if (!tess.gather(k, FaceRef(f), sk)) {
    return out;
  }
  const auto &fp = tess.points();
  for (uint32_t i = fp.off[0]; i < fp.off[1]; i++) {
    out.push_back(geom::to_double3<C>(fp.pts[i]));
  }
  return out;
}

/** The Newell normal of a face's outer loop: its front, by the loop's
 * winding, without T(f). */
d3 front_of(const Complex<C> &k, uint32_t f)
{
  const std::vector<d3> l = outer_loop(k, f);
  d3 n(0, 0, 0);
  for (size_t i = 0; i < l.size(); i++) {
    const d3 &a = l[i], &b = l[(i + 1) % l.size()];
    n[0] += (a[1] - b[1]) * (a[2] + b[2]);
    n[1] += (a[2] - b[2]) * (a[0] + b[0]);
    n[2] += (a[0] - b[0]) * (a[1] + b[1]);
  }
  return n;
}

/** The live face whose outer loop has a corner at @p p and none at @p q. */
uint32_t face_with(const Complex<C> &k, const d3 &p, const d3 &q)
{
  uint32_t row = UINT32_MAX;
  k.faces.for_each_live([&](uint32_t f) {
    bool hp = false, hq = false;
    for (const d3 &c : outer_loop(k, f)) {
      hp = hp || sd::dist2(c, p) < 1e-18;
      hq = hq || sd::dist2(c, q) < 1e-18;
    }
    if (hp && !hq) {
      row = f;
    }
  });
  return row;
}

cd::PickOptions options(double radius, uint32_t domains = ~0u, bool occlusion = true)
{
  cd::PickOptions o;
  o.radius = radius;
  o.domains = domains;
  o.occlusion = occlusion;
  return o;
}

uint32_t bit(cd::ElementDomain d)
{
  return cd::domainBit(d);
}

/* ---- T1: each domain, and the winding ---- */

void test_each_domain()
{
  PickScene s(two_triangles());
  const Complex<C> &k = s.k();
  Cam above;
  above.eye = d3(1, 1, 4);
  above.target = d3(1, 1, 0);
  const cd::ViewMath view = view_of(above);

  /* a vertex */
  const uint32_t v1 = vertex_at(k, d3(2, 0, 0));
  UT_CHECK(v1 != UINT32_MAX);
  {
    const auto hits = s.pick_at(view, d3(2, 0, 0), options(4));
    UT_CHECK(hits.size() == 1 && hits[0].domain == cd::ElementDomain::Point && hits[0].element == int32_t(v1));
  }
  /* an edge's middle: the edge (0,0)-(2,0), whose hit is on it */
  {
    const auto hits = s.pick_at(view, d3(1, 0, 0), options(4));
    UT_CHECK(hits.size() == 1 && hits[0].domain == cd::ElementDomain::Edge);
    if (hits.size() == 1) {
      UT_CHECK(std::abs(hits[0].point[1]) < 1e-9 && hits[0].thin);
      UT_CHECK(k.edges.live(uint32_t(hits[0].element)));
    }
  }
  /* inside face A, from above and from below */
  const uint32_t fa = face_with(k, d3(2, 0, 0), d3(0, 2, 0));
  UT_CHECK(fa != UINT32_MAX);
  const d3 front = front_of(k, fa);
  UT_CHECK(front[2] > 0); /* counterclockwise seen from +z */
  const d3 inside(1.5, 0.5, 0);
  Cam below = above;
  below.eye = d3(1, 1, -4);
  for (int side = 0; side < 2; side++) {
    const cd::ViewMath vw = side == 0 ? view : view_of(below);
    const auto hits = s.pick_at(vw, inside, options(2));
    UT_CHECK(hits.size() == 1 && hits[0].domain == cd::ElementDomain::Face && hits[0].element == int32_t(fa));
    if (hits.size() == 1) {
      const cd::PickHit &h = hits[0];
      UT_CHECK(h.covers() && !h.thin);
      UT_CHECK(sd::dist2(h.point, inside) < 1e-12);
      UT_CHECK(sd::dot(h.normal, front) > 0);       /* the face's front, whichever side looks */
      UT_CHECK(h.backFacing == (side == 1));        /* seen from behind */
    }
  }
}

/** T1 on a projected face: the terrain sheet's, whose front comes from its
 * projection axis. Seen from above at the first triangle's centre. */
void test_projected_face()
{
  PickScene s(terrain());
  const Complex<C> &k = s.k();
  Skeleton<C> sk(k);
  uint32_t face = UINT32_MAX;
  d3 centre;
  k.faces.for_each_live([&](uint32_t f) {
    FaceTess<C> tess;
    if (face == UINT32_MAX && tess.build(k, FaceRef(f), sk) == topo::TessStatus::Ok && !tess.triangles().empty()) {
      const geom::Triangle &t = tess.triangles()[0];
      d3 c(0, 0, 0);
      for (int i = 0; i < 3; i++) {
        const d3 p = geom::to_double3<C>(tess.corner(t, i));
        for (int a = 0; a < 3; a++) {
          c[a] += p[a] / 3;
        }
      }
      face = f;
      centre = c;
    }
  });
  UT_CHECK(face != UINT32_MAX);
  if (face == UINT32_MAX) {
    return;
  }
  const d3 front = front_of(k, face);
  const coredcc::Box3d box = sd::current(s.block()).box;
  const double size = std::max(box.max[0] - box.min[0], box.max[1] - box.min[1]);
  Cam c;
  c.eye = d3(centre[0], centre[1], box.max[2] + 2 * size);
  c.target = centre;
  c.z_near = size * 1e-3;
  c.z_far = size * 10;
  const auto hits = s.pick_at(view_of(c), centre, options(1, bit(cd::ElementDomain::Face)));
  UT_CHECK(hits.size() == 1 && hits[0].element == int32_t(face));
  if (hits.size() == 1) {
    UT_CHECK(sd::dot(hits[0].normal, front) > 0);
    UT_CHECK(hits[0].backFacing == (front[2] < 0));
  }
}

/* ---- T2: the domains mask ---- */

void test_domains()
{
  PickScene s(two_triangles());
  Cam above;
  above.eye = d3(1, 1, 4);
  above.target = d3(1, 1, 0);
  const cd::ViewMath view = view_of(above);
  /* Face only, at a vertex: no vertex or edge */
  {
    cd::PickOptions o = options(4, bit(cd::ElementDomain::Face));
    o.everyDomain = true;
    for (const cd::PickHit &h : s.pick_at(view, d3(2, 0, 0), o)) {
      UT_CHECK(h.domain == cd::ElementDomain::Face);
    }
  }
  /* Point only and Edge only, with occlusion on, inside a face far from
   * every vertex and edge: the faces are given to occlude, and nothing of
   * theirs comes back (a face given under a stale domain would) */
  for (cd::ElementDomain d : {cd::ElementDomain::Point, cd::ElementDomain::Edge}) {
    cd::PickOptions o = options(2, bit(d));
    o.everyDomain = true;
    UT_CHECK(s.pick_at(view, d3(1.5, 0.5, 0), o).size() == 0);
    /* and near a vertex or edge, only that domain */
    o.radius = 400;
    const auto hits = s.pick_at(view, d3(1.5, 0.5, 0), o);
    UT_CHECK(hits.size() > 0);
    for (const cd::PickHit &h : hits) {
      UT_CHECK(h.domain == d);
    }
  }
}

/* ---- T3: occlusion, through the slot ---- */

struct Direct {
  cd::PickCursor cursor;
  cd::PickQuery query;
  Direct(const cd::ViewMath &view, double x, double y, const cd::PickOptions &o, double mvd = INFINITY, bool near = true)
      : cursor(view, x, y, o), query(cursor, identity(), mvd, near)
  {
  }
};

void test_occlusion()
{
  PickScene s(sheet_over_vertex());
  const Complex<C> &k = s.k();
  const uint32_t under = vertex_at(k, d3(1, 1, -1));
  UT_CHECK(under != UINT32_MAX);
  Cam above;
  above.eye = d3(1, 1, 4);
  above.target = d3(1, 1, 0);
  const cd::ViewMath view = view_of(above);
  const cd::ViewPoint at = view.project(d3(1, 1, -1));
  for (uint32_t domains : {~0u, bit(cd::ElementDomain::Point)}) {
    for (bool occlusion : {true, false}) {
      Direct d(view, at.x, at.y, options(4, domains, occlusion));
      cd::PickSink sink(d.query);
      sd::pick(s.block(), d.query, sink);
      const cd::PickHit *vh = nullptr;
      for (const auto &c : sink.kept()) {
        if (c.hit.domain == cd::ElementDomain::Point && c.hit.element == int32_t(under)) {
          vh = &c.hit;
        }
      }
      UT_CHECK(vh != nullptr);
      if (!vh) {
        continue;
      }
      /* the gap (1 m) is far more than slope x reach at the face (a few mm) */
      if (occlusion) {
        UT_CHECK(sink.occluder().behind < vh->viewDistance);
      }
      else {
        UT_CHECK(std::isinf(sink.occluder().viewDistance));
      }
    }
  }
}

/* ---- T4: a face without T(f) ---- */

void test_failed_tess()
{
  PickScene s(bowtie());
  const Complex<C> &k = s.k();
  uint32_t face = UINT32_MAX;
  Skeleton<C> sk(k);
  k.faces.for_each_live([&](uint32_t f) {
    FaceTess<C> tess;
    UT_CHECK(!(tess.build(k, FaceRef(f), sk) == topo::TessStatus::Ok && !tess.triangles().empty()));
    face = f;
  });
  UT_CHECK(face != UINT32_MAX);
  Cam above;
  above.eye = d3(1, 1, 4);
  above.target = d3(1, 1, 0);
  /* the middle of its loop's side (0, 2) -> (0, 0) */
  const auto hits = s.pick_at(view_of(above), d3(0, 1, 0), options(3, bit(cd::ElementDomain::Face)));
  UT_CHECK(hits.size() == 1 && hits[0].element == int32_t(face) && hits[0].thin);
}

/* ---- T5: culling never changes what the sink keeps ---- */

using Kept = std::vector<std::tuple<int, int32_t, double, double>>;

Kept kept_of(const cd::PickSink &sink)
{
  Kept out;
  for (const auto &c : sink.kept()) {
    out.emplace_back(int(c.hit.domain), c.hit.element, c.hit.distance, c.hit.viewDistance);
  }
  return out;
}

void culling_is_exact(const char *name, Complex<C> &&k, int rounds, uint64_t seed)
{
  PickScene s(std::move(k));
  const Complex<C> &kk = s.k();
  std::vector<d3> pts;
  kk.verts.for_each_live([&](uint32_t v) { pts.push_back(pos(kk, v)); });
  if (pts.empty()) {
    return;
  }
  const coredcc::Box3d box = sd::current(s.block()).box;
  d3 mid, ext;
  for (int a = 0; a < 3; a++) {
    mid[a] = (box.min[a] + box.max[a]) / 2;
    ext[a] = box.max[a] - box.min[a];
  }
  const double size = std::max({ext[0], ext[1], ext[2], 1e-3});
  std::mt19937_64 rng(seed);
  auto uni = [&](double lo, double hi) { return std::uniform_real_distribution<double>(lo, hi)(rng); };
  auto coin = [&]() { return (rng() & 1) != 0; };
  int nonempty = 0, cut = 0;
  for (int round = 0; round < rounds; round++) {
    Cam c;
    c.ortho = rng() % 3 == 0;
    const double dist = size * uni(0.3, 3.0);
    d3 dir(uni(-1, 1), uni(-1, 1), uni(-1, 1));
    const double len = std::sqrt(sd::dot(dir, dir));
    if (!(len > 1e-3)) {
      continue;
    }
    c.target = d3(mid[0] + uni(-0.3, 0.3) * ext[0], mid[1] + uni(-0.3, 0.3) * ext[1], mid[2]);
    c.eye = d3(c.target[0] + dir[0] / len * dist, c.target[1] + dir[1] / len * dist, c.target[2] + dir[2] / len * dist);
    c.up = std::abs(dir[2] / len) > 0.9 ? d3(0, 1, 0) : d3(0, 0, 1);
    c.half = size * uni(0.2, 1.0);
    /* a near plane behind the eye (orthographic), and far planes that cut */
    c.z_near = c.ortho ? size * uni(-2, 0.5) : size * std::pow(10.0, uni(-4, -1));
    c.z_far = coin() ? dist + size * uni(-0.5, 0.5) : size * 100;
    if (!(c.z_far > c.z_near)) {
      continue;
    }
    const cd::ViewMath view = view_of(c);
    /* near a vertex, most of the time */
    const cd::ViewPoint vp = view.project(pts[rng() % pts.size()]);
    cd::PickOptions o;
    o.radius = uni(0, 8);
    const double jitter = 0.7 * o.radius + 1;
    const double x = (vp.behind || rng() % 5 == 0) ? uni(0, 800) : vp.x + uni(-jitter, jitter);
    const double y = (vp.behind || rng() % 5 == 0) ? uni(0, 600) : vp.y + uni(-jitter, jitter);
    o.shapeRadius = coin() ? 0 : uni(0, 3);
    {
      const cd::ElementDomain ds[3] = {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face};
      const uint32_t pick_bits = 1 + uint32_t(rng() % 7); /* a non-empty subset */
      o.domains = 0;
      for (int i = 0; i < 3; i++) {
        o.domains |= (pick_bits >> i & 1) ? bit(ds[i]) : 0;
      }
    }
    o.occlusion = coin();
    const double mvd = coin() ? INFINITY : dist * uni(0.5, 2.0);
    Direct d(view, x, y, o, mvd, coin());
    cd::PickSink culled(d.query), all(d.query);
    sd::pick(s.block(), d.query, culled, true);
    sd::pick(s.block(), d.query, all, false);
    const Kept a = kept_of(culled), b = kept_of(all);
    if (a != b) {
      UT_CHECK(!"culling changed what the sink keeps");
      fprintf(stderr, "  %s, round %d: %zu kept culled, %zu unculled\n", name, round, a.size(), b.size());
      return;
    }
    UT_CHECK(culled.occluder().viewDistance == all.occluder().viewDistance &&
             culled.occluder().behind == all.occluder().behind);
    nonempty += !a.empty();
    cut += std::isfinite(mvd);
  }
  printf("  %s: %d rounds, %d with hits, %d with a finite maxViewDistance\n", name, rounds, nonempty, cut);
  UT_CHECK(nonempty * 5 >= rounds); /* the oracle was asked something */
}

void test_culling_is_exact()
{
  culling_is_exact("two triangles", two_triangles(), 300, 1);
  culling_is_exact("sheet over vertex", sheet_over_vertex(), 300, 2);
  culling_is_exact("bowtie", bowtie(), 300, 3);
  culling_is_exact("terrain", terrain(), 60, 4);
}

/* ---- T6: picks follow edits ---- */

template <class Fn> void edit(ComplexBlock<C> &b, Fn &&fn)
{
  auto ed = dcc::test_access::mutable_editor(b);
  ed->options().validate = ValidateMode::None;
  UT_CHECK(ed->begin("edit") == EditCode::Ok);
  UT_CHECK(fn(*ed) == EditCode::Ok);
  UT_CHECK(ed->commit() == EditCode::Ok);
}

void test_freshness()
{
  PickScene s(two_triangles());
  const Complex<C> &k = s.k();
  Cam above;
  above.eye = d3(1, 1, 4);
  above.target = d3(1, 1, 0);
  const cd::ViewMath view = view_of(above);
  const uint32_t v1 = vertex_at(k, d3(2, 0, 0));
  const uint32_t fa = face_with(k, d3(2, 0, 0), d3(0, 2, 0));
  (void)s.pick_at(view, d3(1.5, 0.5, 0), options(2)); /* fills the cache */
  /* the vertex moves (inside the old bounds): its hit follows it */
  edit(s.block(), [&](Editor<C> &ed) { return ed.set_position(VertRef(v1), test::fpt<C>(1.5, 0.25, 0)); });
  {
    const auto hits = s.pick_at(view, d3(1.5, 0.25, 0), options(4, bit(cd::ElementDomain::Point)));
    UT_CHECK(hits.size() == 1 && hits[0].element == int32_t(v1));
    UT_CHECK(s.pick_at(view, d3(2, 0, 0), options(4, bit(cd::ElementDomain::Point))).size() == 0);
  }
  /* face A is killed: no longer found */
  edit(s.block(), [&](Editor<C> &ed) { return ed.kill_face(FaceRef(fa)); });
  for (const cd::PickHit &h : s.pick_at(view, d3(1.6, 0.4, 0), options(2, bit(cd::ElementDomain::Face)))) {
    UT_CHECK(h.element != int32_t(fa));
  }
}

} // namespace

int main()
{
  test_each_domain();
  test_projected_face();
  test_domains();
  test_occlusion();
  test_failed_tess();
  test_culling_is_exact();
  test_freshness();
  return ut_test_end();
}
