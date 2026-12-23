/* ubertopo.complex.thickness and ubertopo.complex.thicknessAt (plan
 * 2026-12-22-clearance-overlap-thickness, stage 2).
 *
 * A plate of 32 x 32 x 4 units in a block, shown by an object in a scene,
 * scaled by 2 and moved. Checks: the minimum, maximum and largest ball in the
 * world; the minimum's face as faceAt writes it; the sample list's fields;
 * thin faces under a target; the faces input; the ray method; a solid named
 * by a face and side; thicknessAt above the plate and beyond its corner;
 * solids without walls, whose outputs without a value are left out; regions
 * that are out of date after setPositions; every refusal; every input and
 * output described; and that nothing changes: content hashes, the history,
 * the journal. */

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

constexpr double kU = 1.0 / 256; /* a grid unit */

/* the complex of @p g; with @p regions, every one of them stated Solid */
Complex<C> built(test::GridBuilder<C> &g, bool regions = true)
{
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  if (regions) {
    RegionReport rr;
    UT_CHECK(build_regions(k, rr));
    for (uint32_t r = 1; r < k.regions.capacity(); r++) {
      if (k.regions.live(r)) {
        UT_CHECK(topo::set_occupancy(k, RegionRef(r), topo::Occupancy::Solid));
      }
    }
  }
  return k;
}

Complex<C> plate(bool regions = true, bool stacked = false)
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {32, 32, 4});
  if (stacked) {
    g.box({0, 0, 4}, {32, 32, 8}); /* a second solid on top: z = 4 is inside */
    /* a sheet inside the lower one, its region on both sides */
    g.face({{{8, 8, 2}, {24, 8, 2}, {24, 24, 2}, {8, 24, 2}}});
  }
  return built(g, regions);
}

Complex<C> box(const test::I3 &lo, const test::I3 &hi)
{
  test::GridBuilder<C> g;
  g.box(lo, hi);
  return built(g);
}

struct Site {
  Rig r;
  cd::BlockHandle scene, h, ob;
  const cd::CommandDef *def = nullptr, *at = nullptr;

  explicit Site(Complex<C> k)
  {
    UT_CHECK(cd::registerSceneTypes(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    r.ctx.setScene(scene);
    cd::Result<cd::BlockHandle> bh = dcc::create_complex_block<C>(r.lib, "P", std::move(k));
    UT_CHECK(bh.ok());
    h = *bh;
    cd::Result<cd::BlockHandle> o = cd::newObject(r.lib, "ObP", cd::kTrsTransform);
    UT_CHECK(o.ok());
    ob = *o;
    UT_CHECK(r.lib.writeRef(obj().data.cell(), r.lib.get(h)->id()).ok());
    UT_CHECK(cd::Scene::of(r.lib, scene)->add(r.lib, scene, ob).ok());
    def = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexThicknessCommand);
    at = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexThicknessAtCommand);
    UT_CHECK(def != nullptr && at != nullptr);
  }
  cd::Object &obj()
  {
    r.rt.ext<cd::ChangeBus>().notify(cd::OwnerKey::ofBlock(r.lib.get(ob)->id()));
    return *static_cast<cd::Object *>(r.lib.get(ob)->clientData());
  }
  void place(const d3 &loc, const d3 &scale)
  {
    for (int c = 0; c < 3; c++) {
      obj().channels.set(cd::trs::kLocation + c, loc[c]);
      obj().channels.set(cd::trs::kScale + c, scale[c]);
    }
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  cd::StableRef face(uint32_t row)
  {
    cd::StableRef s;
    s.owner = cd::OwnerKey::ofBlock(r.lib.get(h)->id());
    s.key.append(cd::KeySegment::member("faces"));
    s.key.append(cd::KeySegment::stringKey(id_key(k().face_id(FaceRef(row)))));
    s.type = cd::StructId::of(dcc::kFaceStruct);
    return s;
  }
  /* the row of the face whose plane is coordinate @p axis = @p v units */
  uint32_t face_at(int axis, double v)
  {
    TessCache<C> t;
    t.build(k());
    for (uint32_t f = 0; f < k().faces.capacity(); f++) {
      if (k().faces.live(f)) {
        const TessFace<C> e = t.face(f);
        if (e.box_min[axis] == e.box_max[axis] && e.box_min[axis] == v * kU) {
          return f;
        }
      }
    }
    return NONE;
  }
  cd::PropertyBag inputs(const cd::CommandDef &d)
  {
    cd::PropertyBag b = d.newInputs();
    UT_CHECK(b.set("object", cd::detail::pointerTo(r.lib, ob)).ok());
    return b;
  }
  cd::Result<cd::PropertyBag> run(const cd::CommandDef &d, cd::PropertyBag in)
  {
    const ident::PersistentId before = content_hash(k());
    const int size = r.history.size();
    const uint32_t undo = r.journal(h).undo_count();
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, d, std::move(in));
    UT_CHECK(content_hash(k()) == before && r.journal(h).undo_count() == undo && r.history.size() == size);
    return out;
  }
};

