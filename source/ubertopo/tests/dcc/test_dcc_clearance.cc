/* ubertopo.complex.clearance (plan 2026-12-22-clearance-overlap-thickness,
 * stage 1).
 *
 * Two boxes in two blocks, each shown by an object in a scene; the objects'
 * channels place them. Checks: the distance and witnesses in the world under
 * a translation and a scale, each kind of input (a solid by occupancy, a
 * solid by a face and side, one face, the whole complex), faces written as
 * faceAt writes them, Inside, maxDistance and threshold, no values without a
 * nearest pair, regions that are out of date after setPositions, every refusal,
 * every input and output described, and that nothing changes: content hashes,
 * the history, the journals. */

#include "dcc_rig.h"

#include "command_checks.h"

#include "coredcc/scene/builtins.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include <cmath>
#include <string>

namespace {

using d3 = litestl::math::double3;
using dcc::id_key;
using CS = topo::ClearanceStatus;

constexpr double kU = 1.0 / 256; /* a grid unit */

Complex<C> box(const test::I3 &lo, const test::I3 &hi, bool regions = true, bool solid = true, double tol = 0)
{
  test::GridBuilder<C> g;
  g.box(lo, hi);
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  auto &etol = k.edges.template get<".e.tol">();
  for (uint32_t e = 0; tol > 0 && e < k.edges.capacity(); e++) {
    etol.set(e, tol);
  }
  if (regions) {
    RegionReport rr;
    UT_CHECK(build_regions(k, rr));
    for (uint32_t r = 1; solid && r < k.regions.capacity(); r++) {
      if (k.regions.live(r)) {
        UT_CHECK(topo::set_occupancy(k, RegionRef(r), topo::Occupancy::Solid));
      }
    }
  }
  return k;
}

struct Site {
  Rig r;
  cd::BlockHandle scene;
  cd::BlockHandle h[2], ob[2];
  const cd::CommandDef *def = nullptr;

