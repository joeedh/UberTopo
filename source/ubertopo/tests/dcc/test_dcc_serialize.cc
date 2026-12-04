/* Saving and loading complexes (plan 2026-12-03-complex-serialize, stage S1):
 * the block's payload is the complex's own stream; a load gives back the same
 * complex, refuses damaged and crafted payloads, and validates topology; a
 * save is refused while an edit is open. */

#include "pick_fixtures.h"

#include "ubertopo/topo/freeze.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/validate.h"
#include "ubertopo/uv/layout.h"

#include "coredcc/lib/block_io.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/io/load.h"
#include "coredcc/scene/active_attributes.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <set>

namespace {

using Provider = dcc::ComplexProvider<C>;

/* ---- complexes ---- */

/** Two triangles with a curved outer edge, a UV layout (some corners set, a
 * seam, a pin), a custom column; frozen when @p frozen. */
Complex<C> rich(bool frozen)
{
  test::Fixture<C> fx;
  {
    Editor<C> ed(fx.k, &fx.j);
    ed.options().validate = ValidateMode::None;
    VertRef v[4];
    const double xy[4][2] = {{0, 0}, {2, 0}, {2, 2}, {0, 2}};
    for (int i = 0; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_vertex(test::fpt<C>(xy[i][0], xy[i][1], 0), test::pid(100 + uint64_t(i)), &v[i]),
                  EditCode::Ok);
    }
    EdgeRef e0;
    EXPECT_EDIT(ed, ed.make_edge(v[0], v[1], ident::kNoId, &e0), EditCode::Ok);
    for (int i = 1; i < 4; i++) {
      EXPECT_EDIT(ed, ed.make_edge(v[i], v[(i + 1) % 4]), EditCode::Ok);
    }
    EXPECT_EDIT(ed, ed.make_edge(v[0], v[2]), EditCode::Ok);
    const uint32_t sizes[1] = {3};
    const VertRef a[3] = {v[0], v[1], v[2]}, b[3] = {v[0], v[2], v[3]};
    EXPECT_EDIT(ed, ed.make_face(a, sizes, test::pid(110)), EditCode::Ok);
    EXPECT_EDIT(ed, ed.make_face(b, sizes, test::pid(111)), EditCode::Ok);
    litestl::attr::PoolRef arc;
    double s = 0;
    EXPECT_EDIT(ed, test::arc_carrier(ed, v[0], v[1], 0.6, &arc, &s), EditCode::Ok);
    EXPECT_EDIT(ed, ed.set_edge_curve(e0, arc, 0, s), EditCode::Ok);
    EXPECT_EDIT(ed, ed.rebuild_regions(), EditCode::Ok);
  }
  Complex<C> k = std::move(fx.k);
  UT_CHECK(uv::create_layout(k, "UVMap.001"));
  auto *coord = uv::find<"coord">(k, "UVMap.001");
  uint32_t n = 0;
  k.coedges.for_each_live([&](uint32_t c) {
    if (n++ % 2 == 0) {
      coord->set(c, litestl::math::float2(float(n) * 0.25f, 0.5f));
    }
  });
  litestl::attr::set_bool(*uv::find<"seam">(k, "UVMap.001"), 0, true);
  litestl::attr::set_bool(*uv::find<"pin">(k, "UVMap.001"), 1, true);
  auto *custom = k.verts.group().template ensure<litestl::attr::Column<float>>("my.weight");
  k.verts.for_each_live([&](uint32_t v) { custom->set(v, float(v) * 1.5f); });
  if (frozen) {
    UT_CHECK(topo::freeze(k) == topo::FreezeResult::Ok);
  }
  return k;
}

std::set<uint64_t> ids_of(const Complex<C> &k)
{
  std::set<uint64_t> out;
  auto add = [&](auto &dom, auto &col) {
    dom.for_each_live([&](uint32_t r) { out.insert(col[r].lo ^ (col[r].hi * 31)); });
  };
  add(k.verts, k.verts.template get<".id">());
  add(k.edges, k.edges.template get<".id">());
  add(k.faces, k.faces.template get<".id">());
  return out;
}