/* the face a reference names, as a row */
uint32_t row_of(Site &s, const cd::PropValue *v)
{
  const cd::StableRef *ref = v && !v->isUndefined() ? v->tryPointer() : nullptr;
  if (!ref || ref->key.size() != 2 || ref->owner != cd::OwnerKey::ofBlock(s.r.lib.get(s.h)->id())) {
    return NONE;
  }
  ident::PersistentId id;
  if (!dcc::parse_id_key(std::string_view(ref->key[1].text.c_str()), &id)) {
    return NONE;
  }
  const topo::IdLookup l = s.r.data(s.h).editor().find_id(Grp::Faces, id);
  return l.count == 1 ? l.row : NONE;
}

d3 vec(const cd::PropValue *v)
{
  return d3(v->component(0), v->component(1), v->component(2));
}

bool refused(const cd::Result<cd::PropertyBag> &o, const char *what)
{
  const bool ok = !o.ok() && std::string(o.status().message()).find(what) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  wanted \"%s\", got \"%s\"\n", what, o.ok() ? "ok" : o.status().message());
  }
  return ok;
}

void test_thickness()
{
  Site s(plate());
  s.place(d3(1, 2, 3), d3(2, 2, 2));
  const double w = 8 * kU; /* 4 units, scaled by 2 */
  cd::PropertyBag in = s.inputs(*s.def);
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(300)).ok());
  UT_CHECK(in.set("samples", cd::PropValue::ofBool(true)).ok());
  UT_CHECK(in.set("target", cd::PropValue::ofFloat(1.5 * w)).ok());
  cd::Result<cd::PropertyBag> o = s.run(*s.def, std::move(in));
  UT_CHECK(o.ok());
  if (!o.ok()) {
    fprintf(stderr, "  %s\n", o.status().message());
    return;
  }
  const double mn = o->get("min")->asFloat(), mx = o->get("max")->asFloat();
  UT_CHECK(mn <= w && mn >= 0.98 * w && mx <= w && o->get("maxHigh")->asFloat() >= w);
  const double bd = o->get("ballDiameter")->asFloat();
  UT_CHECK(bd <= w && bd >= 0.98 * w);
  /* the ball's centre is inside the placed plate: z in [3, 3 + w] */
  const d3 bc = vec(o->get("ballCentre"));
  UT_CHECK(bc[2] > 3 && bc[2] < 3 + w);
  /* the minimum on a big face, its opposite on the other */
  const uint32_t mf = row_of(s, o->get("minFace"));
  UT_CHECK(mf == s.face_at(2, 0) || mf == s.face_at(2, 4));
  const d3 mp = vec(o->get("minPoint")), mo = vec(o->get("minOpposite"));
  UT_CHECK(std::fabs(std::fabs(mp[2] - mo[2]) - w) < 1e-9);
  /* the sample list */
  const cd::PropValue *list = o->get("sampleList");
  UT_CHECK(list && list->listSize() == size_t(o->get("sampleCount")->asInt()) && list->listSize() > 0);
  bool fields = true;
  int walls = 0;
  list->listEach([&](size_t, const cd::PropValue &v) {
    const std::optional<cd::PropValue> f = v.field("face"), p = v.field("position"), lo = v.field("low"),
                                       hi = v.field("high"), wall = v.field("wall");
    fields = fields && f && p && lo && hi && wall && lo->asFloat() <= hi->asFloat() && s.k().faces.live(uint32_t(f->asInt()));
    walls += wall && wall->asBool();
    return true;
  });
  UT_CHECK(fields && walls > 0);
  UT_CHECK(o->get("unconverged")->asInt() == 0 && o->get("gapKnown")->asBool() && o->get("spacing")->asFloat() > 0);
  /* thin faces: the two big ones, under a target of 1.5 w */
  const cd::PropValue *thin = o->get("thinFaces");
  UT_CHECK(thin && thin->listSize() == 2);
  /* the faces input: the top only */
  in = s.inputs(*s.def);
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(300)).ok());
  UT_CHECK(in.set("samples", cd::PropValue::ofBool(true)).ok());
  const uint32_t top = s.face_at(2, 4);
  litestl::util::Vector<cd::PropValue> fl;
  fl.append(cd::PropValue::ofPointer(s.face(top)));
  UT_CHECK(in.set("faces", cd::PropValue::ofList(std::move(fl))).ok());
  o = s.run(*s.def, std::move(in));
  UT_CHECK(o.ok() && o->get("min")->asFloat() <= w && o->get("min")->asFloat() >= 0.98 * w);
  bool only_top = o.ok();
  if (o.ok()) {
    o->get("sampleList")->listEach([&](size_t, const cd::PropValue &v) {
      only_top = only_top && uint32_t(v.field("face")->asInt()) == top;
      return true;
    });
  }
  UT_CHECK(only_top);
  /* the ray */
  in = s.inputs(*s.def);
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(300)).ok());
  UT_CHECK(in.set("method", cd::PropValue::ofEnum(1)).ok());
  o = s.run(*s.def, std::move(in));
  UT_CHECK(o.ok() && std::fabs(o->get("min")->asFloat() - w) < 1e-9);
  /* a solid named by the top face's back */
  in = s.inputs(*s.def);
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(300)).ok());
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(s.face(top))).ok());
  UT_CHECK(in.set("side", cd::PropValue::ofEnum(1)).ok());
  o = s.run(*s.def, std::move(in));
  UT_CHECK(o.ok() && o->get("min")->asFloat() <= w && o->get("min")->asFloat() >= 0.98 * w);
}

