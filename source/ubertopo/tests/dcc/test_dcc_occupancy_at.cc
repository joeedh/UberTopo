/* ubertopo.complex.setOccupancyAt (plan 2026-12-20-occupancy-at-point).
 *
 * The complex is a room with walls, as in test_dcc_occupancy: a box in a box,
 * shown by an object in a scene. The walls are between the boxes, the room is
 * inside the inner one. Also two solids that cross, and a room that crosses an
 * L-shaped solid, whose nesting is wrong. */

#include "dcc_rig.h"
#include "nothing_to_do.h"
#include "../support/locate_oracle.h"
#include "../support/splitmix64.h"

#include "coredcc/scene/builtins.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "litestl/math/transform.h"

#include <cmath>
#include <string>
#include <vector>

namespace {

using O = topo::Occupancy;
using d3 = litestl::math::double3;
using dcc::id_key;

constexpr int kFront = 0, kBack = 1;

/* the room with walls */
Complex<C> room_with_walls()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {8, 8, 8});
  g.face({{{2, 2, 2}, {6, 2, 2}, {6, 6, 2}, {2, 6, 2}}}); /* wound toward the room */
  g.box({2, 2, 2}, {6, 6, 6});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br));
  UT_CHECK(build_regions(k, rr));
  return k;
}

struct Site {
  Rig r;
  cd::BlockHandle scene, ob, h;
  const cd::CommandDef *def = nullptr;

  explicit Site(Complex<C> k)
  {
    UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    r.ctx.setScene(scene);
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "Site", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
    cd::Result<cd::BlockHandle> o = cd::newObject(r.lib, "Ob", cd::kTrsTransform);
    UT_CHECK(o.ok());
    ob = *o;
    UT_CHECK(r.lib.writeRef(obj().data.cell(), r.lib.get(h)->id()).ok());
    UT_CHECK(cd::Scene::of(r.lib, scene)->add(r.lib, scene, ob).ok());
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexSetOccupancyAtCommand);
    UT_CHECK(def != nullptr);
  }
  cd::Object &obj()
  {
    r.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(r.lib.get(ob)->id()));
    return *static_cast<cd::Object *>(r.lib.get(ob)->clientData());
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  ident::PersistentId hash()
  {
    return content_hash(k());
  }
  /* the world matrix, as the command reads it */
  cd::mat4d world()
  {
    cd::Result<cd::TransformState> st = cd::computeState(r.lib, ob, 0.0);
    UT_CHECK(st.ok());
    return st.ok() ? st->world : cd::mat4d();
  }
  /* a point of the complex, in grid units, in the world */
  d3 to_world(const d3 &grid)
  {
    const double u = test::unit<C>();
    return litestl::math::transformPoint(world(), d3(grid[0] * u, grid[1] * u, grid[2] * u));
  }
  cd::PropertyBag inputs(const d3 &world, O v)
  {
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("object", cd::detail::pointerTo(r.lib, ob)).ok());
    UT_CHECK(in.set("point", cd::PropValue::ofVec3(world[0], world[1], world[2])).ok());
    UT_CHECK(in.set("value", cd::PropValue::ofEnum(int64_t(v))).ok());
    return in;
  }
  struct Marked {
    cd::Status status;
    ident::PersistentId face{};
    int side = -1;
  };
  Marked run(cd::PropertyBag in)
  {
    Marked m;
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    m.status = out.status();
    if (out.ok()) {
      const cd::StableRef *ref = out->get("face") ? out->get("face")->tryPointer() : nullptr;
      UT_CHECK(ref && ref->key.size() == 2);
      if (ref && ref->key.size() == 2) {
        UT_CHECK(dcc::parse_id_key(std::string_view(ref->key[1].text.c_str()), &m.face));
        UT_CHECK(ref->type == cd::StructId::of(dcc::kFaceStruct));
        UT_CHECK(ref->owner == cd::OwnerKey::ofBlock(r.lib.get(h)->id()));
      }
      m.side = int(out->get("side")->asEnum());
    }
    return m;
  }
  /* by grid point of the complex */
  Marked mark(const d3 &grid, O v)
  {
    return run(inputs(to_world(grid), v));
  }
  O read(ident::PersistentId face, int side)
  {
    cd::Context c(&r.rt, &r.lib, dcc::complex_ref(r.lib, h));
    const cd::Result<cd::PropValue> v = cd::getValue(
        c, "faces[\"" + id_key(face) + "\"]." + (side == kFront ? "occupancyFront" : "occupancyBack"));
    UT_CHECK(v.ok());
    return v.ok() ? O(v->asEnum()) : O(99);
  }
  /* the region on that side, by its persistent ID */
  ident::PersistentId region_of(ident::PersistentId face, int side)
  {
    const topo::IdLookup l = r.data(h).editor().find_id(Grp::Faces, face);
    UT_CHECK(l.count == 1);
    const RegionRef rg = k().region(FaceRef(l.row), uint32_t(side));
    return k().regions.template get<".id">()[rg.i];
  }
  /* the region holding a grid point, from the oracle (clean regions) */
  ident::PersistentId region_at(const d3 &grid)
  {
    test::Oracle<C> o(k());
    const double u = test::unit<C>();
    const uint32_t rg = o.region(geom::Point<C>(grid[0] * u, grid[1] * u, grid[2] * u));
    UT_CHECK(rg != NONE);
    return k().regions.template get<".id">()[rg == NONE ? 0 : rg];
  }
  void refused(cd::PropertyBag in, cd::StatusCode code, const char *text)
  {
    const ident::PersistentId before = hash();
    const bool dirty = k().regions_dirty;
    const int size = r.history.size(), cursor = r.history.cursor();
    const uint32_t undo = r.journal(h).undo_count(), redo = r.journal(h).redo_count();
    const Marked m = run(std::move(in));
    const bool as_said =
        !m.status.ok() && m.status.code() == code && std::string(m.status.message()).find(text) != std::string::npos;
    UT_CHECK(as_said);
    if (!as_said) {
      fprintf(stderr, "  expected '%s', got: %s\n", text, m.status.ok() ? "ok" : m.status.message());
    }
    UT_CHECK(hash() == before && k().regions_dirty == dirty);
    UT_CHECK(r.history.size() == size && r.history.cursor() == cursor);
    UT_CHECK(r.journal(h).undo_count() == undo && r.journal(h).redo_count() == redo);
  }
  void refused_at(const d3 &grid, cd::StatusCode code, const char *text)
  {
    refused(inputs(to_world(grid), O::Solid), code, text);
  }
  void dirty()
  {
    const cd::Status s = r.run(r.sheet, h, 0);
    UT_CHECK(s.ok() && k().regions_dirty);
  }
};