void check_same(const Complex<C> &a, const Complex<C> &b)
{
  UT_CHECK(topo::content_hash(a) == topo::content_hash(b));
  UT_CHECK(topo::topology_hash(a) == topo::topology_hash(b));
  UT_CHECK(ids_of(a) == ids_of(b));
  UT_CHECK(a.frozen() == b.frozen() && a.regions_dirty == b.regions_dirty);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(a.frame.origin[i] == b.frame.origin[i]);
  }
  UT_CHECK(a.frame.frame_id == b.frame.frame_id && a.frame.quantum_log2 == b.frame.quantum_log2);
  {
    const auto la = uv::layouts(a), lb = uv::layouts(b);
    UT_CHECK(la.size() == lb.size());
    for (int i = 0; i < la.size() && i < lb.size(); i++) {
      UT_CHECK(la[i] == lb[i]);
    }
  }
  UT_CHECK((a.verts.group().find_any("my.weight") != nullptr) == (b.verts.group().find_any("my.weight") != nullptr));
}

/* ---- a Library with a scene, an object and complexes ---- */

struct Doc {
  Rig rig;
  cd::BlockHandle scene;
  /** With a scene, or (@p scene false) a library without records, to load into. */
  explicit Doc(bool with_scene = true)
  {
    UT_CHECK(cd::registerSceneCommands(rig.rt).ok());
    if (!with_scene) {
      return;
    }
    cd::Result<cd::BlockHandle> s = cd::newScene(rig.lib, "Scene");
    UT_CHECK(s.ok());
    scene = *s;
    rig.ctx.setScene(scene);
  }
  cd::BlockHandle add(const char *name, Complex<C> &&k)
  {
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(rig.lib, name, std::move(k));
    UT_CHECK(h.ok());
    rig.lib.setFlag(*h, cd::BlockFlags::FakeUser, true);
    return *h;
  }
  /** An object showing @p data, by ubertopo.complex.newObject. */
  cd::BlockHandle object(cd::BlockHandle data)
  {
    const cd::CommandDef *def = rig.rt.ext<cd::CommandRegistry>().find(dcc::kComplexNewObjectCommand);
    UT_CHECK(def != nullptr);
    cd::PropertyBag in = def->newInputs();
    UT_CHECK(in.set("data", cd::detail::pointerTo(rig.lib, data)).ok());
    cd::Result<cd::PropertyBag> out = rig.ex.run(rig.ctx, *def, std::move(in));
    UT_CHECK(out.ok());
    return out.ok() ? rig.lib.find(out->get("object")->asPointer().owner.block) : cd::BlockHandle();
  }
};

/** A library without records on a runtime with the complex registered: what
 * a load needs. */
struct Loaded {
  Rig rig;
  cd::Library lib{&rig.rt};
  cd::Context ctx{&rig.rt, &lib, cd::PointerRef()};
  Loaded()
  {
    UT_CHECK(cd::registerSceneCommands(rig.rt).ok());
    ctx.setExecutor(&rig.ex);
  }
};

cd::BlockHandle block_handle_named(cd::Library &lib, const char *name)
{
  cd::BlockHandle out;
  lib.forEach([&](cd::BlockHandle h, const cd::Datablock &b) {
    if (b.type() == dcc::complex_type<C>() && std::string_view(b.name().c_str()) == name) {
      out = h;
    }
  });
  return out;
}

const ComplexBlock<C> *block_named(cd::Library &lib, const char *name)
{
  const ComplexBlock<C> *out = nullptr;
  lib.forEach([&](cd::BlockHandle h, const cd::Datablock &b) {
    if (b.type() == dcc::complex_type<C>() && std::string_view(b.name().c_str()) == name) {
      out = dcc::complex_block<C>(lib, h);
    }
  });
  return out;
}

/* ---- T1: a round trip through saveLibrary and loadLibrary ---- */