void test_at()
{
  Site s(plate());
  s.place(d3(1, 2, 3), d3(2, 2, 2));
  const double w = 8 * kU;
  cd::PropertyBag in = s.inputs(*s.at);
  UT_CHECK(in.set("point", cd::PropValue::ofVec3(1 + 30 * kU, 2 + 31 * kU, 4)).ok());
  cd::Result<cd::PropertyBag> o = s.run(*s.at, std::move(in));
  UT_CHECK(o.ok());
  if (!o.ok()) {
    fprintf(stderr, "  %s\n", o.status().message());
    return;
  }
  UT_CHECK(o->get("diameterLow")->asFloat() <= w && o->get("diameterHigh")->asFloat() >= w);
  UT_CHECK(o->get("class")->asEnum() == 0 && o->get("converged")->asBool() && !o->get("moved")->asBool());
  const d3 p = vec(o->get("point")), c = vec(o->get("centre")), q = vec(o->get("opposite"));
  UT_CHECK(std::fabs(p[2] - (3 + w)) < 1e-12 && std::fabs(q[2] - 3) < 1e-9 && std::fabs(c[2] - (3 + w / 2)) < 0.01 * w);
  UT_CHECK(row_of(s, o->get("oppositeFace")) == s.face_at(2, 0));
  /* the top face named; a point beyond its corner moves inside */
  in = s.inputs(*s.at);
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(s.face(s.face_at(2, 4)))).ok());
  UT_CHECK(in.set("side", cd::PropValue::ofEnum(1)).ok());
  UT_CHECK(in.set("point", cd::PropValue::ofVec3(0, 0, 0)).ok());
  o = s.run(*s.at, std::move(in));
  UT_CHECK(o.ok() && o->get("moved")->asBool() && o->get("class")->asEnum() == 1);
  UT_CHECK(o.ok() && std::fabs(vec(o->get("point"))[2] - (3 + w)) < 1e-9);
}