#define UT_OK(call)                                                                      \
  do {                                                                                   \
    const cd::Status st_ = (call);                                                       \
    UT_CHECK(st_.ok());                                                                  \
    if (!st_.ok()) {                                                                     \
      fprintf(stderr, "  %s: %s\n", #call, st_.message());                               \
    }                                                                                    \
  } while (0)

/* marks the space at @p grid with @p v and checks the outputs name it */
void expect_mark(Site &s, const d3 &grid, O v)
{
  const ident::PersistentId want = s.region_at(grid);
  const Site::Marked m = s.mark(grid, v);
  UT_OK(m.status);
  if (!m.status.ok()) {
    return;
  }
  UT_CHECK(s.region_of(m.face, m.side) == want);
  UT_CHECK(s.read(m.face, m.side) == v);
}

/* ---- marking ---- */

void test_mark()
{
  Site s(room_with_walls());
  const d3 room(4, 4, 4), walls(1, 1, 1);
  expect_mark(s, room, O::Empty);
  expect_mark(s, walls, O::Solid);
  /* the same again: nothing changes, and the outputs are still written */
  {
    const ident::PersistentId before = s.hash();
    expect_mark(s, d3(3, 5, 4.5), O::Empty);
    UT_CHECK(s.hash() == before);
  }
  /* one undo step each; undo and redo restore the hashes */
  {
    const ident::PersistentId h0 = s.hash();
    expect_mark(s, room, O::Solid);
    const ident::PersistentId h1 = s.hash();
    UT_CHECK(h1 != h0);
    UT_OK(s.r.undo());
    UT_CHECK(s.hash() == h0);
    UT_OK(s.r.redo());
    UT_CHECK(s.hash() == h1);
  }
  /* the first mark adds the column: still one step */
  {
    Site t(room_with_walls());
    const ident::PersistentId h0 = t.hash();
    expect_mark(t, room, O::Empty);
    UT_CHECK(t.hash() != h0);
    UT_OK(t.r.undo());
    UT_CHECK(t.hash() == h0 && t.k().regions.group().find_any("medium.occupancy") == nullptr);
  }
}

/* a space that has the value already: no step, and the outputs are written */
void test_nothing_to_change()
{
  const d3 room(4, 4, 4), walls(1, 1, 1);
  {
    Site s(room_with_walls());
    s.r.a = s.h;
    Site::Marked first;
    check_nothing_to_do(
        s.r,
        [&] {
          first = s.mark(room, O::Empty);
          UT_OK(first.status);
        },
        [&] {
          const Site::Marked m = s.mark(room, O::Empty);
          UT_OK(m.status);
          UT_CHECK(m.face == first.face && m.side == first.side && s.read(m.face, m.side) == O::Empty);
          expect_mark(s, d3(3, 5, 4.5), O::Empty); /* the room again, by another point */
        });
  }
  /* The regions are out of date: the rebuild is a step, and the same call after it is none */
  for (const O v : {O::Unknown, O::Solid}) {
    Site s(room_with_walls());
    s.r.a = s.h;
    UT_OK(cd::registerSceneCommands(s.r.rt)); /* for saving */
    if (v != O::Unknown) {
      expect_mark(s, walls, v);
    }
    s.dirty();
    const ident::PersistentId h0 = s.hash();
    const int size = s.r.history.size();
    const uint32_t n = s.r.journal(s.h).undo_count();
    UT_OK(s.mark(walls, v).status);
    const ident::PersistentId h1 = s.hash();
    UT_CHECK(!s.k().regions_dirty && s.r.history.size() == size + 1 && s.r.journal(s.h).undo_count() == n + 1);
    check_untouched(s.r, [&] { expect_mark(s, walls, v); });
    UT_OK(s.r.undo());
    UT_CHECK(s.hash() == h0 && s.k().regions_dirty);
    UT_OK(s.r.redo());
    UT_CHECK(s.hash() == h1 && !s.k().regions_dirty);
  }
}

/* ---- refusals ---- */

void test_refused()
{
  Site s(room_with_walls());
  using cd::StatusCode;
  s.refused_at(d3(10, 4, 4), StatusCode::InvalidArgument, "outside every space");
  s.refused_at(d3(-3, -3, -3), StatusCode::InvalidArgument, "outside every space");
  s.refused_at(d3(4, 4, 6), StatusCode::InvalidArgument, "lies on a face");
  s.refused_at(d3(2, 2, 2), StatusCode::InvalidArgument, "lies on a face");
  /* near the room's ceiling: below eps refused, above it marked */
  {
    const double u = test::unit<C>();
    const double eps = std::ldexp(1.0, -40); /* |w|, |y| and the inverse are at most 1 */
    s.refused(s.inputs(d3(4 * u, 4 * u, 6 * u - eps / 4), O::Solid), StatusCode::InvalidArgument, "too near a face");
    s.refused(s.inputs(d3(4 * u, 4 * u, 6 * u + eps / 2), O::Solid), StatusCode::InvalidArgument, "too near a face");
    const Site::Marked m = s.run(s.inputs(d3(4 * u, 4 * u, 6 * u - 4 * eps), O::Empty));
    UT_OK(m.status);
    UT_CHECK(m.status.ok() && s.region_of(m.face, m.side) == s.region_at(d3(4, 4, 4)));
  }
  /* inputs */
  {
    /* coredcc refuses NaN before the command sees it; infinity reaches it */
    cd::PropertyBag in = s.inputs(s.to_world(d3(4, 4, 4)), O::Solid);
    UT_CHECK(!in.set("point", cd::PropValue::ofVec3(NAN, 0, 0)).ok());
    UT_CHECK(in.set("point", cd::PropValue::ofVec3(0, INFINITY, 0)).ok());
    s.refused(std::move(in), StatusCode::InvalidArgument, "isn't finite");
    in = s.inputs(s.to_world(d3(4, 4, 4)), O::Solid);
    /* one that is finite in the world but not in the complex: a huge scale's
     * inverse doesn't overflow, so a point near the largest double */
    UT_CHECK(in.set("point", cd::PropValue::ofVec3(1e308, 1e308, 1e308)).ok());
    s.obj().channels.set(cd::trs::kScale + 0, 1e-300);
    s.refused(std::move(in), StatusCode::InvalidArgument, "isn't finite");
    s.obj().channels.set(cd::trs::kScale + 0, 1);
  }
  {
    cd::PropertyBag in = s.def->newInputs();
    UT_CHECK(in.set("object", cd::detail::pointerTo(s.r.lib, s.ob)).ok());
    UT_CHECK(in.set("value", cd::PropValue::ofEnum(1)).ok());
    const ident::PersistentId before = s.hash();
    UT_CHECK(!s.run(std::move(in)).status.ok()); /* no point */
    UT_CHECK(s.hash() == before);
  }
  {
    cd::PropertyBag in = s.def->newInputs();
    UT_CHECK(in.set("object", cd::detail::pointerTo(s.r.lib, s.ob)).ok());
    UT_CHECK(in.set("point", cd::PropValue::ofVec3(0, 0, 0)).ok());
    const ident::PersistentId before = s.hash();
    UT_CHECK(!s.run(std::move(in)).status.ok()); /* no value */
    UT_CHECK(s.hash() == before);
  }
  /* an object that shows no complex, and a block that isn't an object */
  {
    cd::Result<cd::BlockHandle> o = cd::newObject(s.r.lib, "Empty", cd::kTrsTransform);
    UT_CHECK(o.ok());
    cd::PropertyBag in = s.inputs(d3(0, 0, 0), O::Solid);
    UT_CHECK(in.set("object", cd::detail::pointerTo(s.r.lib, *o)).ok());
    s.refused(std::move(in), StatusCode::FailedPrecondition, "its data isn't a complex");
    cd::PropertyBag in2 = s.inputs(d3(0, 0, 0), O::Solid);
    UT_CHECK(in2.set("object", cd::detail::pointerTo(s.r.lib, s.h)).ok());
    s.refused(std::move(in2), StatusCode::TypeMismatch, "isn't an object");
  }
  /* a matrix that can't be inverted */
  {
    s.obj().channels.set(cd::trs::kScale + 1, 0);
    s.refused(s.inputs(d3(0, 0, 0), O::Solid), StatusCode::FailedPrecondition, "can't be inverted");
    s.obj().channels.set(cd::trs::kScale + 1, 1);
  }
  /* canRun says the same as exec, before it */
  {
    cd::PropertyBag in = s.inputs(d3(0, 0, 0), O::Solid);
    UT_CHECK(in.set("object", cd::detail::pointerTo(s.r.lib, s.h)).ok());
    UT_CHECK(!s.r.ex.canRun(s.r.ctx, *s.def, in).ok());
    UT_CHECK(s.r.ex.canRun(s.r.ctx, *s.def, s.inputs(s.to_world(d3(4, 4, 4)), O::Solid)).ok());
    s.obj().channels.set(cd::trs::kScale + 2, 0);
    UT_CHECK(!s.r.ex.canRun(s.r.ctx, *s.def, s.inputs(d3(0, 0, 0), O::Solid)).ok());
    s.obj().channels.set(cd::trs::kScale + 2, 1);
  }
  /* an object whose data is a block of another type: the scene */
  {
    cd::Result<cd::BlockHandle> o = cd::newObject(s.r.lib, "Odd", cd::kTrsTransform);
    UT_CHECK(o.ok());
    s.r.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(s.r.lib.get(*o)->id()));
    auto &odd = *static_cast<cd::Object *>(s.r.lib.get(*o)->clientData());
    UT_CHECK(s.r.lib.writeRef(odd.data.cell(), s.r.lib.get(s.scene)->id()).ok());
    cd::PropertyBag in = s.inputs(d3(0, 0, 0), O::Solid);
    UT_CHECK(in.set("object", cd::detail::pointerTo(s.r.lib, *o)).ok());
    s.refused(std::move(in), StatusCode::FailedPrecondition, "its data isn't a complex");
  }
  /* UNKNOWN where nothing is stated: no column is added */
  {
    Site t(room_with_walls());
    const ident::PersistentId h0 = t.hash();
    UT_OK(t.mark(d3(4, 4, 4), O::Unknown).status);
    UT_CHECK(t.hash() == h0 && t.k().regions.group().find_any("medium.occupancy") == nullptr);
  }
  /* a column of that name and another type, also for UNKNOWN */
  {
    Complex<C> k = room_with_walls();
    k.regions.group().template ensure<litestl::attr::Column<float>>("medium.occupancy");
    Site t(std::move(k));
    t.refused_at(d3(4, 4, 4), StatusCode::FailedPrecondition, "of another kind");
    t.refused(t.inputs(t.to_world(d3(4, 4, 4)), O::Unknown), StatusCode::FailedPrecondition, "of another kind");
  }
}

