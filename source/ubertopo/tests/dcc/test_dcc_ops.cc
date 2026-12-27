/* ubertopo.complex.extrude, cutHole, box and prism (forgedcc's script geometry
 * plan, stage 6), and addFace: each edit one undo step that gives the content hash back; a
 * re-run, and a redo under a parent whose own redo does nothing, give the same
 * keys; extruding a face twice; one explicit seed on two touching faces refused
 * as DuplicateId naming the input face; expectVersion; refusals named by key. */

#include "dcc_rig.h"

#include "command_checks.h"

#include "ubertopo/dcc/complex_make.h"
#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/topo/io.h"

#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using d3 = litestl::math::double3;
using SC = cd::StatusCode;

constexpr double kU = 1.0 / 256; /* the rig's box is [0, 4]^3 in these units */

template <class T> cd::PropValue bytes_of(const std::vector<T> &v)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(T)));
}

std::vector<PersistentId> ids_from(const cd::PropValue &v)
{
  const std::span<const uint8_t> b = v.asBytes();
  std::vector<PersistentId> out;
  for (size_t i = 0; i + 16 <= b.size(); i += 16) {
    PersistentId id;
    id.hi = dcc::elements_detail::get_u64_be(b.data() + i);
    id.lo = dcc::elements_detail::get_u64_be(b.data() + i + 8);
    out.push_back(id);
  }
  return out;
}

cd::PropValue keys_of(const std::vector<PersistentId> &ids)
{
  litestl::util::Vector<cd::PropValue> items;
  for (const PersistentId &id : ids) {
    items.append(cd::PropValue::ofString(dcc::id_key(id)));
  }
  return cd::PropValue::ofList(std::move(items));
}

bool has(const cd::Status &s, SC code, const std::string &text)
{
  const bool ok = s.code() == code && std::string(s.message()).find(text) != std::string::npos;
  if (!ok) {
    fprintf(stderr, "  -> wanted %d with \"%s\", got %d: %s\n", int(code), text.c_str(), int(s.code()), s.message());
  }
  return ok;
}

struct Ops {
  Rig r;
  const cd::CommandDef *extrude = nullptr, *hole = nullptr, *add = nullptr;

  Ops()
  {
    extrude = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexExtrudeCommand);
    hole = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexCutHoleCommand);
    add = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexAddFaceCommand);
    UT_CHECK(extrude != nullptr && hole != nullptr && add != nullptr);
  }
  const Complex<C> &k()
  {
    return r.data(r.a).complex();
  }
  /* the face whose corners all have coordinate @p axis at @p at grid units */
  PersistentId face_on(int axis, int at)
  {
    PersistentId out = ident::kNoId;
    k().faces.for_each_live([&](uint32_t f) {
      bool all = true;
      k().for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
        k().for_each_coedge(l, [&](topo::CoedgeRef c) { all = all && k().pos(k().start_vert(c))[axis] == at * kU; });
      });
      if (all) {
        out = k().face_id(FaceRef(f));
      }
    });
    return out;
  }
  cd::PropertyBag ex_inputs(const std::vector<PersistentId> &faces, d3 offset, const char *seed = nullptr)
  {
    cd::PropertyBag in = extrude->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    UT_CHECK(in.set("keys", keys_of(faces)).ok());
    if (!in.set("offset", cd::PropValue::ofVec3(offset[0], offset[1], offset[2])).ok()) {
    UT_CHECK(!std::isfinite(offset[0] + offset[1] + offset[2])); /* coredcc refuses a value that isn't finite */
  }
    if (seed) {
      UT_CHECK(in.set("seed", cd::PropValue::ofString(seed)).ok());
    }
    return in;
  }
  cd::PropertyBag hole_inputs(PersistentId face, const std::vector<double> &poly)
  {
    cd::PropertyBag in = hole->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    UT_CHECK(in.set("key", cd::PropValue::ofString(dcc::id_key(face))).ok());
    UT_CHECK(in.set("polygon", bytes_of(poly)).ok());
    return in;
  }
  cd::PropertyBag add_inputs(const std::vector<PersistentId> &verts, const std::vector<int> &sizes = {})
  {
    cd::PropertyBag in = add->newInputs();
    UT_CHECK(in.set("block", block_ptr(r.lib, r.a)).ok());
    UT_CHECK(in.set("keys", keys_of(verts)).ok());
    if (!sizes.empty()) {
      litestl::util::Vector<cd::PropValue> items;
      for (const int n : sizes) {
        items.append(cd::PropValue::ofInt(n));
      }
      UT_CHECK(in.set("loopSizes", cd::PropValue::ofList(std::move(items))).ok());
    }
    return in;
  }
  /* the corners of a face, its loops one after another */
  std::vector<PersistentId> corners(PersistentId face)
  {
    std::vector<PersistentId> out;
    k().faces.for_each_live([&](uint32_t f) {
      if (k().face_id(FaceRef(f)) == face) {
        k().for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
          k().for_each_coedge(l, [&](topo::CoedgeRef c) { out.push_back(k().vert_id(k().start_vert(c))); });
        });
      }
    });
    return out;
  }
  cd::Result<cd::PropertyBag> run(const cd::CommandDef &def, cd::PropertyBag in)
  {
    cd::Result<cd::PropertyBag> out = r.ex.run(r.ctx, def, std::move(in));
    return out;
  }
  bool valid()
  {
    const topo::ValidationReport v = validate(k(), ValidateLevel::Global);
    return v.ok() && !k().regions_dirty;
  }
};

