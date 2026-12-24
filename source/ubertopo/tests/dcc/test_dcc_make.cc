/* `ubertopo.complex.make` and `create`: a complex from arrays with its object,
 * undo and redo, refusals, warnings, a parent with a no-op redo, duplicates,
 * saving, and newObject's `location` (forgedcc's
 * docs/plans/2026-12-22-script-geometry.md, stage 3). */

#include "dcc_rig.h"

#include "ubertopo/dcc/complex_make.h"
#include "ubertopo/topo/io.h"

#include "coredcc/command/block_commands.h"
#include "coredcc/command/last_used.h"
#include "coredcc/command/library_commands.h"
#include "coredcc/lib/io/load.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace {

using ident::PersistentId;
using Vec = std::vector<double>;
using U32 = std::vector<uint32_t>;

template <class T> cd::PropValue bytes_of(const std::vector<T> &v)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(T)));
}

cd::PropValue ids_bytes(const std::vector<PersistentId> &ids)
{
  std::vector<uint8_t> b(ids.size() * 16);
  for (size_t i = 0; i < ids.size(); i++) {
    dcc::views_detail::put_id(b.data() + 16 * i, ids[i]);
  }
  return bytes_of(b);
}

std::vector<PersistentId> ids_from(const cd::PropValue &v)
{
  std::vector<PersistentId> out;
  const std::span<const uint8_t> b = v.asBytes();
  for (size_t i = 0; i + 16 <= b.size(); i += 16) {
    PersistentId id;
    id.hi = dcc::make_detail::get_u64_be(b.data() + i);
    id.lo = dcc::make_detail::get_u64_be(b.data() + i + 8);
    out.push_back(id);
  }
  return out;
}

/* A box [0,2]^3: corner i at bits x | y << 1 | z << 2, each face counter-clockwise from outside. */
struct Arrays {
  Vec positions;
  U32 loops, sizes, face_loops;
};