/* ---- the object's transform ---- */

void test_transforms()
{
  litestl::test::SplitMix64 rng(17);
  auto uni = [&](double a, double b) { return a + (b - a) * double(rng.below(1u << 30)) / double(1u << 30); };
  for (int i = 0; i < 24; i++) {
    Site s(room_with_walls());
    cd::Object &o = s.obj();
    for (int c = 0; c < 3; c++) {
      o.channels.set(cd::trs::kLocation + c, uni(-1e4, 1e4));
      o.channels.set(cd::trs::kRotationEuler + c, uni(-3, 3));
      const double sc = uni(0.01, 100) * (rng.below(4) == 0 ? -1 : 1); /* some mirror */
      o.channels.set(cd::trs::kScale + c, sc);
    }
    expect_mark(s, d3(4, 4, 4), O::Empty);
    expect_mark(s, d3(1, 7, 1), O::Solid);
    s.refused_at(d3(9, 4, 4), cd::StatusCode::InvalidArgument, "outside every space");
    s.refused_at(d3(4, 4, 6), cd::StatusCode::InvalidArgument, "");
  }
}

/* eps grows with the inverse: under a scale of 1/1000 a point 100 * 2^-40
 * from a face in the complex is 1/10 * 2^-40 from it in the world, and refused;
 * 4000 * 2^-40 away it is marked */