void test_round_trip()
{
  Doc d;
  Complex<C> terr = terrain();
  terr.frame.origin = d3(1000, -2000, 30);
  const cd::BlockHandle hr = d.add("Rich", rich(false));
  const cd::BlockHandle hf = d.add("Frozen", rich(true));
  const cd::BlockHandle ht = d.add("Terrain", std::move(terr));
  const cd::BlockHandle ob = d.object(ht);
  UT_CHECK(ob);
  UT_CHECK(dcc::complex_block<C>(d.rig.lib, hf)->complex().frozen());

  const uint64_t before = dcc::complex_block<C>(d.rig.lib, hr)->complex().version();
  cd::SaveReport rep;
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.rig.lib, &rep);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    fprintf(stderr, "  save: %s\n", file.status().message());
    return;
  }
  UT_CHECK(rep.issues.total == 0 && rep.transient.size() == 0);
  /* a save changes nothing */
  UT_CHECK(dcc::complex_block<C>(d.rig.lib, hr)->complex().version() == before);

  Loaded e;
  cd::Result<cd::LoadReport> lr =
      cd::detail::loadLibrary(e.lib, std::span<const uint8_t>(file->data(), file->size()), {});
  UT_CHECK(lr.ok());
  if (!lr.ok()) {
    fprintf(stderr, "  load: %s\n", lr.status().message());
    return;
  }
  UT_CHECK(lr->missingType == 0 && lr->issues.total == 0);
  const char *names[3] = {"Rich", "Frozen", "Terrain"};
  const cd::BlockHandle hs[3] = {hr, hf, ht};
  for (int i = 0; i < 3; i++) {
    const ComplexBlock<C> *got = block_named(e.lib, names[i]);
    UT_CHECK(got != nullptr);
    if (got) {
      check_same(dcc::complex_block<C>(d.rig.lib, hs[i])->complex(), got->complex());
      UT_CHECK(got->journal_cell().journal.top_id() == 0);
    }
  }
  /* the object still shows the terrain */
  cd::BlockHandle scene;
  e.lib.forEach([&](cd::BlockHandle h, const cd::Datablock &b) {
    if (cd::Scene::of(e.lib, h)) {
      scene = h;
    }
  });
  UT_CHECK(scene);
  if (!scene) {
    return;
  }
  e.ctx.setScene(scene);
  UT_CHECK(cd::evaluateScene(e.ctx).ok());
  int objects = 0;
  e.lib.forEach([&](cd::BlockHandle h, const cd::Datablock &) {
    cd::ObjectEval ev;
    if (cd::Scene::of(e.lib, scene)->evaluated(h, ev)) {
      objects++;
      const cd::Datablock *data = e.lib.get(ev.data);
      UT_CHECK(data && std::string_view(data->name().c_str()) == "Terrain");
    }
  });
  UT_CHECK(objects == 1);
}

/* ---- active attributes: coredcc keeps them with the block, and saves them
 * with its payload; the complex's payload doesn't carry them ---- */