  Site(Complex<C> a, Complex<C> b)
  {
    UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    r.ctx.setScene(scene);
    Complex<C> ks[2] = {std::move(a), std::move(b)};
    for (int i = 0; i < 2; i++) {
      cd::Result<cd::BlockHandle> bh = dcc::create_complex_block<C>(r.lib, i ? "B" : "A", std::move(ks[i]));
      UT_CHECK(bh.ok());
      h[i] = *bh;
      cd::Result<cd::BlockHandle> o = cd::newObject(r.lib, i ? "ObB" : "ObA", cd::kTrsTransform);
      UT_CHECK(o.ok());
      ob[i] = *o;
      UT_CHECK(r.lib.writeRef(obj(i).data.cell(), r.lib.get(h[i])->id()).ok());
      UT_CHECK(cd::Scene::of(r.lib, scene)->add(r.lib, scene, ob[i]).ok());
    }
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexClearanceCommand);
    UT_CHECK(def != nullptr);
  }
  cd::Object &obj(int i)
  {
    r.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(r.lib.get(ob[i])->id()));
    return *static_cast<cd::Object *>(r.lib.get(ob[i])->clientData());
  }
  void place(int i, const d3 &loc, double scale = 1)
  {
    for (int c = 0; c < 3; c++) {
      obj(i).channels.set(cd::trs::kLocation + c, loc[c]);
      obj(i).channels.set(cd::trs::kScale + c, scale);
    }
  }
  const Complex<C> &k(int i)
  {
    return r.data(h[i]).complex();
  }
  /* a face of block i by its row, as faceAt writes it */
  cd::StableRef face(int i, uint32_t row)
  {
    cd::StableRef s;
    s.owner = cd::OwnerKey::ofBlock(r.lib.get(h[i])->id());
    s.key.append(cd::KeySegment::member("faces"));
    s.key.append(cd::KeySegment::stringKey(id_key(k(i).face_id(FaceRef(row)))));
    s.type = cd::StructId::of(dcc::kFaceStruct);
    return s;
  }
  /* the row of a +x face of block i: its plane is the box's largest x */
  uint32_t plus_x(int i)
  {
    TessCache<C> t;
    t.build(k(i));
    uint32_t best = 0;
    double bx = -INFINITY;
    for (uint32_t f = 0; f < k(i).faces.capacity(); f++) {
      if (!k(i).faces.live(f)) {
        continue;
      }
      const TessFace<C> e = t.face(f);
      if (e.box_min[0] == e.box_max[0] && e.box_min[0] > bx) {
        bx = e.box_min[0];
        best = f;
      }
    }
    return best;
  }
  struct In {
    const cd::StableRef *face[2] = {nullptr, nullptr};
    int side[2] = {0, 0};
    bool solid[2] = {true, true};
    double max_distance = -1, threshold = -1;
  };
  cd::PropertyBag inputs(const In &in)
  {
    cd::PropertyBag b = def->newInputs();
    for (int i = 0; i < 2; i++) {
      const std::string x = i ? "B" : "A";
      UT_CHECK(b.set("object" + x, cd::detail::pointerTo(r.lib, ob[i])).ok());
      if (in.face[i]) {
        UT_CHECK(b.set("face" + x, cd::PropValue::ofPointer(*in.face[i])).ok());
      }
      UT_CHECK(b.set("side" + x, cd::PropValue::ofEnum(in.side[i])).ok());
      UT_CHECK(b.set("solid" + x, cd::PropValue::ofBool(in.solid[i])).ok());
    }
    UT_CHECK(b.set("maxDistance", cd::PropValue::ofFloat(in.max_distance)).ok());
    UT_CHECK(b.set("threshold", cd::PropValue::ofFloat(in.threshold)).ok());
    return b;
  }
  struct Out {
    cd::Status status;
    CS st = CS::Refused;
    double d = NAN, lo = 0, hi = 0; /* d and the points NaN: not given */
    d3 pa = d3(NAN, NAN, NAN), pb = d3(NAN, NAN, NAN);
    const cd::StableRef *fa = nullptr, *fb = nullptr;
    bool gap_known = false;
    cd::PropertyBag bag;
  };
  Out run(cd::PropertyBag in)
  {
    Out o;
    const ident::PersistentId before[2] = {content_hash(k(0)), content_hash(k(1))};
    const int size = r.history.size();
    const uint32_t undo[2] = {r.journal(h[0]).undo_count(), r.journal(h[1]).undo_count()};
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, *def, std::move(in));
    o.status = out.status();
    /* read-only: nothing changed, nothing remembered */
    for (int i = 0; i < 2; i++) {
      UT_CHECK(content_hash(k(i)) == before[i] && r.journal(h[i]).undo_count() == undo[i]);
    }
    UT_CHECK(r.history.size() == size);
    if (out.ok()) {
      o.bag = std::move(*out);
      o.st = CS(o.bag.get("status")->asEnum());
      o.lo = o.bag.get("distanceLow")->asFloat();
      o.hi = o.bag.get("distanceHigh")->asFloat();
      const bool pair = given(o.bag, "distance");
      for (const char *x : {"pointA", "pointB", "faceA", "faceB"}) {
        UT_CHECK(given(o.bag, x) == pair);
      }
      if (pair) {
        const cd::PropValue *pa = o.bag.get("pointA"), *pb = o.bag.get("pointB");
        o.d = o.bag.get("distance")->asFloat();
        o.pa = d3(pa->component(0), pa->component(1), pa->component(2));
        o.pb = d3(pb->component(0), pb->component(1), pb->component(2));
      }
      const cd::PropValue *fa = o.bag.get("faceA"), *fb = o.bag.get("faceB");
      o.fa = fa && !fa->isUndefined() ? fa->tryPointer() : nullptr;
      o.fb = fb && !fb->isUndefined() ? fb->tryPointer() : nullptr;
      o.gap_known = o.bag.get("gapKnown")->asBool();
    }
    return o;
  }
  Out run(const In &in)
  {
    return run(inputs(in));
  }
};

bool near(double a, double b)
{
  return std::fabs(a - b) <= 1e-12;
}

/* the face a reference names, as a row of block i */
uint32_t row_of(Site &s, int i, const cd::StableRef *ref)
{
  if (!ref || ref->key.size() != 2 || ref->owner != cd::OwnerKey::ofBlock(s.r.lib.get(s.h[i])->id())) {
    return NONE;
  }
  ident::PersistentId id;
  if (!dcc::parse_id_key(std::string_view(ref->key[1].text.c_str()), &id)) {
    return NONE;
  }
  const topo::IdLookup l = s.r.data(s.h[i]).editor().find_id(Grp::Faces, id);
  return l.count == 1 ? l.row : NONE;
}