Arrays box_arrays()
{
  Arrays a;
  for (int i = 0; i < 8; i++) {
    a.positions.insert(a.positions.end(), {double((i & 1) * 2), double(((i >> 1) & 1) * 2), double(((i >> 2) & 1) * 2)});
  }
  const uint32_t faces[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
  for (const auto &f : faces) {
    a.loops.insert(a.loops.end(), f, f + 4);
    a.sizes.push_back(4);
  }
  return a;
}

struct Doc {
  Rig r;
  cd::BlockHandle scene;
  const cd::CommandDef *make = nullptr, *object = nullptr;
  int base = 0; /* the rig's own complexes, a and b */

  Doc()
  {
    UT_CHECK(cd::registerSceneCommands(r.rt).ok() && cd::registerBlockCommands(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    r.ctx.setScene(scene);
    make = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexMakeCommand);
    object = r.rt.ext<cd::CommandRegistry>().find(dcc::kComplexNewObjectCommand);
    UT_CHECK(make != nullptr && object != nullptr);
    base = complexes();
  }
  cd::PropertyBag inputs(const Arrays &a, const char *name = "Box")
  {
    cd::PropertyBag in = make->newInputs();
    UT_CHECK(in.set("positions", bytes_of(a.positions)).ok());
    UT_CHECK(in.set("loops", bytes_of(a.loops)).ok());
    UT_CHECK(in.set("loopSizes", bytes_of(a.sizes)).ok());
    if (!a.face_loops.empty()) {
      UT_CHECK(in.set("faceLoops", bytes_of(a.face_loops)).ok());
    }
    UT_CHECK(in.set("name", cd::PropValue::ofString(name)).ok());
    return in;
  }
  cd::Result<cd::PropertyBag> run(cd::PropertyBag in)
  {
    return r.ex.run(r.ctx, *make, std::move(in));
  }
  cd::BlockHandle block(const cd::PropertyBag &out, const char *name)
  {
    return r.lib.find(out.get(name)->asPointer().owner.block);
  }
  int complexes()
  {
    int n = 0;
    r.lib.forEach([&](cd::BlockHandle, const cd::Datablock &b) {
      n += b.type() == dcc::complex_type<C>() && b.state() == cd::BlockState::Live;
    });
    return n - base;
  }
  size_t objects()
  {
    return cd::Scene::of(r.lib, scene)->objects(r.lib).size();
  }
  bool live(cd::BlockHandle h)
  {
    const cd::Datablock *b = h ? r.lib.get(h) : nullptr;
    return b && b->state() == cd::BlockState::Live;
  }
  cd::double3 place(cd::BlockHandle ob)
  {
    UT_CHECK(cd::evaluateScene(r.ctx, scene).ok());
    cd::ObjectEval e;
    UT_CHECK(cd::Scene::of(r.lib, scene)->evaluated(ob, e));
    return cd::double3(e.state.world[3][0], e.state.world[3][1], e.state.world[3][2]);
  }
};

std::vector<PersistentId> derived(const char *seed, const char *tag, uint32_t n)
{
  const PersistentId root =
      ident::derive(ident::tag::GeneratorEmit, std::string_view("ubertopo.complex.make"), std::string_view(seed));
  std::vector<PersistentId> out;
  for (uint32_t i = 0; i < n; i++) {
    out.push_back(ident::derive_generator(root, tag, i));
  }
  return out;
}

void test_box()
{
  Doc d;
  cd::PropertyBag in = d.inputs(box_arrays());
  UT_CHECK(in.set("origin", cd::PropValue::ofVec3(10, 20, 30)).ok());
  cd::Result<cd::PropertyBag> out = d.run(std::move(in));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    fprintf(stderr, "  make: %s\n", out.status().message());
    return;
  }
  const cd::BlockHandle h = d.block(*out, "complex");
  const cd::BlockHandle ob = d.block(*out, "object");
  UT_CHECK(d.live(h) && d.live(ob) && d.objects() == 1);
  const cd::Datablock &blk = *d.r.lib.get(h);
  UT_CHECK(blk.hasFlag(cd::BlockFlags::FakeUser) && !blk.hasFlag(cd::BlockFlags::Root));
  UT_CHECK(std::string(blk.name().c_str()) == "Box");
  const Complex<C> &k = dcc::complex_block<C>(d.r.lib, h)->complex();
  UT_CHECK(k.verts.live_count() == 8 && k.edges.live_count() == 12 && k.faces.live_count() == 6);
  UT_CHECK(k.frame.origin[0] == 10 && k.frame.origin[2] == 30 && !k.regions_dirty);
  UT_CHECK(k.faces.group().find_any(dcc::kFaceWeightColumn) != nullptr);
  /* ids in input order, from the name as the seed */
  UT_CHECK(ids_from(*out->get("vertIds")) == derived("Box", "v", 8));
  UT_CHECK(ids_from(*out->get("faceIds")) == derived("Box", "f", 6));
  UT_CHECK(out->get("warnings")->listSize() == 0);
  /* the object sits at the origin */
  const cd::double3 at = d.place(ob);
  UT_CHECK(at[0] == 10 && at[1] == 20 && at[2] == 30);

  /* a seed of its own, and explicit ids */
  cd::PropertyBag in2 = d.inputs(box_arrays(), "Other");
  UT_CHECK(in2.set("seed", cd::PropValue::ofString("Box")).ok());
  std::vector<PersistentId> faces = derived("mine", "face", 6);
  UT_CHECK(in2.set("faceIds", ids_bytes(faces)).ok());
  cd::Result<cd::PropertyBag> out2 = d.run(std::move(in2));
  UT_CHECK(out2.ok() && ids_from(*out2->get("vertIds")) == derived("Box", "v", 8) &&
           ids_from(*out2->get("faceIds")) == faces);
}

void test_undo_redo()
{
  Doc d;
  cd::Result<cd::PropertyBag> out = d.run(d.inputs(box_arrays()));
  UT_CHECK(out.ok());
  const cd::BlockId id = out->get("complex")->asPointer().owner.block;
  const cd::BlockHandle h = d.block(*out, "complex");
  const PersistentId hash = topo::content_hash(dcc::complex_block<C>(d.r.lib, h)->complex());
  UT_CHECK(d.r.undo().ok());
  UT_CHECK(d.complexes() == 0 && d.objects() == 0);
  UT_CHECK(d.r.redo().ok());
  UT_CHECK(d.complexes() == 1 && d.objects() == 1);
  const cd::BlockHandle back = d.r.lib.find(id);
  UT_CHECK(d.live(back) && d.r.lib.get(back)->hasFlag(cd::BlockFlags::FakeUser));
  UT_CHECK(topo::content_hash(dcc::complex_block<C>(d.r.lib, back)->complex()) == hash);
  /* the object shows the complex again */
  const cd::BlockHandle ob = cd::Scene::of(d.r.lib, d.scene)->objects(d.r.lib)[0];
  cd::ObjectEval e;
  UT_CHECK(cd::evaluateScene(d.r.ctx, d.scene).ok() && cd::Scene::of(d.r.lib, d.scene)->evaluated(ob, e));
  UT_CHECK(e.data == back);

  /* undone, then another command: the record's discard frees the block */
  UT_CHECK(d.r.undo().ok());
  UT_CHECK(d.run(d.inputs(box_arrays(), "Next")).ok());
  UT_CHECK(!d.r.lib.find(id));
  UT_CHECK(d.complexes() == 1);
}

void refused(Doc &d, cd::PropertyBag in, const char *says)
{
  const int before = d.complexes();
  const size_t objects = d.objects();
  cd::Result<cd::PropertyBag> out = d.run(std::move(in));
  UT_CHECK(!out.ok() && out.status().code() == cd::StatusCode::InvalidArgument);
  const bool named = !out.ok() && std::string(out.status().message()).find(says) != std::string::npos;
  UT_CHECK(named);
  if (!named) {
    fprintf(stderr, "  expected \"%s\" in: %s\n", says, out.ok() ? "(ran)" : out.status().message());
  }
  UT_CHECK(d.complexes() == before && d.objects() == objects);
}

void test_refusals()
{
  Doc d;
  {
    Arrays a = box_arrays();
    a.loops[9] = 8;
    refused(d, d.inputs(a), "corner 9 names vertex 8, but there are 8");
  }
  {
    Arrays a = box_arrays();
    a.sizes[2] = 3;
    refused(d, d.inputs(a), "loopSizes add up to 23 corners, but loops has 24");
  }
  {
    Arrays a = box_arrays();
    a.positions[13] = std::numeric_limits<double>::infinity();
    refused(d, d.inputs(a), "vertex 4's position isn't finite");
    a.positions[13] = 1e61;
    refused(d, d.inputs(a), "vertex 4's position is too large");
  }
  {
    Arrays a = box_arrays();
    a.positions[3 * 7 + 2] = 2.5; /* face 1 bends */
    refused(d, d.inputs(a), "face 1: ");
    cd::PropertyBag in = d.inputs(a);
    UT_CHECK(in.set("projectable", cd::PropValue::ofBool(true)).ok());
    UT_CHECK(d.run(std::move(in)).ok());
    UT_CHECK(d.r.undo().ok());
  }
  {
    /* a sheet with a hole wound like its outer loop */
    Arrays a;
    const double xy[8][2] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}, {3, 3}, {7, 3}, {7, 7}, {3, 7}};
    for (const auto &p : xy) {
      a.positions.insert(a.positions.end(), {p[0], p[1], 0.0});
    }
    a.loops = {0, 1, 2, 3, 4, 5, 6, 7};
    a.sizes = {4, 4};
    a.face_loops = {2};
    refused(d, d.inputs(a), "face 0: HoleOrientation");
    a.loops = {0, 1, 2, 3, 4, 7, 6, 5};
    UT_CHECK(d.run(d.inputs(a, "Sheet")).ok());
    UT_CHECK(d.r.undo().ok());
  }
  {
    cd::PropertyBag in = d.inputs(box_arrays());
    UT_CHECK(in.set("vertIds", ids_bytes(derived("x", "v", 7))).ok());
    refused(d, std::move(in), "vertIds has 7 ids for 8 vertices");
  }
  {
    cd::PropertyBag in = d.inputs(box_arrays());
    UT_CHECK(in.set("loops", bytes_of(std::vector<uint8_t>(10))).ok());
    refused(d, std::move(in), "loops has 10 bytes, not a multiple of 4");
  }
  {
    std::vector<PersistentId> twice = derived("x", "f", 6);
    twice[3] = twice[1];
    cd::PropertyBag in = d.inputs(box_arrays());
    UT_CHECK(in.set("faceIds", ids_bytes(twice)).ok());
    refused(d, std::move(in), "DuplicateFaceId");
  }
  /* the size refusal, with a cap lowered for the test */
  UT_CHECK(dcc::make_detail::check_output_size(8, 6, true, 128).ok());
  UT_CHECK(!dcc::make_detail::check_output_size(9, 6, true, 128).ok());
  UT_CHECK(dcc::make_detail::check_output_size(9, 6, false, 128).ok());
  UT_CHECK(d.complexes() == 0);
}