void test_active_attributes()
{
  Doc d;
  const cd::BlockHandle h = d.add("K", rich(false));
  UT_CHECK(cd::setActiveAttribute(d.rig.lib, h, cd::GeometryRole::Uv, "UVMap.001").ok());
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.rig.lib);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  Loaded e;
  UT_CHECK(cd::detail::loadLibrary(e.lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  const cd::BlockHandle got = block_handle_named(e.lib, "K");
  UT_CHECK(std::string(cd::activeAttribute(e.lib, got, cd::GeometryRole::Uv)) == "UVMap.001");
  UT_CHECK(cd::activeAttribute(e.lib, got, cd::GeometryRole::Color).empty());
  std::string name;
  cd::resolveGeometryName(e.lib, got, "uv", name);
  UT_CHECK(name == "uv:UVMap.001");
}

/* ---- T2: use after a load ---- */

void test_use_after_load()
{
  Doc d;
  const cd::BlockHandle h = d.add("K", rich(false));
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.rig.lib);
  UT_CHECK(file.ok());
  Loaded e;
  UT_CHECK(cd::detail::loadLibrary(e.lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  cd::BlockHandle g;
  e.lib.forEach([&](cd::BlockHandle x, const cd::Datablock &b) {
    if (b.type() == dcc::complex_type<C>() && std::string_view(b.name().c_str()) == "K") {
      g = x;
    }
  });
  UT_CHECK(g);
  if (!g) {
    return;
  }
  ComplexBlock<C> &a = *dcc::complex_block<C>(d.rig.lib, h), &b = *dcc::complex_block<C>(e.lib, g);
  /* bounds, a region and a nearest query answer alike */
  const cd::Box3d ba = sd::local_bounds(a), bb = sd::local_bounds(b);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(ba.min[i] == bb.min[i] && ba.max[i] == bb.max[i]);
  }
  const cd::ViewMath view = view_of(Cam{false, 0.05, 1000, 3, d3(1, 1, 4), d3(1, 1, 0), d3(0, 1, 0)});
  const cd::RegionQuery q(view.regionFromRect(300, 200, 500, 400), identity());
  for (cd::ElementDomain dom : {cd::ElementDomain::Point, cd::ElementDomain::Edge, cd::ElementDomain::Face}) {
    const auto ra = sd::elements_in_region(a, q, dom), rb = sd::elements_in_region(b, q, dom);
    UT_CHECK(ra.size() == rb.size());
    for (int i = 0; i < ra.size() && i < rb.size(); i++) {
      UT_CHECK(ra[i] == rb[i]);
    }
  }
  /* an edit commits, undoes and redoes */
  const ident::PersistentId hash0 = topo::content_hash(b.complex());
  uint32_t v0 = UINT32_MAX;
  b.complex().verts.for_each_live([&](uint32_t v) { v0 = std::min(v0, v); });
  edit(b, [&](Editor<C> &ed) { return ed.set_position(VertRef(v0), test::fpt<C>(-0.5, -0.5, 0)); });
  UT_CHECK(!(topo::content_hash(b.complex()) == hash0));
  {
    auto ed = dcc::test_access::mutable_editor(b);
    UT_CHECK(ed->undo() == EditCode::Ok);
    UT_CHECK(topo::content_hash(b.complex()) == hash0);
    UT_CHECK(ed->redo() == EditCode::Ok);
  }
  UT_CHECK(Provider().byteSize(*e.lib.get(g)) > 0);
}

/* ---- T3: no save while an edit is open ---- */

void test_busy()
{
  Doc d;
  const cd::BlockHandle h = d.add("K", rich(false));
  ComplexBlock<C> &b = *dcc::complex_block<C>(d.rig.lib, h);
  {
    auto ed = dcc::test_access::mutable_editor(b);
    UT_CHECK(ed->begin("open") == EditCode::Ok);
    cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.rig.lib);
    UT_CHECK(!file.ok() && file.status().code() == cd::StatusCode::Busy);
    UT_CHECK(!file.ok() && std::string_view(file.status().message()).find("'K'") != std::string_view::npos);
    UT_CHECK(ed->commit() == EditCode::Ok);
  }
  UT_CHECK(cd::saveLibrary(d.rig.lib).ok());
}

/* ---- T4: registration ---- */

void test_registration()
{
  Doc d;
  const cd::BlockTypeRegistry::Entry *e = d.rig.rt.ext<cd::BlockTypeRegistry>().find(dcc::complex_type<C>());
  UT_CHECK(e != nullptr);
  if (e) {
    UT_CHECK(e->info.storage == cd::BlockStorage::Payload);
    UT_CHECK(e->info.payloadVersion == topo::kComplexFormat);
  }
  /* a payload from a newer build: coredcc's own refusal, before ours */
  const cd::BlockHandle h = d.add("K", rich(false));
  cd::Result<cd::BlockPayload> p = cd::writePayload(d.rig.lib, h);
  UT_CHECK(p.ok());
  p->version = topo::kComplexFormat + 1;
  cd::Result<cd::BlockHandle> empty = d.rig.lib.create(dcc::complex_type<C>(), "E", nullptr);
  UT_CHECK(empty.ok());
  const cd::Status s = cd::readPayload(d.rig.lib, *empty, *p);
  UT_CHECK(!s.ok() && s.code() == cd::StatusCode::Unsupported);
}

/* ---- T5: damaged and crafted payloads ---- */

struct Payloads {
  Doc d;
  cd::BlockHandle h;
  cd::BlockPayload good;
  Payloads()
  {
    h = d.add("K", rich(true));
    cd::Result<cd::BlockPayload> p = cd::writePayload(d.rig.lib, h);
    UT_CHECK(p.ok());
    good = *p;
  }
  /** readPayload into a new data-less block: the status, and the complex if
   * one was made (else null). */
  cd::Status load(const cd::BlockPayload &p, const ComplexBlock<C> **out = nullptr)
  {
    cd::Result<cd::BlockHandle> e = d.rig.lib.create(dcc::complex_type<C>(), "E", nullptr);
    UT_CHECK(e.ok());
    const cd::Status s = cd::readPayload(d.rig.lib, *e, p);
    void *data = d.rig.lib.get(*e)->clientData();
    UT_CHECK(s.ok() == (data != nullptr));
    if (out) {
      *out = static_cast<const ComplexBlock<C> *>(data);
    }
    return s;
  }
};