/* a rectangle in the plane y = 0, from (x0, z0) to (x1, z1), in grid units */
std::vector<double> front_rect(double x0, double z0, double x1, double z1)
{
  return {x0 * kU, 0, z0 * kU, x1 * kU, 0, z0 * kU, x1 * kU, 0, z1 * kU, x0 * kU, 0, z1 * kU};
}

/* ---- extrude the top: one undo step; a re-run gives the same keys ---- */
void test_extrude()
{
  Ops p;
  const PersistentId h0 = content_hash(p.k());
  const PersistentId top = p.face_on(2, 4);
  const int steps0 = p.r.history.size();
  cd::Result<cd::PropertyBag> out = p.run(*p.extrude, p.ex_inputs({top}, {0, 0, 2 * kU}));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  UT_CHECK(p.r.history.size() == steps0 + 1);
  const std::vector<PersistentId> verts = ids_from(*out->get("vertIds")), sides = ids_from(*out->get("sideIds"));
  UT_CHECK(verts.size() == 4 && sides.size() == 4 && ids_from(*out->get("vertSourceIds")).size() == 4 &&
           ids_from(*out->get("sideEdgeIds")).size() == 4);
  UT_CHECK(uint64_t(out->get("version")->asInt()) == p.k().version());
  const auto found = [&](topo::Grp g, const std::vector<PersistentId> &ids) {
    bool all = true;
    for (const PersistentId &id : ids) {
      all = all && p.r.data(p.r.a).editor().find_id(g, id).count == 1;
    }
    return all;
  };
  UT_CHECK(found(topo::Grp::Verts, verts) && found(topo::Grp::Faces, sides));
  UT_CHECK(found(topo::Grp::Verts, ids_from(*out->get("vertSourceIds"))) &&
           found(topo::Grp::Edges, ids_from(*out->get("sideEdgeIds"))));
  UT_CHECK(p.valid() && p.face_on(2, 6) == top);
  UT_CHECK(p.k().verts.live_count() == 12 && p.k().faces.live_count() == 10);
  const PersistentId h1 = content_hash(p.k());

  UT_CHECK(p.r.undo().ok() && content_hash(p.k()) == h0);
  UT_CHECK(p.r.redo().ok() && content_hash(p.k()) == h1);
  UT_CHECK(p.r.undo().ok() && content_hash(p.k()) == h0);
  /* a re-run: the ids come from the inputs, so the same keys and the same complex */
  cd::Result<cd::PropertyBag> again = p.run(*p.extrude, p.ex_inputs({top}, {0, 0, 2 * kU}));
  UT_CHECK(again.ok() && ids_from(*again->get("vertIds")) == verts && ids_from(*again->get("sideIds")) == sides);
  UT_CHECK(content_hash(p.k()) == h1);
  p.r.check();
}