void test_warnings_and_options()
{
  Doc d;
  {
    /* a quad and a triangle on its edge (0,0)-(10,0), in its plane: a RadialTie, which doesn't stop the build */
    Arrays a;
    const double xy[5][2] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}};
    for (const auto &p : xy) {
      a.positions.insert(a.positions.end(), {p[0], p[1], 0.0});
    }
    a.loops = {0, 1, 2, 3, 0, 1, 4};
    a.sizes = {4, 3};
    cd::Result<cd::PropertyBag> out = d.run(d.inputs(a, "Tie"));
    UT_CHECK(out.ok());
    if (!out.ok()) {
      fprintf(stderr, "  tie: %s\n", out.status().message());
    }
    else {
      const cd::PropValue &w = *out->get("warnings");
      bool tie = false;
      for (size_t i = 0; i < w.listSize(); i++) {
        tie = tie || std::string(w.listItem(i).asString().c_str()).rfind("RadialTie at edge ", 0) == 0;
      }
      UT_CHECK(tie);
    }
  }
  {
    cd::PropertyBag in = d.inputs(box_arrays(), "Bare");
    UT_CHECK(in.set("object", cd::PropValue::ofBool(false)).ok());
    UT_CHECK(in.set("returnIds", cd::PropValue::ofBool(false)).ok());
    const size_t before = d.objects();
    cd::Result<cd::PropertyBag> out = d.run(std::move(in));
    if (!out.ok()) {
      fprintf(stderr, "  bare: %s\n", out.status().message());
    }
    UT_CHECK(out.ok() && d.objects() == before);
    UT_CHECK(out.ok() && out->get("object")->isUndefined() && d.live(d.block(*out, "complex")));
    UT_CHECK(out.ok() && out->get("vertIds")->isUndefined() && out->get("faceIds")->isUndefined());
  }
  {
    /* weld: two triangles with their own corners on the diagonal; a corner gets the id of the one kept */
    Arrays a;
    const double xy[6][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};
    for (const auto &p : xy) {
      a.positions.insert(a.positions.end(), {p[0], p[1], 0.0});
    }
    a.loops = {0, 1, 2, 3, 4, 5};
    a.sizes = {3, 3};
    cd::PropertyBag in = d.inputs(a, "Weld");
    UT_CHECK(in.set("weld", cd::PropValue::ofBool(true)).ok());
    cd::Result<cd::PropertyBag> out = d.run(std::move(in));
    UT_CHECK(out.ok());
    if (out.ok()) {
      const std::vector<PersistentId> ids = ids_from(*out->get("vertIds"));
      UT_CHECK(ids.size() == 6 && ids[0] == ids[3] && ids[2] == ids[4] && ids[0] != ids[1]);
      UT_CHECK(dcc::complex_block<C>(d.r.lib, d.block(*out, "complex"))->complex().verts.live_count() == 4);
    }
  }
}