void test_apart()
{
  Site s(box({0, 0, 0}, {4, 4, 4}), box({0, 0, 0}, {4, 4, 4}));
  s.place(1, d3(7 * kU, 0, 0));
  Site::Out o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 3 * kU) && o.lo <= 3 * kU && 3 * kU <= o.hi);
  UT_CHECK(near(o.pa[0], 4 * kU) && near(o.pb[0], 7 * kU) && o.gap_known);
  UT_CHECK(row_of(s, 0, o.fa) != NONE && row_of(s, 1, o.fb) != NONE);
  /* scaled by 2 and moved: B is [10, 18] in x */
  s.place(1, d3(10 * kU, 0, 0), 2);
  o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 6 * kU) && near(o.pb[0], 10 * kU));
  s.place(1, d3(7 * kU, 0, 0));
  /* a solid by a face and side: the region behind A's +x face */
  const cd::StableRef fa = s.face(0, s.plus_x(0));
  Site::In in;
  in.face[0] = &fa;
  in.side[0] = 1;
  o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 3 * kU));
  /* one face, not a solid; and the whole complex */
  in.solid[0] = false;
  in.side[0] = 0;
  o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 3 * kU) && row_of(s, 0, o.fa) == s.plus_x(0));
  in = Site::In();
  in.solid[0] = in.solid[1] = false;
  o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 3 * kU));
  /* options */
  in = Site::In();
  in.max_distance = 2 * kU;
  o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::Beyond && (!o.fa || o.fa->isNull()));
  in = Site::In();
  in.threshold = 4 * kU;
  UT_CHECK(s.run(in).st == CS::Under);
  in.threshold = 2 * kU;
  o = s.run(in);
  UT_CHECK(o.st == CS::NotUnder);
  /* touching */
  s.place(1, d3(4 * kU, 0, 0));
  o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Meeting && o.lo == 0);
}

/* The search stops without a nearest pair: only distanceLow is known. */
void test_no_pair()
{
  Site s(box({0, 0, 0}, {4, 4, 4}), box({0, 0, 0}, {4, 4, 4}));
  s.place(1, d3(50 * kU, 0, 0));
  Site::In in;
  in.max_distance = 5 * kU;
  Site::Out o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::Beyond && std::isnan(o.d) && !o.fa && !o.fb && o.hi == INFINITY);
  UT_CHECK(o.lo >= 5 * kU && o.lo <= 46 * kU);
  in = Site::In();
  in.threshold = 5 * kU;
  o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::NotUnder && std::isnan(o.d) && o.lo >= 5 * kU && o.lo <= 46 * kU);
}

/* After setPositions the regions are out of date: a solid answers as on a
 * complex built that way. */
void test_moved()
{
  const auto wider = [](d3 p) { return p[0] > 0 ? d3(6 * kU, p[1], p[2]) : p; };
  Site s(box({0, 0, 0}, {4, 4, 4}), box({0, 0, 0}, {4, 4, 4}));
  s.place(1, d3(9 * kU, 0, 0));
  move_vertices(s.r, s.h[0], wider);
  Site::Out o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 3 * kU) && row_of(s, 0, o.fa) == s.plus_x(0));
  /* named by a face and side */
  const cd::StableRef fa = s.face(0, s.plus_x(0));
  Site::In in;
  in.face[0] = &fa;
  in.side[0] = 1;
  o = s.run(in);
  UT_CHECK(o.status.ok() && near(o.d, 3 * kU));
  in.side[0] = 0;
  UT_CHECK(!s.run(in).status.ok());
  /* both out of date; and one inside the other, which needs the solid */
  move_vertices(s.r, s.h[1], wider);
  o = s.run(Site::In());
  UT_CHECK(o.status.ok() && near(o.d, 3 * kU));
  s.place(1, d3(1 * kU, 1 * kU, 1 * kU), 0.25);
  o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Inside);
  UT_CHECK(s.k(0).regions_dirty && s.k(1).regions_dirty);
  /* the same object twice, placed inexactly: its solid and one of its faces
   * share that face, so the distance is exactly 0 */
  s.place(0, d3(0.1, 0.2, 0.3), 0.7);
  in = Site::In();
  in.face[1] = &fa;
  in.solid[1] = false;
  cd::PropertyBag b = s.inputs(in);
  UT_CHECK(b.set("objectB", cd::detail::pointerTo(s.r.lib, s.ob[0])).ok());
  const cd::Result<cd::PropertyBag> same = s.r.ex.run(s.r.ctx, *s.def, std::move(b));
  UT_CHECK(same.ok() && CS(same->get("status")->asEnum()) == CS::Meeting && same->get("distance")->asFloat() == 0 &&
           same->get("distanceHigh")->asFloat() == 0);
}

void test_inside()
{
  Site s(box({0, 0, 0}, {16, 16, 16}), box({0, 0, 0}, {4, 4, 4}));
  s.place(1, d3(6 * kU, 6 * kU, 6 * kU));
  Site::Out o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Inside && near(o.d, 6 * kU));
  Site::In in;
  in.solid[0] = false; /* the big box as a surface */
  o = s.run(in);
  UT_CHECK(o.status.ok() && o.st == CS::Apart && near(o.d, 6 * kU));
}