/* A parent that runs extrude as its sub-command and whose own redo does nothing
 * (as make does), so a redo is the sub-command's own. */
struct ExtrudeInside {
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    const cd::CommandDef *ex = ctx.runtime().ext<cd::CommandRegistry>().find(dcc::kComplexExtrudeCommand);
    cd::PropertyBag sub = ex->newInputs();
    for (const char *name : {"block", "keys", "offset"}) {
      CDCC_TRY(sub.set(name, *ctx.inputs()->get(name)));
    }
    cd::Result<cd::PropertyBag> out = ctx.executor()->runSub(ctx, *ex, std::move(sub));
    CDCC_TRY(out.status());
    return ctx.outputs()->set("vertIds", *out->get("vertIds"));
  }
  void undo(cd::Context &)
  {
  }
  cd::Status redo(cd::Context &)
  {
    return cd::Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }
  static cd::lbt::Struct<ExtrudeInside> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<ExtrudeInside>("ut::ExtrudeInside", sizeof(ExtrudeInside));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

void test_parent()
{
  Ops p;
  cd::CommandDef def("ut.extrudeInside");
  def.input(cd::PropertyDef::pointerProp("block", cd::StructId()))
      .input(cd::PropertyDef::listProp("keys", cd::PropertyDef::stringProp("item")))
      .input(cd::PropertyDef::vecProp("offset", 3))
      .output(cd::PropertyDef::bytesProp("vertIds"));
  cd::Result<const cd::CommandDef *> added = cd::addNativeCommand<ExtrudeInside>(p.r.rt, std::move(def));
  UT_CHECK(added.ok());
  if (!added.ok()) {
    fprintf(stderr, "  ut.extrudeInside: %s\n", added.status().message());
    return;
  }
  const PersistentId h0 = content_hash(p.k());
  cd::PropertyBag in = (*added)->newInputs();
  UT_CHECK(in.set("block", block_ptr(p.r.lib, p.r.a)).ok());
  UT_CHECK(in.set("keys", keys_of({p.face_on(0, 4)})).ok());
  UT_CHECK(in.set("offset", cd::PropValue::ofVec3(3 * kU, 0, 0)).ok());
  cd::Result<cd::PropertyBag> out = p.r.ex.run(p.r.ctx, **added, std::move(in));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  const std::vector<PersistentId> verts = ids_from(*out->get("vertIds"));
  const PersistentId h1 = content_hash(p.k());
  UT_CHECK(p.r.undo().ok() && content_hash(p.k()) == h0);
  UT_CHECK(p.r.redo().ok() && content_hash(p.k()) == h1);
  for (const PersistentId &v : verts) {
    UT_CHECK(p.r.data(p.r.a).editor().find_id(topo::Grp::Verts, v).count == 1);
  }
  UT_CHECK(p.valid());
  p.r.check();
}