/* A parent with a no-op redo that runs `make`: one undo step, and its redo works. */
struct MakeInside {
  cd::Status canRun(cd::Context &) const
  {
    return cd::Status();
  }
  cd::Status exec(cd::Context &ctx)
  {
    const cd::CommandDef *make = ctx.runtime().ext<cd::CommandRegistry>().find(dcc::kComplexMakeCommand);
    cd::PropertyBag sub = make->newInputs();
    for (const char *name : {"positions", "loops", "loopSizes", "name"}) {
      CDCC_TRY(sub.set(name, *ctx.inputs()->get(name)));
    }
    return ctx.executor()->runSub(ctx, *make, std::move(sub)).status();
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
  static cd::lbt::Struct<MakeInside> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<MakeInside>("ut::MakeInside", sizeof(MakeInside));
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
  Doc d;
  cd::CommandDef def("ut.makeInside");
  def.input(cd::PropertyDef::bytesProp("positions"))
      .input(cd::PropertyDef::bytesProp("loops"))
      .input(cd::PropertyDef::bytesProp("loopSizes"))
      .input(cd::PropertyDef::stringProp("name").defaultValue(cd::PropValue::ofString("Inside")));
  cd::Result<const cd::CommandDef *> added = cd::addNativeCommand<MakeInside>(d.r.rt, std::move(def));
  UT_CHECK(added.ok());
  if (!added.ok()) {
    fprintf(stderr, "  ut.makeInside: %s\n", added.status().message());
    return;
  }
  const cd::CommandDef *inside = *added;
  cd::PropertyBag in = inside->newInputs();
  const Arrays a = box_arrays();
  UT_CHECK(in.set("positions", bytes_of(a.positions)).ok() && in.set("loops", bytes_of(a.loops)).ok() &&
           in.set("loopSizes", bytes_of(a.sizes)).ok());
  UT_CHECK(d.r.ex.run(d.r.ctx, *inside, std::move(in)).ok());
  UT_CHECK(d.complexes() == 1 && d.objects() == 1);
  UT_CHECK(d.r.undo().ok());
  UT_CHECK(d.complexes() == 0 && d.objects() == 0 && !d.r.history.canUndo());
  UT_CHECK(d.r.redo().ok());
  UT_CHECK(d.complexes() == 1 && d.objects() == 1);
  UT_CHECK(d.r.undo().ok() && d.complexes() == 0);
}

void test_duplicate_and_save()
{
  Doc d;
  cd::Result<cd::PropertyBag> out = d.run(d.inputs(box_arrays()));
  UT_CHECK(out.ok());
  const cd::BlockHandle h = d.block(*out, "complex");
  const std::vector<PersistentId> faces = ids_from(*out->get("faceIds"));
  {
    const cd::CommandDef *dup = d.r.rt.ext<cd::CommandRegistry>().find(cd::kDuplicateBlockCommand);
    UT_CHECK(dup != nullptr);
    cd::PropertyBag in = dup->newInputs();
    UT_CHECK(in.set("block", *out->get("complex")).ok());
    cd::Result<cd::PropertyBag> copy = d.r.ex.run(d.r.ctx, *dup, std::move(in));
    UT_CHECK(copy.ok());
    const cd::BlockHandle c = copy.ok() ? d.block(*copy, "block") : cd::BlockHandle();
    UT_CHECK(d.live(c) && c != h && d.r.lib.get(c)->hasFlag(cd::BlockFlags::FakeUser));
  }
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.r.lib);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  Rig e;
  cd::Library lib{&e.rt};
  UT_CHECK(cd::registerSceneCommands(e.rt).ok());
  UT_CHECK(cd::detail::loadLibrary(lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  int found = 0;
  lib.forEach([&](cd::BlockHandle b, const cd::Datablock &blk) {
    if (blk.type() != dcc::complex_type<C>() || std::string(blk.name().c_str()) != "Box") {
      return;
    }
    found++;
    UT_CHECK(blk.hasFlag(cd::BlockFlags::FakeUser));
    const Complex<C> &k = dcc::complex_block<C>(lib, b)->complex();
    const auto &fid = k.faces.template get<".id">();
    std::vector<PersistentId> got;
    for (uint32_t f = 0; f < k.faces.capacity(); f++) {
      got.push_back(fid[f]);
    }
    /* a loop, not std::find: MSVC's STL vectorizes find and refuses a 16-byte element */
    for (const PersistentId &id : faces) {
      bool in = false;
      for (const PersistentId &g : got) {
        in = in || g == id;
      }
      UT_CHECK(in);
    }
  });
  /* the complex and its duplicate, which keeps the name */
  UT_CHECK(found == 2);
  if (found != 2) {
    lib.forEach([&](cd::BlockHandle, const cd::Datablock &blk) {
      fprintf(stderr, "  loaded %s, state %d\n", blk.name().c_str(), int(blk.state()));
    });
  }
}

void test_locations()
{
  Doc d;
  cd::PropertyBag in = d.inputs(box_arrays(), "Shared");
  UT_CHECK(in.set("origin", cd::PropValue::ofVec3(1, 2, 3)).ok());
  UT_CHECK(in.set("location", cd::PropValue::ofVec3(-5, 0, 0)).ok());
  cd::Result<cd::PropertyBag> out = d.run(std::move(in));
  UT_CHECK(out.ok());
  if (!out.ok()) {
    return;
  }
  const cd::BlockHandle first = d.block(*out, "object");
  cd::PropertyBag second = d.object->newInputs();
  UT_CHECK(second.set("data", *out->get("complex")).ok());
  UT_CHECK(second.set("location", cd::PropValue::ofVec3(7, 8, 9)).ok());
  cd::Result<cd::PropertyBag> o2 = d.r.ex.run(d.r.ctx, *d.object, std::move(second));
  UT_CHECK(o2.ok());
  /* and without a location, at the origin */
  cd::PropertyBag third = d.object->newInputs();
  UT_CHECK(third.set("data", *out->get("complex")).ok());
  cd::Result<cd::PropertyBag> o3 = d.r.ex.run(d.r.ctx, *d.object, std::move(third));
  UT_CHECK(o3.ok() && d.objects() == 3);
  const cd::double3 a = d.place(first), b = d.place(d.block(*o2, "object")), c = d.place(d.block(*o3, "object"));
  UT_CHECK(a[0] == -5 && a[1] == 0 && b[0] == 7 && b[2] == 9 && c[0] == 1 && c[1] == 2 && c[2] == 3);
}

/* A run fills an input it isn't given from the last run's (LastUsedStore), so
 * none of make's are kept: one make's ids would be the next one's */
void test_not_remembered()
{
  Doc d;
  const Arrays a = box_arrays();
  cd::PropertyBag in = d.inputs(a);
  UT_CHECK(in.set("vertIds", ids_bytes(derived("explicit", "v", 8))).ok());
  UT_CHECK(in.set("faceIds", ids_bytes(derived("explicit", "f", 6))).ok());
  UT_CHECK(in.set("seed", cd::PropValue::ofString("kept?")).ok());
  UT_CHECK(in.set("location", cd::PropValue::ofVec3(1, 2, 3)).ok());
  UT_CHECK(in.set("weld", cd::PropValue::ofBool(true)).ok());
  UT_CHECK(d.run(std::move(in)).ok());
  const cd::LastUsedStore &lu = d.r.rt.ext<cd::LastUsedStore>();
  for (int i = 0; i < d.make->inputCount(); i++) {
    const std::string name(d.make->inputDef(i).apiName().c_str());
    UT_CHECK(lu.get(*d.make, name) == nullptr);
    if (lu.get(*d.make, name) != nullptr) {
      fprintf(stderr, "  -> make kept %s\n", name.c_str());
    }
  }
  cd::PropertyBag fresh = d.make->newInputs();
  lu.apply(*d.make, fresh);
  UT_CHECK(fresh.get("vertIds")->isUndefined() && fresh.get("location")->isUndefined());
  UT_CHECK(lu.get(*d.object, "location") == nullptr);
}

} // namespace

int main()
{
  test_box();
  test_undo_redo();
  test_refusals();
  test_warnings_and_options();
  test_parent();
  test_duplicate_and_save();
  test_locations();
  test_not_remembered();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