/* A thickness run on @p s with @p samples samples, and by rays if @p ray. */
cd::Result<cd::PropertyBag> measure(Site &s, int samples, bool ray = false, double target = -1, bool zero = false)
{
  cd::PropertyBag in = s.inputs(*s.def);
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(samples)).ok());
  UT_CHECK(in.set("method", cd::PropValue::ofEnum(ray)).ok());
  UT_CHECK(in.set("target", cd::PropValue::ofFloat(target)).ok());
  UT_CHECK(in.set("cornersAsZero", cd::PropValue::ofBool(zero)).ok());
  cd::Result<cd::PropertyBag> o = s.run(*s.def, std::move(in));
  UT_CHECK(o.ok());
  if (!o.ok()) {
    fprintf(stderr, "  %s\n", o.status().message());
  }
  return o;
}

/* An output without a value is left out, not -1 or a zero point. Whether these
 * solids have walls depends on targetSamples, so it is fixed. */
void test_no_walls()
{
  Site s(box({0, 0, 0}, {128, 96, 96})); /* 4 x 3 x 3 */
  const double w = 96 * kU;
  cd::Result<cd::PropertyBag> o = measure(s, 2000);
  if (!o.ok()) {
    return;
  }
  for (const char *x : {"min", "minHigh", "minPoint", "minOpposite", "minFace", "max", "maxHigh", "maxPoint"}) {
    UT_CHECK(!given(*o, x));
  }
  UT_CHECK(o->get("wallCount")->asInt() == 0 && o->get("sampleCount")->asInt() > 1000 && given(*o, "ballCentre"));
  UT_CHECK(o->get("ballDiameter")->asFloat() <= w && o->get("ballDiameter")->asFloat() >= 0.96 * w);
  /* corners as zero: a minimum, still no maximum */
  o = measure(s, 2000, false, -1, true);
  UT_CHECK(o.ok() && o->get("min")->asFloat() == 0 && given(*o, "minPoint") && !given(*o, "max"));
  /* by rays: walls everywhere, and no ball */
  o = measure(s, 2000, true);
  UT_CHECK(o.ok() && std::fabs(o->get("min")->asFloat() - w) < 1e-9 && given(*o, "max") && !given(*o, "ballDiameter") &&
           !given(*o, "ballCentre") && o->get("wallCount")->asInt() == o->get("sampleCount")->asInt());
  /* a pin thinner than the target: its four sides by rays, none by the ball */
  Site pin(box({0, 0, 0}, {4, 4, 320}));
  o = measure(pin, 2000, true, 40 * kU);
  UT_CHECK(o.ok() && o->get("thinFaces")->listSize() == 4 && std::fabs(o->get("min")->asFloat() - 4 * kU) < 1e-9);
  o = measure(pin, 2000, false, 40 * kU);
  UT_CHECK(o.ok() && o->get("wallCount")->asInt() == 0 && o->get("thinFaces")->listSize() == 0);
  /* its ball can fall short of 4: the search stops where two sides are equally
   * near, and it starts from the largest sample (3.19 here) */
  UT_CHECK(o.ok() && o->get("ballDiameter")->asFloat() <= 4 * kU && o->get("ballDiameter")->asFloat() >= 0.75 * 4 * kU);
}

