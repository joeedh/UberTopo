/* ubertopo.complex.validate and ubertopo.complex.contentHash (plan
 * 2026-12-23-complex-feedback-commands, part 2).
 *
 * validate: valid complexes, crossing and touching boxes from make, a wire
 * through a face, a bent face, regions out of date (rebuilt on a copy, and
 * past rebuilding), open edges and their loops, more faults than the list holds,
 * and links broken by hand.
 * contentHash: what keeps it and what changes it. Every run of either command
 * checks that the hash, the history, the journal, the version and the regions'
 * flag stay as they were. */

#include "dcc_rig.h"

#include "command_checks.h"

#include "../gen/buildings.h"

#include "ubertopo/dcc/complex_ops.h"
#include "ubertopo/dcc/complex_validate.h"

#include "coredcc/lib/io/library_io.h"
#include "coredcc/lib/io/load.h"

#include <algorithm>
#include <functional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace {

using d3 = litestl::math::double3;
using dcc::id_key;
using test::I3;

struct Issue {
  std::string code, message, domain, key, face;
};

struct Checked {
  bool ran = false, valid = false;
  int64_t count = -1;
  std::vector<Issue> issues;
  /* open edges: how many there are, and the lists, which may be shorter */
  int64_t open = -1, loop_count = -1;
  std::vector<std::string> edges;
  std::vector<std::vector<std::string>> loops;
};

std::vector<std::string> strings(const cd::PropValue &list)
{
  std::vector<std::string> out;
  for (size_t i = 0; i < list.listSize(); i++) {
    out.push_back(list.listItem(i).asString().c_str());
  }
  return out;
}

struct Site {
  Rig r;
  cd::BlockHandle h;