/** The blob's offset in the payload: a u32 length (BytesWriter::blob), then the bytes. */
constexpr size_t kBlobHeader = 4;

void test_damaged()
{
  Payloads P;
  {
    const ComplexBlock<C> *got = nullptr;
    UT_CHECK(P.load(P.good, &got).ok() && got);
    if (got) {
      check_same(dcc::complex_block<C>(P.d.rig.lib, P.h)->complex(), got->complex());
    }
  }
  /* every truncation */
  for (size_t cut = 0; cut < P.good.bytes.size(); cut++) {
    cd::BlockPayload part = P.good;
    part.bytes.resize(cut);
    UT_CHECK(!P.load(part).ok());
  }
  /* bytes after the complex's stream, inside the blob: the blob's length grows */
  {
    cd::BlockPayload more = P.good;
    uint32_t len = 0;
    memcpy(&len, more.bytes.data(), 4);
    len += 3;
    memcpy(more.bytes.data(), &len, 4);
    for (int i = 0; i < 3; i++) {
      more.bytes.append(uint8_t(0));
    }
    UT_CHECK(!P.load(more).ok());
  }
  /* flips and spans, hashes on: refused, or loaded and valid (the frozen byte
   * isn't hashed) */
  std::mt19937_64 rng(7);
  int loaded = 0;
  for (int i = 0; i < 4000; i++) {
    cd::BlockPayload bad = P.good;
    const size_t n = bad.bytes.size();
    if (i % 2 == 0) {
      bad.bytes[kBlobHeader + rng() % (n - kBlobHeader)] ^= uint8_t(1 + rng() % 255);
    }
    else {
      const size_t at = kBlobHeader + rng() % (n - kBlobHeader), len = 1 + rng() % 16;
      for (size_t j = at; j < std::min(n, at + len); j++) {
        bad.bytes[j] = uint8_t(rng());
      }
    }
    const ComplexBlock<C> *got = nullptr;
    if (P.load(bad, &got).ok()) {
      loaded++;
      UT_CHECK(got && topo::validate(got->complex()).ok());
    }
  }
  printf("  damaged, hashes on: 4000 payloads, %d loaded\n", loaded);
  UT_CHECK(loaded <= 40);
}

/** The blob of a payload, read with hashes off and validation as given: what
 * deserialize would make of it past the hashes. */
bool read_unhashed(std::span<const uint8_t> stream, Complex<C> &k, const char **err = nullptr)
{
  topo::ReadOptions o = Provider::read_options();
  o.verify_hash = false;
  litestl::io::ByteReader r(stream.data(), stream.size());
  return topo::read(k, r, o, err) && r.at_end();
}

void test_unhashed_fuzz()
{
  Payloads P;
  const std::span<const uint8_t> stream(P.good.bytes.data() + kBlobHeader, P.good.bytes.size() - kBlobHeader);
  {
    Complex<C> k;
    UT_CHECK(read_unhashed(stream, k));
  }
  std::mt19937_64 rng(9);
  int loaded = 0, refused_by_validation = 0;
  for (int i = 0; i < 4000; i++) {
    std::vector<uint8_t> bad(stream.begin(), stream.end());
    const size_t n = bad.size();
    if (i % 2 == 0) {
      bad[rng() % n] ^= uint8_t(1 + rng() % 255);
    }
    else {
      const size_t at = rng() % n, len = 1 + rng() % 8;
      for (size_t j = at; j < std::min(n, at + len); j++) {
        bad[j] = uint8_t(rng());
      }
    }
    /* never read unvalidated: a damaged frozen stream would reach the freeze
     * caches unchecked, which is what validation is for */
    Complex<C> k;
    const char *err = nullptr;
    if (read_unhashed(bad, k, &err)) {
      loaded++;
      UT_CHECK(topo::validate(k).ok());
    }
    else if (err && (std::string_view(err) == "the complex's topology does not validate" ||
                     std::string_view(err) == "a frozen complex with dirty regions"))
    {
      refused_by_validation++;
    }
  }
  printf("  damaged, hashes off: 4000 streams, %d loaded valid, %d refused only by validation\n", loaded,
         refused_by_validation);
  UT_CHECK(refused_by_validation > 0); /* validation is reached and does work */
}