/* ---- the same face twice: the second run's ids come from the first's copies ---- */
void test_twice_and_seeds()
{
  {
    Ops p;
    const PersistentId top = p.face_on(2, 4);
    UT_CHECK(p.run(*p.extrude, p.ex_inputs({top}, {0, 0, kU})).ok());
    cd::Result<cd::PropertyBag> second = p.run(*p.extrude, p.ex_inputs({top}, {0, 0, kU}));
    UT_CHECK(second.ok());
    UT_CHECK(p.valid() && p.face_on(2, 6) == top && p.k().faces.live_count() == 14);
    p.r.check();
  }
  {
    /* one seed on two faces that touch, one after the other: their shared corners collide */
    Ops p;
    const PersistentId top = p.face_on(2, 4), side = p.face_on(0, 4);
    UT_CHECK(p.run(*p.extrude, p.ex_inputs({top}, {0, 0, kU}, "s")).ok());
    const PersistentId h = content_hash(p.k());
    const int steps = p.r.history.size();
    UT_CHECK(has(p.run(*p.extrude, p.ex_inputs({side}, {kU, 0, 0}, "s")).status(), SC::FailedPrecondition,
                 "ubertopo.complex.extrude: DuplicateId at face " + dcc::id_key(side)));
    UT_CHECK(content_hash(p.k()) == h && p.r.history.size() == steps);
    /* the default seed keeps them apart */
    UT_CHECK(p.run(*p.extrude, p.ex_inputs({side}, {kU, 0, 0})).ok());
    UT_CHECK(p.valid());
    p.r.check();
  }
}

/* ---- expectVersion, on both ---- */
void test_expect_version()
{
  Ops p;
  const int64_t v = int64_t(p.k().version());
  const PersistentId top = p.face_on(2, 4), front = p.face_on(1, 0);
  cd::PropertyBag stale = p.ex_inputs({top}, {0, 0, kU});
  UT_CHECK(stale.set("expectVersion", cd::PropValue::ofInt(v - 1)).ok());
  UT_CHECK(has(p.run(*p.extrude, std::move(stale)).status(), SC::FailedPrecondition, "the complex moved on: version"));
  cd::PropertyBag now = p.ex_inputs({top}, {0, 0, kU});
  UT_CHECK(now.set("expectVersion", cd::PropValue::ofInt(v)).ok());
  cd::Result<cd::PropertyBag> out = p.run(*p.extrude, std::move(now));
  UT_CHECK(out.ok());
  cd::PropertyBag old_hole = p.hole_inputs(front, front_rect(1, 1, 2, 2));
  UT_CHECK(old_hole.set("expectVersion", cd::PropValue::ofInt(v)).ok());
  UT_CHECK(has(p.run(*p.hole, std::move(old_hole)).status(), SC::FailedPrecondition, "the complex moved on"));
  cd::PropertyBag new_hole = p.hole_inputs(front, front_rect(1, 1, 2, 2));
  UT_CHECK(new_hole.set("expectVersion", *out->get("version")).ok());
  UT_CHECK(p.run(*p.hole, std::move(new_hole)).ok());
}

/* ---- holes: two in one face, other ids; undo; a crossing one refused ---- */
void test_holes()
{
  Ops p;
  const PersistentId h0 = content_hash(p.k());
  const PersistentId front = p.face_on(1, 0);
  cd::Result<cd::PropertyBag> a = p.run(*p.hole, p.hole_inputs(front, front_rect(0.5, 0.5, 1.5, 1.5)));
  UT_CHECK(a.ok());
  if (!a.ok()) {
    fprintf(stderr, "  -> %s\n", a.status().message());
    return;
  }
  UT_CHECK(p.valid());
  cd::Result<cd::PropertyBag> b = p.run(*p.hole, p.hole_inputs(front, front_rect(2, 1, 3, 3)));
  UT_CHECK(b.ok());
  const std::vector<PersistentId> av = ids_from(*a->get("vertIds")), bv = ids_from(*b->get("vertIds"));
  UT_CHECK(av.size() == 4 && bv.size() == 4 && av[0] != bv[0]);
  UT_CHECK(uint64_t(b->get("version")->asInt()) == p.k().version());
  UT_CHECK(p.valid());
  const PersistentId h2 = content_hash(p.k());
  const int steps = p.r.history.size();
  const cd::Status crossing = p.run(*p.hole, p.hole_inputs(front, front_rect(3.5, 1, 5, 2))).status();
  UT_CHECK(has(crossing, SC::FailedPrecondition, "ubertopo.complex.cutHole: Invalid (LoopIntersection) at face " + dcc::id_key(front)));
  UT_CHECK(content_hash(p.k()) == h2 && p.r.history.size() == steps);
  UT_CHECK(p.r.undo().ok() && p.r.undo().ok() && content_hash(p.k()) == h0);
  p.r.check();
}