  Site()
  {
    UT_CHECK(cd::registerSceneCommands(r.rt).ok());
    cd::Result<cd::BlockHandle> s = cd::newScene(r.lib, "Scene");
    UT_CHECK(s.ok());
    r.ctx.setScene(*s);
  }
  explicit Site(Complex<C> k) : Site()
  {
    hold(std::move(k));
  }
  void hold(Complex<C> k)
  {
    cd::Result<cd::BlockHandle> b = dcc::create_complex_block<C>(r.lib, "K", std::move(k));
    UT_CHECK(b.ok());
    h = *b;
  }
  const Complex<C> &k()
  {
    return r.data(h).complex();
  }
  const cd::CommandDef &def(const char *id)
  {
    const cd::CommandDef *d = r.rt.ext<cd::CommandRegistry>().find(id);
    UT_CHECK(d != nullptr);
    return *d;
  }
  /* a command with `block` and the inputs @p in */
  cd::Result<cd::PropertyBag> run(const char *id, const std::vector<std::pair<const char *, cd::PropValue>> &in = {})
  {
    const cd::CommandDef &d = def(id);
    cd::PropertyBag b = d.newInputs();
    UT_CHECK(b.set("block", block_ptr(r.lib, h)).ok());
    for (const auto &[name, value] : in) {
      UT_CHECK(b.set(name, value).ok());
    }
    return r.ex.run(r.ctx, d, std::move(b));
  }
  /* the same, checking that nothing changed */
  cd::Result<cd::PropertyBag> read(const char *id)
  {
    const ident::PersistentId hash = content_hash(k());
    const int size = r.history.size(), cursor = r.history.cursor();
    const uint32_t undo = r.journal(h).undo_count(), generation = r.gen(h);
    const uint64_t version = k().version();
    const bool dirty = k().regions_dirty;
    cd::Result<cd::PropertyBag> out = run(id);
    UT_CHECK(content_hash(k()) == hash && k().version() == version && k().regions_dirty == dirty);
    UT_CHECK(r.history.size() == size && r.history.cursor() == cursor);
    UT_CHECK(r.journal(h).undo_count() == undo && r.gen(h) == generation);
    if (!out.ok()) {
      fprintf(stderr, "  %s: %s\n", id, out.status().message());
    }
    UT_CHECK(out.ok());
    return out;
  }
  Checked check()
  {
    Checked c;
    const cd::Result<cd::PropertyBag> out = read(dcc::kComplexValidateCommand);
    if (!out.ok()) {
      return c;
    }
    c.ran = true;
    c.valid = out->get("valid")->asBool();
    c.count = out->get("issueCount")->asInt();
    const cd::PropValue &list = *out->get("issues");
    for (size_t i = 0; i < list.listSize(); i++) {
      const cd::PropValue v = list.listItem(i);
      const auto text = [&](const char *name) { return std::string(v.field(name)->asString().c_str()); };
      c.issues.push_back({text("code"), text("message"), text("domain"), text("key"), text("face")});
    }
    UT_CHECK(c.valid == (c.count == 0) && c.valid == c.issues.empty());
    UT_CHECK(int64_t(c.issues.size()) == std::min<int64_t>(c.count, 256));
    for (const Issue &i : c.issues) {
      check_names(i);
    }
    c.open = out->get("openEdgeCount")->asInt();
    c.loop_count = out->get("openLoopCount")->asInt();
    c.edges = strings(*out->get("openEdges"));
    const cd::PropValue &loops = *out->get("openLoops");
    for (size_t i = 0; i < loops.listSize(); i++) {
      c.loops.push_back(strings(*loops.listItem(i).field("vertKeys")));
    }
    check_open(c);
    return c;
  }
  /* the open edges' and loops' keys exist, and the lists keep to their limits */
  void check_open(const Checked &c)
  {
    std::set<std::string> verts, edges;
    k().verts.for_each_live([&](uint32_t v) { verts.insert(id_key(k().vert_id(VertRef(v)))); });
    k().edges.for_each_live([&](uint32_t e) { edges.insert(id_key(k().edge_id(EdgeRef(e)))); });
    UT_CHECK(int64_t(c.edges.size()) == std::min<int64_t>(c.open, 64));
    for (const std::string &e : c.edges) {
      UT_CHECK(edges.count(e) == 1);
    }
    size_t corners = 0;
    for (const std::vector<std::string> &l : c.loops) {
      corners += l.size();
      UT_CHECK(l.size() >= 3);
      for (const std::string &v : l) {
        UT_CHECK(verts.count(v) == 1);
      }
    }
    UT_CHECK(corners <= 400 && int64_t(c.loops.size()) <= c.loop_count);
    UT_CHECK(c.valid || (c.loop_count == 0 && c.loops.empty()));
  }
  /* what an issue names exists, and is empty in full or not at all */
  void check_names(const Issue &i)
  {
    std::set<std::string> verts, edges, faces;
    k().verts.for_each_live([&](uint32_t v) { verts.insert(id_key(k().vert_id(VertRef(v)))); });
    k().edges.for_each_live([&](uint32_t e) { edges.insert(id_key(k().edge_id(EdgeRef(e)))); });
    k().faces.for_each_live([&](uint32_t f) { faces.insert(id_key(k().face_id(FaceRef(f)))); });
    UT_CHECK(i.domain.empty() == i.key.empty());
    UT_CHECK(i.key.empty() || (i.domain == "verts" ? verts : i.domain == "edges" ? edges : faces).count(i.key) == 1);
    UT_CHECK(i.face.empty() || faces.count(i.face) == 1);
  }
  std::string hash()
  {
    const cd::Result<cd::PropertyBag> out = read(dcc::kComplexContentHashCommand);
    const std::string s = out.ok() ? out->get("hash")->asString().c_str() : "";
    UT_CHECK(s == id_key(content_hash(k())) && s.size() == 32);
    return s;
  }
  std::string face(uint32_t f)
  {
    return id_key(k().face_id(FaceRef(f)));
  }
  dcc::test_access::Opened<Complex<C>> open()
  {
    return dcc::test_access::mutable_complex(r.data(h));
  }
  void move_to(uint32_t v, const d3 &p)
  {
    auto w = open();
    w->verts.template get<"pos">().set(v, p);
  }
};