/* After setPositions the regions are out of date. Both commands answer as on a
 * complex built that way, and Site::run checks that nothing changed. */
void test_moved()
{
  Site s(plate());
  move_vertices(s.r, s.h, [](d3 p) { return p[2] > 0 ? d3(p[0], p[1], 6 * kU) : p; });
  const double w = 6 * kU;
  cd::Result<cd::PropertyBag> o = measure(s, 300);
  UT_CHECK(o.ok() && o->get("min")->asFloat() <= w && o->get("min")->asFloat() >= 0.98 * w);
  UT_CHECK(o.ok() && row_of(s, o->get("minFace")) != NONE);
  /* a face to sample, checked against the rebuilt solid */
  const uint32_t top = s.face_at(2, 6);
  cd::PropertyBag in = s.inputs(*s.def);
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(300)).ok());
  litestl::util::Vector<cd::PropValue> fl;
  fl.append(cd::PropValue::ofPointer(s.face(top)));
  UT_CHECK(in.set("faces", cd::PropValue::ofList(std::move(fl))).ok());
  UT_CHECK(s.run(*s.def, std::move(in)).ok());
  in = s.inputs(*s.at);
  UT_CHECK(in.set("point", cd::PropValue::ofVec3(16 * kU, 15 * kU, 1)).ok());
  o = s.run(*s.at, std::move(in));
  UT_CHECK(o.ok() && o->get("diameterLow")->asFloat() <= w && o->get("diameterHigh")->asFloat() >= w &&
           row_of(s, o->get("oppositeFace")) == s.face_at(2, 0));
  /* the outside is still refused */
  in = s.inputs(*s.def);
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(s.face(top))).ok());
  UT_CHECK(refused(s.run(*s.def, std::move(in)), "the outside"));
  UT_CHECK(s.k().regions_dirty);

  /* a small solid moved into a big one: what is around it was stated Solid on
   * one side only, so the big one may not be left out in silence */
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {16, 16, 16});
  g.box({20, 4, 4}, {24, 8, 8});
  Site t(built(g));
  move_vertices(t.r, t.h, [](d3 p) { return p[0] > 18 * kU ? d3(p[0] - 14 * kU, p[1], p[2]) : p; });
  UT_CHECK(refused(t.run(*t.def, t.inputs(*t.def)), "no longer known whether a part stated Solid still is"));
  in = t.inputs(*t.def);
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(t.face(t.face_at(2, 16)))).ok());
  UT_CHECK(in.set("side", cd::PropValue::ofEnum(1)).ok());
  UT_CHECK(in.set("targetSamples", cd::PropValue::ofInt(300)).ok());
  o = t.run(*t.def, std::move(in));
  UT_CHECK(o.ok() && o->get("min")->asFloat() <= 4 * kU);
}