/** Hash-valid crafted payloads: a complex damaged through its columns, then
 * written with every hash right. Validation refuses it. */
void test_crafted()
{
  Complex<C> k = rich(false);
  /* two vertices with one id */
  {
    Complex<C> bad = k;
    auto &id = bad.verts.template get<".id">();
    std::vector<uint32_t> live;
    bad.verts.for_each_live([&](uint32_t v) { live.push_back(v); });
    UT_CHECK(live.size() >= 2);
    id.set(live[1], id[live[0]]);
    litestl::io::ByteWriter w;
    UT_CHECK(topo::try_write(bad, w));
    Complex<C> got;
    litestl::io::ByteReader r(w.data(), size_t(w.size()));
    UT_CHECK(!topo::read(got, r, Provider::read_options()));
    litestl::io::ByteReader r2(w.data(), size_t(w.size()));
    UT_CHECK(topo::read(got, r2)); /* without validation it would load */
  }
  /* an edge whose vertex is past every row */
  {
    Complex<C> bad = k;
    auto &ev = bad.edges.template get<".e.vs">();
    uint32_t e0 = UINT32_MAX;
    bad.edges.for_each_live([&](uint32_t e) { e0 = std::min(e0, e); });
    auto vs = ev[e0];
    vs[0] = bad.verts.capacity() + 5; /* past every vertex row */
    ev.set(e0, vs);
    litestl::io::ByteWriter w;
    UT_CHECK(topo::try_write(bad, w));
    Complex<C> got;
    litestl::io::ByteReader r(w.data(), size_t(w.size()));
    UT_CHECK(!topo::read(got, r, Provider::read_options()));
  }
  /* a column claiming more elements than the limits allow */
  {
    topo::ReadOptions o = Provider::read_options();
    o.limits.max_elements = 4; /* the complex has more vertices */
    litestl::io::ByteWriter w;
    topo::write(k, w);
    Complex<C> got;
    litestl::io::ByteReader r(w.data(), size_t(w.size()));
    UT_CHECK(!topo::read(got, r, o));
  }
  /* frozen with dirty regions: no UberTopo complex is (freeze refuses), and
   * the validator leaves shells unchecked then */
  {
    Complex<C> bad = rich(true);
    bad.regions_dirty = true; /* a plain member: still frozen() */
    UT_CHECK(bad.frozen());
    litestl::io::ByteWriter w;
    UT_CHECK(topo::try_write(bad, w));
    Complex<C> got;
    const char *err = nullptr;
    litestl::io::ByteReader r(w.data(), size_t(w.size()));
    UT_CHECK(!topo::read(got, r, Provider::read_options(), &err));
    UT_CHECK(err && std::string_view(err) == "a frozen complex with dirty regions");
  }
}

/* ---- T6: LoadLimits reach the charge ---- */

void test_load_limits()
{
  Doc d;
  d.add("K", rich(false));
  cd::SaveReport rep;
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.rig.lib, &rep);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  /* the least maxBytes that loads it: coredcc's own estimate (loadBytes) plus
   * what the complex's read charges as it allocates */
  auto load = [&](uint64_t max) {
    Loaded e;
    cd::LoadOptions o;
    o.limits.maxBytes = max;
    cd::Result<cd::LoadReport> lr =
        cd::detail::loadLibrary(e.lib, std::span<const uint8_t>(file->data(), file->size()), o);
    return lr.ok() && lr->missingType == 0 && block_named(e.lib, "K") != nullptr;
  };
  cd::Result<cd::BlockPayload> p = cd::writePayload(d.rig.lib, block_handle_named(d.rig.lib, "K"));
  UT_CHECK(p.ok());
  if (!p.ok()) {
    return;
  }
  const uint64_t blob = p->bytes.size() - kBlobHeader;
  uint64_t lo = 0, hi = rep.loadBytes + 4 * blob + (1u << 20);
  UT_CHECK(load(hi));
  while (lo + 1 < hi) { /* load(hi) holds, load(lo) doesn't */
    const uint64_t mid = lo + (hi - lo) / 2;
    (load(mid) ? hi : lo) = mid;
  }
  printf("  load bytes %llu, blob %llu, least maxBytes that loads %llu\n", (unsigned long long)rep.loadBytes,
         (unsigned long long)blob, (unsigned long long)hi);
  UT_CHECK(hi >= rep.loadBytes + blob / 2);
}