void show(const Checked &c)
{
  fprintf(stderr, "  validate: %lld faults\n", (long long)c.count);
  for (const Issue &i : c.issues) {
    fprintf(stderr, "    %s %s %s face=%s: %s\n", i.code.c_str(), i.domain.c_str(), i.key.c_str(), i.face.c_str(),
            i.message.c_str());
  }
}

/* checks @p ok, and shows what validate gave if it fails */
void expect(bool ok, const Checked &c)
{
  if (!ok) {
    show(c);
  }
  UT_CHECK(ok);
}

Complex<C> built(test::GridBuilder<C> &g, bool regions = true)
{
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && (!regions || build_regions(k, rr)));
  return k;
}

/* ---- make ---- */

/* Boxes given by two corners each; side s of box b is face 6 b + s. */
struct Arrays {
  std::vector<double> positions;
  std::vector<uint32_t> loops, sizes;

  explicit Arrays(const std::vector<std::pair<d3, d3>> &boxes)
  {
    const uint32_t sides[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (const auto &[lo, hi] : boxes) {
      const uint32_t base = uint32_t(positions.size() / 3);
      for (int i = 0; i < 8; i++) {
        for (int a = 0; a < 3; a++) {
          positions.push_back(((i >> a) & 1) ? hi[a] : lo[a]);
        }
      }
      for (const auto &s : sides) {
        for (const uint32_t v : s) {
          loops.push_back(base + v);
        }
        sizes.push_back(4);
      }
    }
  }
};

template <class T> cd::PropValue bytes_of(const std::vector<T> &v)
{
  return cd::PropValue::ofBytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(v.data()), v.size() * sizeof(T)));
}

/* makes the block with ubertopo.complex.make; the faces' keys in input order */
std::vector<std::string> make(Site &s, const Arrays &a, const char *name = "Box", const char *seed = nullptr)
{
  const cd::CommandDef &d = s.def(dcc::kComplexMakeCommand);
  cd::PropertyBag in = d.newInputs();
  UT_CHECK(in.set("positions", bytes_of(a.positions)).ok() && in.set("loops", bytes_of(a.loops)).ok() &&
           in.set("loopSizes", bytes_of(a.sizes)).ok() && in.set("name", cd::PropValue::ofString(name)).ok());
  if (seed) {
    UT_CHECK(in.set("seed", cd::PropValue::ofString(seed)).ok());
  }
  const cd::Result<cd::PropertyBag> out = s.r.ex.run(s.r.ctx, d, std::move(in));
  UT_CHECK(out.ok());
  std::vector<std::string> keys;
  if (!out.ok()) {
    fprintf(stderr, "  make: %s\n", out.status().message());
    return keys;
  }
  s.h = s.r.lib.find(out->get("complex")->asPointer().owner.block);
  const std::span<const uint8_t> ids = out->get("faceIds")->asBytes();
  for (size_t i = 0; i + 16 <= ids.size(); i += 16) {
    ident::PersistentId id;
    id.hi = dcc::make_detail::get_u64_be(ids.data() + i);
    id.lo = dcc::make_detail::get_u64_be(ids.data() + i + 8);
    keys.push_back(id_key(id));
  }
  return keys;
}

const std::pair<d3, d3> kBox{d3(0, 0, 0), d3(2, 2, 2)};

/* ---- validate ---- */

/* the box that face key @p key belongs to, or -1 */
int box_of(const std::vector<std::string> &keys, const std::string &key)
{
  for (size_t i = 0; i < keys.size(); i++) {
    if (keys[i] == key) {
      return int(i / 6);
    }
  }
  return -1;
}