/* ---- a hole that isn't on its face, and a hole in a bent face ---- */
void test_hole_off_the_face()
{
  Ops p;
  const PersistentId h0 = content_hash(p.k());
  const PersistentId front = p.face_on(1, 0);
  std::vector<double> poly = front_rect(1, 1, 2, 2);
  poly[3 * 2 + 1] = -0.25;
  const cd::Status off = p.run(*p.hole, p.hole_inputs(front, poly)).status();
  UT_CHECK(has(off, SC::FailedPrecondition, "ubertopo.complex.cutHole: NonPlanarFace at face " + dcc::id_key(front)));
  UT_CHECK(has(off, SC::FailedPrecondition, "corner 2 of the hole is 0.25 off the face"));
  UT_CHECK(content_hash(p.k()) == h0);
  /* off by rounding only */
  poly[3 * 2 + 1] = -1e-17;
  UT_CHECK(p.run(*p.hole, p.hole_inputs(front, poly)).ok() && p.valid());

  /* a complex that allows bent faces: the front's upper corners pushed apart */
  Ops q;
  dcc::test_access::mutable_complex(q.r.data(q.r.a))->set_allows_projectable(true);
  unowned_writes()[&q.k()]++;
  const PersistentId bent = q.face_on(1, 0);
  topo::VertRef corner;
  q.k().verts.for_each_live([&](uint32_t v) {
    const d3 at = q.k().pos(topo::VertRef(v));
    corner = at[0] == 4 * kU && at[1] == 0 && at[2] == 4 * kU ? topo::VertRef(v) : corner;
  });
  const topo::Editor<C>::Point to[1] = {{4 * kU, -kU, 4 * kU}};
  UT_CHECK(dcc::test_access::mutable_editor(q.r.data(q.r.a))->set_positions({&corner, 1}, to) == EditCode::Ok);
  const cd::Status in_bent = q.run(*q.hole, q.hole_inputs(bent, front_rect(0.5, 0.5, 1, 1))).status();
  UT_CHECK(has(in_bent, SC::FailedPrecondition, "NonPlanarFace at face " + dcc::id_key(bent) + " (the face is bent. Split it with ubertopo.complex.triangulate"));
}