void test_eps_scale()
{
  Site s(room_with_walls());
  for (int c = 0; c < 3; c++) {
    s.obj().channels.set(cd::trs::kScale + c, 1e-3);
  }
  const double u = test::unit<C>();
  const double e = std::ldexp(1.0, -40);
  const cd::mat4d w = s.world();
  const d3 near = litestl::math::transformPoint(w, d3(4 * u, 4 * u, 6 * u - 100 * e));
  const d3 far = litestl::math::transformPoint(w, d3(4 * u, 4 * u, 6 * u - 4000 * e));
  s.refused(s.inputs(near, O::Solid), cd::StatusCode::InvalidArgument, "too near a face");
  const Site::Marked m = s.run(s.inputs(far, O::Empty));
  UT_OK(m.status);
  UT_CHECK(m.status.ok() && s.region_of(m.face, m.side) == s.region_at(d3(4, 4, 4)));
}

/* ---- dirty regions ---- */

void test_dirty()
{
  Site s(room_with_walls());
  s.dirty();
  /* the block's tree is current over a rebuilt copy, so the command needn't
   * build one: a rebuild writes no column the tree's stamps read */
  {
    Complex<C> copy(s.k());
    RegionReport rr;
    UT_CHECK(build_regions(copy, rr));
    UT_CHECK(s.r.data(s.h).face_bvh().current(copy));
  }
  /* refused on the scratch copy: nothing changes, the regions stay dirty */
  s.refused_at(d3(10, 4, 4), cd::StatusCode::InvalidArgument, "outside every space");
  /* marked: the rebuild and the mark are one step */
  const ident::PersistentId h0 = s.hash();
  const Site::Marked m = s.mark(d3(4, 4, 4), O::Empty);
  UT_OK(m.status);
  UT_CHECK(!s.k().regions_dirty);
  UT_CHECK(m.status.ok() && s.region_of(m.face, m.side) == s.region_at(d3(4, 4, 4)));
  UT_CHECK(m.status.ok() && s.read(m.face, m.side) == O::Empty);
  UT_OK(s.r.undo());
  UT_CHECK(s.hash() == h0 && s.k().regions_dirty);
  /* an edit undone, a refusal on dirty regions, and the edit can be redone */
  {
    Site t(room_with_walls());
    t.dirty();
    UT_OK(t.r.run(t.r.sheet, t.h, 1));
    const ident::PersistentId after = t.hash();
    UT_OK(t.r.ex.undo(t.r.ctx));
    UT_CHECK(t.k().regions_dirty && t.r.journal(t.h).redo_count() == 1);
    t.refused_at(d3(-1, 4, 4), cd::StatusCode::InvalidArgument, "outside every space");
    t.refused_at(d3(4, 4, 6), cd::StatusCode::InvalidArgument, "lies on a face");
    UT_OK(t.r.ex.redo(t.r.ctx));
    UT_CHECK(t.r.history.lastNotice().empty() && t.hash() == after);
  }
}