void test_boxes()
{
  {
    Site s;
    make(s, Arrays({kBox}));
    const Checked c = s.check();
    expect(c.ran && c.valid && c.open == 0 && c.loop_count == 0, c);
  }
  {
    /* crossing: every fault names one face of each box */
    Site s;
    const std::vector<std::string> keys = make(s, Arrays({kBox, {d3(1, 1, 1), d3(3, 3, 3)}}));
    const Checked c = s.check();
    expect(c.count == 6, c); /* three faces of each, each through two of the other's */
    std::set<std::pair<std::string, std::string>> pairs;
    for (const Issue &i : c.issues) {
      expect(i.code == "FaceIntersection" && i.domain == "faces", c);
      expect(i.message == std::string(validate_code_text(ValidateCode::FaceIntersection)) +
                              ". Crossing can't be allowed for a face that bounds a solid. A sheet can cross a solid if it "
                              "is an object of its own.",
             c);
      const int a = box_of(keys, i.key), b = box_of(keys, i.face);
      expect(a >= 0 && b >= 0 && a != b, c);
      pairs.insert({std::min(i.key, i.face), std::max(i.key, i.face)});
    }
    expect(pairs.size() == c.issues.size(), c); /* each pair once */
  }
  {
    /* stacked, touching without a shared face: the top of one, the bottom of the other */
    Site s;
    const std::vector<std::string> keys = make(s, Arrays({kBox, {d3(0.5, 0.5, 2), d3(1.5, 1.5, 3)}}));
    const Checked c = s.check();
    bool found = false;
    for (const Issue &i : c.issues) {
      expect(i.code == "FaceIntersection" && box_of(keys, i.key) != box_of(keys, i.face), c);
      found = found || (i.key == keys[1] && i.face == keys[6]) || (i.key == keys[6] && i.face == keys[1]);
    }
    expect(found, c);
  }
}

void test_sheet_and_wire()
{
  test::GridBuilder<C> g;
  g.face({{{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}}});
  g.face({{{10, 0, 0}, {20, 0, 5}, {20, 10, 5}, {10, 10, 0}}}); /* an open sheet of two faces */
  {
    Site s(built(g));
    const Checked c = s.check();
    expect(c.ran && c.valid, c);
  }
  g.b.wire(test::pid(501), g.v({4, 3, -6}), g.v({4, 3, 6}));
  Site s(built(g));
  uint32_t crossed = NONE;
  s.k().faces.for_each_live([&](uint32_t f) {
    s.k().for_each_loop(FaceRef(f), [&](LoopRef l) {
      s.k().for_each_coedge(l, [&](CoedgeRef c) {
        const d3 p = s.k().pos(s.k().start_vert(c));
        crossed = p[0] == 0 && p[1] == 0 ? f : crossed;
      });
    });
  });
  const Checked c = s.check();
  expect(c.count == 1 && c.issues[0].code == "WireCrossesFace" && c.issues[0].domain == "edges" &&
             c.issues[0].key == id_key(test::pid(501)) && c.issues[0].face == s.face(crossed) &&
             !c.issues[0].message.empty(),
         c);
}

/* the row of the vertex of @p k at @p p */
uint32_t vert_at(const Complex<C> &k, const d3 &p)
{
  uint32_t found = NONE;
  k.verts.for_each_live([&](uint32_t v) {
    const d3 q = k.pos(VertRef(v));
    found = q[0] == p[0] && q[1] == p[1] && q[2] == p[2] ? v : found;
  });
  return found;
}

void test_bent_face()
{
  /* a quad and a triangle; the quad's corner moves out of its plane */
  test::GridBuilder<C> g;
  g.face({{{0, 0, 0}, {256, 0, 0}, {256, 256, 0}, {0, 256, 0}}});
  g.face({{{1000, 0, 0}, {1256, 0, 0}, {1000, 256, 0}}});
  Site s(built(g));
  uint32_t quad = NONE;
  s.k().faces.for_each_live([&](uint32_t f) { quad = s.k().loop_size(s.k().first_loop(FaceRef(f))) == 4 ? f : quad; });
  s.move_to(vert_at(s.k(), d3(1, 1, 0)), d3(1, 1, 0.5));
  for (const bool dirty : {false, true}) {
    s.open()->regions_dirty = dirty;
    const Checked c = s.check();
    expect(c.count == 1 && c.issues[0].code == "NonPlanarFace" && c.issues[0].domain == "faces" &&
               c.issues[0].key == s.face(quad) && c.issues[0].face.empty() && !c.issues[0].message.empty(),
           c);
  }
}