/* ---- addFace: a floor in a box, as one step; a re-run gives the same key; a face with a hole ---- */
void test_add_face()
{
  Ops p;
  UT_CHECK(described(p.r.rt, dcc::kComplexAddFaceCommand));
  const PersistentId top = p.face_on(2, 4);
  const std::vector<PersistentId> lid = p.corners(top);
  UT_CHECK(p.run(*p.extrude, p.ex_inputs({top}, {0, 0, 2 * kU})).ok());
  const PersistentId h0 = content_hash(p.k());
  const int steps = p.r.history.size();
  cd::Result<cd::PropertyBag> out = p.run(*p.add, p.add_inputs(lid));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  -> %s\n", out.status().message());
    return;
  }
  const std::string key = out->get("faceKey")->asString().c_str();
  UT_CHECK(key == dcc::id_key(p.face_on(2, 4)) && uint64_t(out->get("version")->asInt()) == p.k().version());
  UT_CHECK(p.valid() && p.k().regions.live_count() == 3 && p.r.history.size() == steps + 1);
  const PersistentId h1 = content_hash(p.k());
  UT_CHECK(p.r.undo().ok() && content_hash(p.k()) == h0);
  UT_CHECK(p.r.redo().ok() && content_hash(p.k()) == h1);
  UT_CHECK(p.r.undo().ok());
  out = p.run(*p.add, p.add_inputs(lid));
  UT_CHECK(out.ok() && out->get("faceKey")->asString().c_str() == key && content_hash(p.k()) == h1);

  /* refusals, with the element and what to do */
  const auto add = [&](const std::vector<PersistentId> &v, const std::vector<int> &sizes = {}) {
    return p.run(*p.add, p.add_inputs(v, sizes)).status();
  };
  UT_CHECK(has(add(lid), SC::FailedPrecondition, "ubertopo.complex.addFace: RadialTie at face " + key + " (this face lies there already"));
  std::vector<PersistentId> bent = lid;
  bent[3] = p.corners(p.face_on(2, 0))[0];
  UT_CHECK(has(add(bent), SC::FailedPrecondition, "NonPlanarFace at vertex "));
  UT_CHECK(has(add(bent), SC::FailedPrecondition, "several faces"));
  UT_CHECK(has(add({lid[0], lid[1]}), SC::InvalidArgument, "3 corners or more"));
  UT_CHECK(has(add({lid[0], lid[1], lid[0]}), SC::InvalidArgument, "is given twice"));
  for (const std::vector<int> &sizes : {std::vector<int>{3}, {2, 2}, {-4, 8}, {4, 4}}) {
    UT_CHECK(has(add(lid, sizes), SC::InvalidArgument, "add up to the 4 corners given"));
  }
  UT_CHECK(content_hash(p.k()) == h1);
  /* across the floor and the walls: the refusal names one of them, as the new face is gone */
  std::vector<PersistentId> slant = p.corners(p.face_on(2, 0));
  const std::vector<PersistentId> roof = p.corners(p.face_on(2, 6));
  const auto at = [&](const std::vector<PersistentId> &from, double x) {
    std::vector<PersistentId> two;
    for (const PersistentId &id : from) {
      if (p.k().pos(topo::VertRef(p.r.data(p.r.a).editor().find_id(topo::Grp::Verts, id).row))[0] == x) {
        two.push_back(id);
      }
    }
    return two;
  };
  const std::vector<PersistentId> low = at(slant, 0), high = at(roof, 4 * kU);
  UT_CHECK(low.size() == 2 && high.size() == 2);
  const auto y = [&](PersistentId id) { return p.k().pos(topo::VertRef(p.r.data(p.r.a).editor().find_id(topo::Grp::Verts, id).row))[1]; };
  const bool alike = (y(low[0]) < y(low[1])) == (y(high[0]) < y(high[1]));
  const cd::Status across = add({low[0], low[1], high[alike ? 1 : 0], high[alike ? 0 : 1]});
  UT_CHECK(has(across, SC::FailedPrecondition, "Invalid (FaceIntersection) at face "));
  bool stays = false;
  p.k().faces.for_each_live([&](uint32_t f) {
    stays = stays || strstr(across.message(), dcc::id_key(p.k().face_id(FaceRef(f))).c_str());
  });
  UT_CHECK(stays);
  UT_CHECK(content_hash(p.k()) == h1);
  /* only the new face is at fault, and it is gone too: a corner is named, and what the code means */
  UT_CHECK(p.r.undo().ok());
  const auto corner = [&](double xy, double z) {
    PersistentId id;
    p.k().verts.for_each_live([&](uint32_t v) {
      const auto pos = p.k().pos(topo::VertRef(v));
      id = pos[0] == xy * kU && pos[1] == xy * kU && pos[2] == z * kU ? p.k().vert_id(topo::VertRef(v)) : id;
    });
    return id;
  };
  const cd::Status crossed = add({corner(0, 0), corner(4, 6), corner(4, 4), corner(0, 4)});
  UT_CHECK(has(crossed, SC::FailedPrecondition, "Invalid at vertex " + dcc::id_key(corner(0, 0)) + " (the face's outline crosses"));
  UT_CHECK(content_hash(p.k()) == h0 && p.r.redo().ok());
  p.r.check();

  /* a face with a window, taken as its keys and sizes say */
  Ops q;
  const PersistentId front = q.face_on(1, 0);
  UT_CHECK(q.run(*q.hole, q.hole_inputs(front, front_rect(1, 1, 2, 2))).ok());
  const std::vector<PersistentId> all = q.corners(front);
  UT_CHECK(all.size() == 8);
  /* the window's four corners are its open loop: a pane */
  out = q.run(*q.add, q.add_inputs({all.begin() + 4, all.end()}, {4}));
  UT_CHECK(out.ok() && q.valid());
  UT_CHECK(has(q.run(*q.add, q.add_inputs(all, {4, 4})).status(), SC::FailedPrecondition,
               "RadialTie at face " + dcc::id_key(front)));
  q.r.check();
}