/* ---- S2: a small stream that asks for much memory or hashing ---- */

/* A hash-valid complex whose vertex group holds 2^20 dead slots, with one
 * custom value in every page: a few KB of stream, every page dense on load. */
Complex<C> amplified()
{
  Complex<C> k = rich(false);
  constexpr uint32_t n = 1u << 20;
  k.verts.group().resize(n);
  auto *amp = k.verts.group().template ensure<litestl::attr::Column<float>>("my.amp");
  const uint32_t page = 1u << amp->page_shift();
  for (uint32_t i = 0; i < n; i += page) {
    amp->set(i, 1.0f);
  }
  return k;
}

void test_amplified()
{
  Doc d;
  d.add("K", amplified());
  cd::SaveReport rep;
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(d.rig.lib, &rep);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  auto load = [&](uint64_t max, cd::StatusCode *code) {
    Loaded e;
    cd::LoadOptions o;
    o.limits.maxBytes = max;
    cd::Result<cd::LoadReport> lr =
        cd::detail::loadLibrary(e.lib, std::span<const uint8_t>(file->data(), file->size()), o);
    /* a block that fails to load is an issue of the load, not its status */
    *code = !lr.ok() ? lr.status().code() : lr->issues.first.size() ? lr->issues.first[0].why.code() : cd::StatusCode::Ok;
    return lr.ok() && lr->missingType == 0 && block_named(e.lib, "K") != nullptr;
  };
  /* the dense pages alone: 2^20 floats */
  const uint64_t dense = (uint64_t(1) << 20) * sizeof(float);
  printf("  file %zu bytes, coredcc's estimate %llu, dense pages %llu\n", size_t(file->size()),
         (unsigned long long)rep.loadBytes, (unsigned long long)dense);
  UT_CHECK(file->size() * 64 < dense); /* the stream is small next to what it asks for */
  cd::StatusCode code = cd::StatusCode::Ok;
  /* room for coredcc's estimate and many times the file, not for the pages */
  UT_CHECK(!load(rep.loadBytes + 16 * uint64_t(file->size()), &code));
  UT_CHECK(code == cd::StatusCode::OutOfRange);
  UT_CHECK(load(rep.loadBytes + 8 * dense + (uint64_t(1) << 24), &code));
}

/* the cell cap, read directly: it also bounds hashing time */
void test_max_cells()
{
  litestl::io::ByteWriter w;
  topo::write(amplified(), w);
  for (const uint64_t cap : {uint64_t(1) << 20, Provider::kMaxCells}) {
    litestl::attr::ReadBudget b;
    b.max_cells = cap;
    Complex<C> got;
    const bool ok = Provider::read_blob(std::span<const uint8_t>(w.data(), size_t(w.size())), b, got, nullptr);
    UT_CHECK(ok == (cap == Provider::kMaxCells));
    UT_CHECK(b.refused == !ok);
  }
}

/* the geometry store is read first, so a budget that says no at once is
 * refused by the pool's charge: the store is budgeted too */
void test_pool_budget()
{
  litestl::io::ByteWriter w;
  topo::write(rich(false), w); /* an arc carrier: a pool entry */
  litestl::attr::ReadBudget b;
  b.charge = [](uint64_t) { return false; };
  Complex<C> got;
  const char *err = nullptr;
  UT_CHECK(!Provider::read_blob(std::span<const uint8_t>(w.data(), size_t(w.size())), b, got, &err));
  UT_CHECK(b.refused && err && std::string_view(err) == "pool read: over the read budget");
}

} // namespace

int main()
{
  using Test = void (*)();
  const std::pair<const char *, Test> tests[] = {
      {"registration", test_registration}, {"round trip", test_round_trip},     {"use after load", test_use_after_load},
      {"busy", test_busy},                 {"damaged", test_damaged},           {"unhashed fuzz", test_unhashed_fuzz},
      {"crafted", test_crafted},           {"load limits", test_load_limits},   {"amplified", test_amplified},
      {"max cells", test_max_cells},       {"pool budget", test_pool_budget},   {"active attributes", test_active_attributes},
  };
  for (const auto &[name, fn] : tests) {
    printf("%s\n", name);
    fflush(stdout);
    fn();
  }
  return ut_test_end();
}