void test_refusals()
{
  {
    /* regions never built, so nothing is stated */
    Site s(plate(false));
    UT_CHECK(refused(s.run(*s.def, s.inputs(*s.def)), "no region of its complex is stated Solid"));
    cd::PropertyBag in = s.inputs(*s.at);
    UT_CHECK(in.set("point", cd::PropValue::ofVec3(0, 0, 0)).ok());
    UT_CHECK(refused(s.run(*s.at, std::move(in)), "no region of its complex is stated Solid"));
    UT_CHECK(s.k().regions_dirty);
  }
  {
    /* regions that can't be built: a sheet whose corners lie on the box's walls */
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {16, 16, 16});
    g.face({{{16, 8, 8}, {8, 16, 8}, {8, 8, 16}}});
    Site s(built(g, false));
    UT_CHECK(refused(s.run(*s.def, s.inputs(*s.def)), "out of date and can't be rebuilt (TouchingShell)"));
  }
  Site s(plate());
  /* not a similarity */
  s.place(d3(0, 0, 0), d3(2, 1, 1));
  UT_CHECK(refused(s.run(*s.def, s.inputs(*s.def)), "isn't a similarity"));
  cd::PropertyBag in = s.inputs(*s.at);
  UT_CHECK(in.set("point", cd::PropValue::ofVec3(0, 0, 0)).ok());
  UT_CHECK(refused(s.run(*s.at, std::move(in)), "isn't a similarity"));
  s.place(d3(0, 0, 0), d3(1, 1, 1));
  /* the outside named */
  in = s.inputs(*s.def);
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(s.face(s.face_at(2, 4)))).ok());
  UT_CHECK(in.set("side", cd::PropValue::ofEnum(0)).ok());
  UT_CHECK(refused(s.run(*s.def, std::move(in)), "the outside"));
  /* a face to sample that is gone */
  in = s.inputs(*s.def);
  cd::StableRef gone = s.face(0);
  gone.key[1] = cd::KeySegment::stringKey(id_key(test::pid(4242)));
  litestl::util::Vector<cd::PropValue> fl;
  fl.append(cd::PropValue::ofPointer(gone));
  UT_CHECK(in.set("faces", cd::PropValue::ofList(std::move(fl))).ok());
  UT_CHECK(refused(s.run(*s.def, std::move(in)), "faces[0]: resolve: no item"));
  /* a null item in faces */
  in = s.inputs(*s.def);
  litestl::util::Vector<cd::PropValue> nl;
  nl.append(cd::PropValue::ofPointer(cd::StableRef()));
  UT_CHECK(in.set("faces", cd::PropValue::ofList(std::move(nl))).ok());
  UT_CHECK(refused(s.run(*s.def, std::move(in)), "faces[0]: no face given"));
  /* cornerAngle outside (0, 180] */
  for (const double a : {0.0, -10.0, 200.0}) {
    in = s.inputs(*s.def);
    UT_CHECK(in.set("cornerAngle", cd::PropValue::ofFloat(a)).ok());
    UT_CHECK(refused(s.run(*s.def, std::move(in)), "cornerAngle: it must be over 0"));
  }
  in = s.inputs(*s.def);
  UT_CHECK(!in.set("cornerAngle", cd::PropValue::ofFloat(NAN)).ok()); /* the bag refuses NaN */
  /* a point that isn't finite: the bag refuses it already */
  in = s.inputs(*s.at);
  UT_CHECK(!in.set("point", cd::PropValue::ofVec3(NAN, 0, 0)).ok());
  /* no object */
  UT_CHECK(!s.run(*s.def, s.def->newInputs()).ok());
  /* two solids stacked: their common face at z = 4 is inside the solid */
  Site t(plate(true, true));
  const uint32_t mid = t.face_at(2, 4);
  UT_CHECK(mid != NONE);
  litestl::util::Vector<cd::PropValue> ml;
  ml.append(cd::PropValue::ofPointer(t.face(mid)));
  in = t.inputs(*t.def);
  UT_CHECK(in.set("faces", cd::PropValue::ofList(std::move(ml))).ok());
  UT_CHECK(refused(t.run(*t.def, std::move(in)), "faces[0]: this face isn't on the solid's boundary"));
  const uint32_t sheet = t.face_at(2, 2);
  UT_CHECK(sheet != NONE);
  in = t.inputs(*t.at);
  UT_CHECK(in.set("face", cd::PropValue::ofPointer(t.face(sheet))).ok());
  UT_CHECK(in.set("side", cd::PropValue::ofEnum(0)).ok());
  UT_CHECK(in.set("point", cd::PropValue::ofVec3(0, 0, 0)).ok());
  UT_CHECK(refused(t.run(*t.at, std::move(in)), "the solid is on both sides of it"));
}

} // namespace

int main()
{
  test_thickness();
  test_at();
  test_no_walls();
  test_moved();
  test_refusals();
  {
    Rig r;
    UT_CHECK(described(r.rt, dcc::kComplexThicknessCommand) && described(r.rt, dcc::kComplexThicknessAtCommand));
  }
  return ut_test_end();
}