void test_regions()
{
  {
    /* stored regions that are wrong: about no one element */
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {10, 10, 10});
    Site s(built(g));
    s.open()->regions.template get<".id">().set(1, test::pid(31337));
    const Checked c = s.check();
    expect(c.count == 1 && c.issues[0].code == "RegionsStale" && c.issues[0].key.empty() &&
               !c.issues[0].message.empty(),
           c);
  }
  {
    /* out of date, and right on the copy */
    Site s;
    make(s, Arrays({kBox, {d3(5, 0, 0), d3(6, 1, 1)}}));
    move_vertices(s.r, s.h, [](const d3 &p) { return p[0] >= 5 ? d3(p[0] + 1, p[1], p[2]) : p; });
    Checked c = s.check();
    expect(c.valid && s.k().regions_dirty, c);
    /* the block's own regions aren't looked at while they are out of date */
    s.open()->shells.template get<".s.region">().set(1, 999u);
    c = s.check();
    expect(c.valid && s.k().regions_dirty, c);
    s.open()->regions_dirty = false;
    c = s.check();
    expect(!c.valid && c.issues[0].code == "ShellRegion", c);
  }
  {
    /* a fault that needs current regions, so only the copy shows it: a vertex
     * said to be inside a room, and moved out of it */
    test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("sensor")));
    test::gen::sensor_and_wire(m, {0, 0, 0});
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
    Site s(std::move(k));
    UT_CHECK(s.check().valid);
    uint32_t sensor = NONE;
    s.k().verts.for_each_live([&](uint32_t v) {
      const ident::ContainerRef in = s.k().vert_container(VertRef(v));
      sensor = in.kind() == ident::ContainerKind::Region && in.index() != 0 ? v : sensor;
    });
    s.move_to(sensor, d3(100, 100, 100));
    s.open()->regions_dirty = true;
    UT_CHECK(topo::validate(s.k(), ValidateLevel::Global).ok());
    const Checked c = s.check();
    expect(c.count == 1 && c.issues[0].code == "ContainerGeometry" && c.issues[0].domain == "verts" &&
               c.issues[0].key == id_key(s.k().vert_id(VertRef(sensor))) && s.k().regions_dirty,
           c);
  }
  {
    /* past rebuilding: a sheet whose corners lie on the box's walls. The check
     * says so, and still reports where the faces meet */
    test::GridBuilder<C> g;
    g.box({0, 0, 0}, {16, 16, 16});
    g.face({{{16, 8, 8}, {8, 16, 8}, {8, 8, 16}}});
    Site s(built(g, false));
    const Checked c = s.check();
    const bool stale = !c.issues.empty() && c.issues[0].code == "RegionsStale" && c.issues[0].key.empty() &&
                       c.issues[0].message.find("out of date and can't be rebuilt (TouchingShell)") != std::string::npos;
    expect(stale && s.k().regions_dirty, c);
    expect(c.count == 4 && c.issues[3].code == "FaceIntersection", c); /* one for each corner */
    /* which faces bound a solid isn't known, so no message says that crossing could be allowed */
    expect(c.issues[3].message == validate_code_text(ValidateCode::FaceIntersection), c);
  }
}