/* ---- solids that cross ---- */

/* two boxes that cross: neither is nested in the other */
void test_crossing_boxes()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({2, 2, 2}, {6, 6, 6});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br));
  UT_CHECK(build_regions(k, rr));
  Site s(std::move(k));
  s.refused_at(d3(3, 3, 3), cd::StatusCode::InvalidArgument, "more than one space claims it");
  expect_mark(s, d3(1, 1, 1), O::Solid);
  expect_mark(s, d3(5, 5, 5), O::Solid);
}

/* an L-shaped solid and a room that crosses it, whose outside shell is nested
 * in the L: what the plan accepted ("Solids that cross") */
void test_l_and_room()
{
  test::GridBuilder<C> g;
  /* the L: [0,12]x[0,4] and [0,4]x[0,12], 4 high, as one prism */
  const std::vector<test::I3> foot = {{0, 0, 0}, {12, 0, 0}, {12, 4, 0}, {4, 4, 0}, {4, 12, 0}, {0, 12, 0}};
  std::vector<test::I3> top;
  for (const auto &p : foot) {
    top.push_back({p[0], p[1], 4});
  }
  std::vector<test::I3> bottom(foot.rbegin(), foot.rend());
  g.face({bottom});
  g.face({top});
  for (size_t i = 0; i < foot.size(); i++) {
    const test::I3 &a = foot[i], &b = foot[(i + 1) % foot.size()];
    g.face({{a, b, {b[0], b[1], 4}, {a[0], a[1], 4}}});
  }
  /* the room: three of its four columns of corners are in the L */
  g.box({2, 2, 1}, {8, 6, 3});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br));
  UT_CHECK(build_regions(k, rr));
  Site s(std::move(k));
  const ident::PersistentId in_l = s.region_at(d3(10, 1, 2));
  const ident::PersistentId in_room = s.region_at(d3(7, 5, 2));
  UT_CHECK(in_l != in_room);
  /* the nesting is wrong: the room's outside is the L's region, so a point in
   * the room alone winds -1 about the L's region */
  const ident::PersistentId h0 = s.hash();
  s.refused_at(d3(7, 5, 2), cd::StatusCode::InvalidArgument, "more than one space claims it");
  /* in both: the room is marked, with no refusal */
  {
    const Site::Marked m = s.mark(d3(3, 3, 2), O::Empty);
    UT_OK(m.status);
    UT_CHECK(m.status.ok() && s.region_of(m.face, m.side) == in_room);
  }
  /* in the L alone: the L */
  {
    const Site::Marked m = s.mark(d3(10, 1, 2), O::Solid);
    UT_OK(m.status);
    UT_CHECK(m.status.ok() && s.region_of(m.face, m.side) == in_l);
  }
  UT_CHECK(s.hash() != h0);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_mark();
  test_nothing_to_change();
  test_refused();
  test_transforms();
  test_eps_scale();
  test_dirty();
  test_crossing_boxes();
  test_l_and_room();
  return ut_test_end();
}