/* A's edges carry a gap of 0.1; its object scales it by 10: the gap is 1 in
 * the world, so a box 0.5 away isn't apart */
void test_scaled_gaps()
{
  /* B has more triangles, so A is the one placed into the other's frame */
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.box({4, 0, 0}, {8, 4, 4});
  Complex<C> two;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(two, br) && build_regions(two, rr));
  for (uint32_t r = 1; r < two.regions.capacity(); r++) {
    if (two.regions.live(r)) {
      UT_CHECK(topo::set_occupancy(two, RegionRef(r), topo::Occupancy::Solid));
    }
  }
  Site s(box({0, 0, 0}, {4, 4, 4}, true, true, 0.1 * kU), std::move(two));
  s.place(0, d3(0, 0, 0), 10);
  s.place(1, d3(43 * kU, 0, 0)); /* A is [0, 40] */
  Site::Out o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Apart && o.lo <= 2 * kU && o.hi >= 4 * kU && o.gap_known);
  s.place(1, d3(40.5 * kU, 0, 0));
  o = s.run(Site::In());
  UT_CHECK(o.status.ok() && o.st == CS::Contact && o.lo == 0);
}

bool refused(const Site::Out &o, const char *what)
{
  const bool ok = !o.status.ok() && std::string(o.status.message()).find(what) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  wanted \"%s\", got \"%s\"\n", what, o.status.ok() ? "ok" : o.status.message());
  }
  return ok;
}

void test_refusals()
{
  {
    Site s(box({0, 0, 0}, {4, 4, 4}), box({0, 0, 0}, {4, 4, 4}, false));
    s.place(1, d3(7 * kU, 0, 0));
    /* B's regions were never built, so nothing is stated */
    UT_CHECK(refused(s.run(Site::In()), "objectB: no region of its complex is stated Solid"));
    UT_CHECK(s.k(1).regions_dirty);
    Site::In in;
    in.solid[1] = false; /* a surface needs no regions */
    UT_CHECK(s.run(in).status.ok());
    /* the outside named as a solid: in front of A's +x face */
    const cd::StableRef fa = s.face(0, s.plus_x(0));
    in.face[0] = &fa;
    in.side[0] = 0;
    UT_CHECK(refused(s.run(in), "the outside"));
    /* a face of the other object's complex */
    const cd::StableRef fb = s.face(1, 0);
    in.face[0] = &fb;
    UT_CHECK(refused(s.run(in), "isn't of objectA's complex"));
    /* a face that is gone */
    cd::StableRef gone = fa;
    gone.key[1] = cd::KeySegment::stringKey(id_key(test::pid(4242)));
    in.face[0] = &gone;
    UT_CHECK(!s.run(in).status.ok());
    /* a matrix that can't be inverted */
    in = Site::In();
    in.solid[1] = false;
    s.obj(0).channels.set(cd::trs::kScale + 1, 0);
    UT_CHECK(refused(s.run(in), "can't be inverted"));
    s.obj(0).channels.set(cd::trs::kScale + 1, 1);
    /* a deleted block */
    UT_CHECK(s.r.run_delete(s.h[1]).ok());
    UT_CHECK(!s.run(in).status.ok());
  }
  {
    /* a face without triangles: a pentagram, which the builder accepts */
    test::GridBuilder<C> g;
    g.face({{{0, 100, 0}, {59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}}});
    Complex<C> star;
    BuildReport br;
    BuildPolicy opt;
    opt.allow_projectable_faces = false;
    UT_CHECK(g.b.build(star, br, opt));
    Site s(box({0, 0, 0}, {4, 4, 4}), std::move(star));
    s.place(1, d3(200 * kU, 0, 0));
    Site::In in;
    in.solid[1] = false;
    UT_CHECK(refused(s.run(in), "has no triangles"));
  }
  {
    /* no region stated Solid */
    Site s(box({0, 0, 0}, {4, 4, 4}, true, false), box({0, 0, 0}, {4, 4, 4}));
    s.place(1, d3(7 * kU, 0, 0));
    UT_CHECK(refused(s.run(Site::In()), "stated Solid"));
  }
}

} // namespace

int main()
{
  test_apart();
  test_no_pair();
  test_moved();
  test_inside();
  test_scaled_gaps();
  test_refusals();
  {
    Rig r;
    UT_CHECK(described(r.rt, dcc::kComplexClearanceCommand));
  }
  return ut_test_end();
}