/* open edges aren't faults: a box without its top, which addFace closes, and the lists' limits */
void test_open()
{
  Site s;
  Arrays a({kBox});
  a.loops.erase(a.loops.begin() + 4, a.loops.begin() + 8);
  a.sizes.pop_back();
  make(s, a);
  Checked c = s.check();
  expect(c.valid && c.open == 4 && c.loop_count == 1 && c.loops.size() == 1 && c.loops[0].size() == 4, c);
  litestl::util::Vector<cd::PropValue> keys;
  for (const std::string &v : c.loops[0]) {
    keys.append(cd::PropValue::ofString(v));
  }
  const cd::Result<cd::PropertyBag> out =
      s.run(dcc::kComplexAddFaceCommand, {{"keys", cd::PropValue::ofList(std::move(keys))}});
  UT_CHECK(out.ok() && !out->get("turned")->asBool());
  c = s.check();
  expect(c.valid && c.open == 0 && c.loop_count == 0, c);
  UT_CHECK(s.r.undo().ok() && s.check().open == 4);

  /* 200 tubes: 400 square ends, of which 100 are listed */
  std::vector<std::pair<d3, d3>> boxes;
  for (int i = 0; i < 200; i++) {
    boxes.push_back({d3(3 * i, 0, 0), d3(3 * i + 2, 2, 2)});
  }
  Arrays many(boxes), tubes({});
  tubes.positions = many.positions;
  for (size_t f = 0; f < many.sizes.size(); f++) {
    if (f % 6 >= 2) {
      tubes.loops.insert(tubes.loops.end(), many.loops.begin() + 4 * f, many.loops.begin() + 4 * f + 4);
      tubes.sizes.push_back(4);
    }
  }
  Site t;
  make(t, tubes);
  c = t.check();
  expect(c.valid && c.open == 1600 && c.loop_count == 400 && c.loops.size() == 100, c);
}

void test_many()
{
  /* 20 quads on end, each crossing 20 others: 400 pairs */
  test::GridBuilder<C> g;
  for (int64_t i = 0; i < 20; i++) {
    const int64_t a = 10 * i + 5;
    g.face({{{a, 0, 0}, {a, 200, 0}, {a, 200, 50}, {a, 0, 50}}});
    g.face({{{0, a, 10}, {200, a, 10}, {200, a, 40}, {0, a, 40}}});
  }
  Site s(built(g, false)); /* one more fault, first in the list, if the regions can't be built */
  const Checked c = s.check();
  const bool stale = !c.issues.empty() && c.issues[0].code == "RegionsStale";
  expect(c.issues.size() == 256 && c.count == 400 + stale && c.issues[255].code == "FaceIntersection", c);
}

constexpr uint32_t kFar = 100000; /* past every row */

/* Links written wrong by hand, with the regions current and out of date. The
 * check ends, reports something, and names only what exists (check_names). */