/* ---- the inputs' refusals, and the wall along its own height ---- */
void test_refusals()
{
  Ops p;
  const PersistentId h0 = content_hash(p.k());
  const int steps0 = p.r.history.size();
  const PersistentId top = p.face_on(2, 4), side = p.face_on(0, 4), front = p.face_on(1, 0);
  const auto ex = [&](const std::vector<PersistentId> &faces, d3 o) { return p.run(*p.extrude, p.ex_inputs(faces, o)).status(); };
  UT_CHECK(has(ex({}, {0, 0, kU}), SC::InvalidArgument, "no faces given"));
  UT_CHECK(has(ex({top}, {0, 0, 0}), SC::InvalidArgument, "offset is zero"));
  UT_CHECK(has(ex({top}, {0, 0, 1e61}), SC::FailedPrecondition, "BadCoordinate at vertex "));
  UT_CHECK(has(ex({top}, {0, 0, std::numeric_limits<double>::quiet_NaN()}), SC::FailedPrecondition, "needs input 'offset'"));
  UT_CHECK(has(ex({top, top}, {0, 0, kU}), SC::InvalidArgument, "is given twice"));
  const PersistentId nobody = ident::derive(ident::tag::TestOnly, std::string_view("nobody"));
  UT_CHECK(has(ex({nobody}, {0, 0, kU}), SC::NotFound, "no face has the key " + dcc::id_key(nobody)));
  /* a wall along its own height: named by an edge of it, before any change */
  const cd::Status wall = ex({side}, {0, 0, kU});
  UT_CHECK(has(wall, SC::FailedPrecondition, "ubertopo.complex.extrude: BadArgument at edge "));
  UT_CHECK(has(wall, SC::FailedPrecondition, "parallel"));

  const auto hl = [&](PersistentId f, const std::vector<double> &poly) { return p.run(*p.hole, p.hole_inputs(f, poly)).status(); };
  std::vector<double> two = front_rect(1, 1, 2, 2);
  two.resize(6);
  UT_CHECK(has(hl(front, two), SC::InvalidArgument, "polygon has 48 bytes"));
  std::vector<double> nan = front_rect(1, 1, 2, 2);
  nan[4] = std::numeric_limits<double>::quiet_NaN();
  UT_CHECK(has(hl(front, nan), SC::InvalidArgument, "corner 1 isn't finite"));
  nan[4] = 1e61;
  UT_CHECK(has(hl(front, nan), SC::InvalidArgument, "corner 1 is too large"));
  UT_CHECK(has(hl(nobody, front_rect(1, 1, 2, 2)), SC::NotFound, "no face has the key"));
  cd::PropertyBag bad = p.hole_inputs(front, front_rect(1, 1, 2, 2));
  UT_CHECK(bad.set("key", cd::PropValue::ofString("3f2a")).ok());
  UT_CHECK(has(p.run(*p.hole, std::move(bad)).status(), SC::InvalidArgument, "key isn't a key"));
  UT_CHECK(content_hash(p.k()) == h0 && p.r.history.size() == steps0);
  p.r.check();
}

