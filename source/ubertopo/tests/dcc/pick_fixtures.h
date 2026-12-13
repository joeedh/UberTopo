#pragma once

/* Fixtures shared by the pick and region tests (plans 2026-12-02-complex-pick
 * and 2026-12-03-complex-region): views, a scene with one complex object,
 * small complexes, and facts about them found without the spatial cache. */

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
    UT_CHECK(cd::Scene::of(lib, scene)->add(lib, scene, ob).ok());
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

/** Commits one edit to the block through its own editor. */
template <class Fn> void edit(ComplexBlock<C> &b, Fn &&fn)
{
  auto ed = dcc::test_access::mutable_editor(b);
  ed->options().validate = ValidateMode::None;
  UT_CHECK(ed->begin("edit") == EditCode::Ok);
  UT_CHECK(fn(*ed) == EditCode::Ok);
  UT_CHECK(ed->commit() == EditCode::Ok);
}

} // namespace