void test_broken_links()
{
  using K = Complex<C>;
  struct Case {
    const char *code; /* a code expected among the faults */
    std::function<void(K &)> write;
    bool regions = false; /* seen only while the regions are current */
  };
  const std::vector<Case> cases = {
      {"DeadReference", [](K &k) { k.coedges.template get<".c.next">().set(0, kFar); }},
      {"DeadReference", [](K &k) { k.coedges.template get<".c.next">().set(0, NONE); }},
      {"DeadReference", [](K &k) { k.coedges.template get<".c.e">().set(0, kFar); }},
      {"DeadReference", [](K &k) { k.coedges.template get<".c.e">().set(0, NONE); }},
      {"DeadReference", [](K &k) { k.coedges.template get<".c.l">().set(0, kFar); }},
      {"DeadReference", [](K &k) { k.coedges.template get<".c.v">().set(0, NONE); }},
      {"DeadReference", [](K &k) { k.coedges.template get<".c.radial_next">().set(0, kFar); }},
      {"LoopFace", [](K &k) { k.loops.template get<".l.f">().set(0, kFar); }},
      {"LoopFace", [](K &k) { k.loops.template get<".l.next">().set(0, 0u); }},
      {"DeadReference", [](K &k) { k.faces.template get<".f.l">().set(0, kFar); }},
      {"LooplessFace", [](K &k) { k.faces.template get<".f.l">().set(0, NONE); }},
      {"DeadReference", [](K &k) { k.edges.template get<".e.vs">().set(0, {kFar, kFar}); }},
      {"EdgeEndpoints", [](K &k) { k.edges.template get<".e.vs">().set(0, {NONE, NONE}); }},
      {"EdgeCoedge", [](K &k) { k.edges.template get<".e.c">().set(0, NONE); }},
      {"DiskInverse", [](K &k) { k.edges.template get<".e.disk">().set(0, {kFar, kFar, kFar, kFar}); }},
      {"DeadReference", [](K &k) { k.verts.template get<".v.e">().set(0, kFar); }},
      {"DuplicateId", [](K &k) { k.loops.template get<".id">().set(1, k.loops.template get<".id">()[0]); }},
      {"ShellPartition", [](K &k) { k.shells.template get<".s.first">().set(1, kFar); }, true},
      {"ShellPartition", [](K &k) { k.shells.template get<".s.first">().set(1, NONE); }, true},
      {"ShellPartition", [](K &k) { k.faces.sides().template get<".fs.shell_next">().set(0, kFar); }, true},
      {"ShellRegion", [](K &k) { k.shells.template get<".s.region">().set(1, kFar); }, true},
      {"ShellRegion", [](K &k) { k.regions.template get<".r.shell">().set(1, kFar); }, true},
      {"UnboundedRegion", [](K &k) { k.regions.template get<".r.flags">().set(0, uint8_t(0)); }, true},
      {"WedgeInvariant",
       [](K &k) {
         auto two = k.faces.template get<".f.region">()[0];
         std::swap(two[0], two[1]);
         k.faces.template get<".f.region">().set(0, two);
       },
       true},
  };
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {10, 10, 10});
  g.box({10, 0, 0}, {20, 10, 10});
  const Complex<C> whole = built(g);
  for (const Case &x : cases) {
    for (const bool dirty : {false, true}) {
      Complex<C> k = whole;
      x.write(k);
      k.regions_dirty = dirty;
      Site s(std::move(k));
      const Checked c = s.check();
      const bool found = std::any_of(c.issues.begin(), c.issues.end(), [&](const Issue &i) { return i.code == x.code; });
      const bool ok = x.regions && dirty ? c.valid : found;
      if (!ok) {
        fprintf(stderr, "  %s expected, regions %s\n", x.code, dirty ? "out of date" : "current");
      }
      expect(ok, c);
    }
  }
  /* what a row without a key is named by */
  {
    Complex<C> k = whole;
    k.coedges.template get<".c.next">().set(0, kFar);
    const std::string edge = id_key(k.edge_id(k.edge_of(CoedgeRef(0))));
    const std::string face = id_key(k.face_id(k.face_of(CoedgeRef(0))));
    Site s(std::move(k));
    const Checked c = s.check();
    expect(c.issues[0].domain == "edges" && c.issues[0].key == edge && c.issues[0].face == face, c);
  }
  {
    Complex<C> k = whole; /* no edge: the face alone. Neither: nothing */
    k.coedges.template get<".c.e">().set(0, kFar);
    const std::string face = id_key(k.face_id(k.face_of(CoedgeRef(0))));
    Site s(k);
    Checked c = s.check();
    expect(std::any_of(c.issues.begin(), c.issues.end(),
                       [&](const Issue &i) { return i.code == "DeadReference" && i.domain == "faces" && i.key == face; }),
           c);
    k.coedges.template get<".c.l">().set(0, kFar);
    Site t(std::move(k));
    c = t.check();
    expect(std::any_of(c.issues.begin(), c.issues.end(),
                       [&](const Issue &i) { return i.code == "DeadReference" && i.key.empty() && i.face.empty(); }),
           c);
  }
}

/* ---- contentHash ---- */