/* ---- box and prism: make with an operator's arrays ---- */
void test_shapes()
{
  Rig r;
  UT_CHECK(cd::registerSceneCommands(r.rt).ok() && cd::registerBlockCommands(r.rt).ok());
  cd::Result<cd::BlockHandle> scene = cd::newScene(r.lib, "Scene");
  UT_CHECK(scene.ok());
  r.ctx.setScene(*scene);
  const cd::CommandDef *box = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexBoxCommand);
  const cd::CommandDef *prism = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexPrismCommand);
  UT_CHECK(box && prism);
  if (!box || !prism) {
    return;
  }
  const auto block = [&](const cd::PropertyBag &out, const char *name) {
    return r.lib.find(out.get(name)->asPointer().owner.block);
  };
  cd::PropertyBag bin = box->newInputs();
  UT_CHECK(bin.set("size", cd::PropValue::ofVec3(2, 3, 4)).ok());
  UT_CHECK(bin.set("origin", cd::PropValue::ofVec3(1, 0, 0)).ok());
  cd::Result<cd::PropertyBag> bout = r.ex.run(r.ctx, *box, std::move(bin));
  UT_CHECK(bout.ok());
  if (!bout.ok()) {
    fprintf(stderr, "  box: %s\n", bout.status().message());
    return;
  }
  const Complex<C> &bk = dcc::complex_block<C>(r.lib, block(*bout, "complex"))->complex();
  UT_CHECK(bk.verts.live_count() == 8 && bk.faces.live_count() == 6 && bk.frame.origin[0] == 1);
  UT_CHECK(std::string(r.lib.get(block(*bout, "complex"))->name().c_str()) == "Box");
  UT_CHECK(block(*bout, "object") && ids_from(*bout->get("vertIds")).size() == 8);
  UT_CHECK(validate(bk, ValidateLevel::Global).ok());

  cd::PropertyBag pin = prism->newInputs();
  UT_CHECK(pin.set("sides", cd::PropValue::ofInt(12)).ok());
  cd::Result<cd::PropertyBag> pout = r.ex.run(r.ctx, *prism, std::move(pin));
  UT_CHECK(pout.ok());
  if (pout.ok()) {
    const Complex<C> &pk = dcc::complex_block<C>(r.lib, block(*pout, "complex"))->complex();
    UT_CHECK(pk.verts.live_count() == 24 && pk.faces.live_count() == 14 && validate(pk, ValidateLevel::Global).ok());
  }
  /* box and prism are one undo step each */
  UT_CHECK(r.undo().ok() && r.undo().ok() && !r.history.canUndo());
  UT_CHECK(r.redo().ok() && r.redo().ok());

  const auto refused = [&](const cd::CommandDef &def, const char *name, cd::PropValue v, const char *text) {
    cd::PropertyBag in = def.newInputs();
    UT_CHECK(in.set(name, std::move(v)).ok());
    return has(r.ex.run(r.ctx, def, std::move(in)).status(), SC::InvalidArgument, text);
  };
  UT_CHECK(refused(*box, "size", cd::PropValue::ofVec3(1, 0, 1), "ubertopo.complex.box: each side of size"));
  UT_CHECK(refused(*box, "size", cd::PropValue::ofVec3(1, std::numeric_limits<double>::infinity(), 1), "each side"));
  UT_CHECK(refused(*prism, "sides", cd::PropValue::ofInt(2), "ubertopo.complex.prism: sides is 2; it is 3 to"));
  UT_CHECK(refused(*prism, "radius", cd::PropValue::ofFloat(-1), "radius and height are finite lengths above 0"));
}

} // namespace

int main()
{
  test_extrude();
  test_parent();
  test_twice_and_seeds();
  test_expect_version();
  test_holes();
  test_hole_off_the_face();
  test_add_face();
  test_refusals();
  test_shapes();
  return ut_test_end();
}