void test_hash()
{
  const auto add_column = [](Site &s) {
    UT_CHECK(s.run(dcc::kComplexAddColumnCommand, {{"domain", cd::PropValue::ofString("faces")},
                                                    {"name", cd::PropValue::ofString("my.cost")},
                                                    {"type", cd::PropValue::ofString("f32")}})
                 .ok());
  };
  Site s;
  make(s, Arrays({kBox}));
  const std::string hash = s.hash();
  {
    Site again, other, seeded; /* the keys come from the seed, by default the name */
    make(again, Arrays({kBox}));
    make(other, Arrays({kBox}), "Other");
    make(seeded, Arrays({kBox}), "Other", "Box");
    UT_CHECK(again.hash() == hash && other.hash() != hash && seeded.hash() == hash);
  }
  /* a column, and undo */
  add_column(s);
  UT_CHECK(s.hash() != hash);
  UT_CHECK(s.r.undo().ok() && s.hash() == hash);

  /* moved, and moved back by hand: only the regions' flag differs */
  const auto up = [](const d3 &p) { return d3(p[0], p[1], p[2] + 1); };
  const auto down = [](const d3 &p) { return d3(p[0], p[1], p[2] - 1); };
  move_vertices(s.r, s.h, up);
  const std::string moved = s.hash();
  move_vertices(s.r, s.h, down);
  const std::string back = s.hash();
  UT_CHECK(moved != hash && back != hash && back != moved);
  UT_CHECK(s.r.undo().ok() && s.hash() == moved && s.r.undo().ok() && s.hash() == hash);

  /* -0 for 0 */
  {
    Arrays a({kBox});
    a.positions[0] = -0.0;
    Site z;
    make(z, a);
    UT_CHECK(z.hash() != hash);
  }
  /* Solid, then Unknown: the column stays */
  const ident::PersistentId side = s.k().face_id(FaceRef(0));
  const int in = s.k().region(FaceRef(0), 0).i == 0 ? 1 : 0;
  UT_CHECK(s.r.run_occupancy(s.h, side, in, topo::Occupancy::Solid).ok());
  UT_CHECK(s.hash() != hash);
  UT_CHECK(s.r.run_occupancy(s.h, side, in, topo::Occupancy::Unknown).ok());
  UT_CHECK(s.hash() != hash);
}

void test_hash_saved()
{
  Site s;
  make(s, Arrays({kBox}));
  move_vertices(s.r, s.h, [](const d3 &p) { return d3(p[0], p[1], p[2] + 1); }); /* out of date, and saved so */
  const std::string hash = s.hash();
  cd::Result<litestl::util::Vector<uint8_t>> file = cd::saveLibrary(s.r.lib);
  UT_CHECK(file.ok());
  if (!file.ok()) {
    return;
  }
  Site t;
  cd::Library lib{&t.r.rt};
  UT_CHECK(cd::detail::loadLibrary(lib, std::span<const uint8_t>(file->data(), file->size()), {}).ok());
  int found = 0;
  lib.forEach([&](cd::BlockHandle b, const cd::Datablock &blk) {
    if (blk.type() == dcc::complex_type<C>() && std::string(blk.name().c_str()) == "Box") {
      found++;
      cd::Context ctx{&t.r.rt, &lib, cd::PointerRef()};
      const cd::CommandDef &d = t.def(dcc::kComplexContentHashCommand);
      cd::PropertyBag in = d.newInputs();
      UT_CHECK(in.set("block", block_ptr(lib, b)).ok());
      const cd::Result<cd::PropertyBag> out = t.r.ex.run(ctx, d, std::move(in));
      UT_CHECK(out.ok() && std::string(out->get("hash")->asString().c_str()) == hash);
    }
  });
  UT_CHECK(found == 1);
}

/* a block that isn't there, or isn't given */
void test_refusals()
{
  Site s;
  for (const char *id : {dcc::kComplexValidateCommand, dcc::kComplexContentHashCommand}) {
    const cd::CommandDef &d = s.def(id);
    const cd::Result<cd::PropertyBag> out = s.r.ex.run(s.r.ctx, d, d.newInputs());
    UT_CHECK(!out.ok());
    UT_CHECK(described(s.r.rt, id, true));
  }
}

} // namespace

int main()
{
  test_boxes();
  test_sheet_and_wire();
  test_bent_face();
  test_regions();
  test_open();
  test_many();
  test_broken_links();
  test_hash();
  test_hash_saved();
  test_refusals();
  return ut_test_end();
}
