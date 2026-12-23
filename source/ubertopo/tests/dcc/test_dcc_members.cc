/* The live members of a held complex (forgedcc plan 2026-12-22-script-geometry
 * §3.3, stage 1), read through the datapath:
 *
 * - a box: each face's `key`, `loopSizes` [4], and `vertKeys` and `edgeKeys` in
 *   loop order, against a walk of the complex; 12 edges, each with two
 *   `vertKeys` and two `faceKeys`; three `edgeKeys` at each vertex;
 *   `edges[i]` gives edge IDs, not vertex IDs;
 * - a face with a hole, stored outer first and stored hole first: `loopSizes`
 *   puts the outer loop first either way, and `edgeKeys` parallels `vertKeys`;
 * - an edge of three faces: `faceKeys` has three, in radial order;
 * - `faces[key]` finds the face; an unknown key is NotFound;
 * - `name` is the block's; `origin` is the frame's; `version` moves after a `weight` write, a `co`
 *   write, and each undo and redo;
 * - a barrier that adds a column, and its undo: `version` and the content
 *   hash go back to their values before the add. */

#include "dcc_rig.h"

#include "coredcc/api/resolve.h"
#include "coredcc/api/struct.h"
#include "coredcc/command/set_property.h"

#include <set>
#include <string>
#include <vector>

namespace {

using dcc::id_key;

/* A vertical fin on the box [0, 4]^3's top front edge, from (0,0,4) to (4,0,4):
 * that edge then has three faces. */
Complex<C> fin_complex()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {4, 4, 4});
  g.face({{{0, 0, 4}, {4, 0, 4}, {4, 0, 8}, {0, 0, 8}}});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  return k;
}

/* Two sheet faces with a triangular hole each: the first stored outer loop
 * first, the second (at z = 10) hole first. */
Complex<C> hole_complex()
{
  test::GridBuilder<C> g;
  for (const int64_t z : {0, 10}) {
    const std::vector<test::I3> outer = {{0, 0, z}, {8, 0, z}, {8, 8, z}, {0, 8, z}};
    const std::vector<test::I3> hole = {{2, 2, z}, {4, 6, z}, {6, 2, z}}; /* wound against the outer loop */
    if (z == 0) {
      g.face({outer, hole});
    }
    else {
      g.face({hole, outer});
    }
  }
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  return k;
}

/* Adds the vertex column `mtest`: a barrier transaction of its own. */
struct AddColumn : TestEdit<AddColumn> {
  static constexpr const char *kLabel = "ut.addColumn";
  cd::Status body(dcc::EditSession<C> &s, cd::Context &)
  {
    const std::vector<ColumnEdit> edits = {ColumnEdit::add<litestl::attr::Column<float>>(Grp::Verts, "mtest", 1.5f)};
    return s.edit_columns(edits);
  }
  static cd::lbt::Struct<AddColumn> *defineBindings()
  {
    auto *st = new cd::lbt::Struct<AddColumn>("ut::AddColumn", sizeof(AddColumn));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* The rig, with a datapath root whose pointers `a`, `fin` and `hole` name its
 * box and two more complexes. */
struct Doc {
  Rig r;
  cd::BlockHandle fin, hole;
  std::unique_ptr<cd::Context> ctx;
  const cd::CommandDef *add_column = nullptr;

  Doc()
  {
    fin = add_block("Fin", fin_complex());
    Complex<C> hk = hole_complex();
    hk.frame.origin = {100, 200, 300};
    hole = add_block("Hole", std::move(hk));
    cd::ApiRegistry &reg = r.rt.ext<cd::ApiRegistry>();
    cd::ApiStruct root("ut.MembersRoot");
    for (const auto &[name, h] : std::vector<std::pair<const char *, cd::BlockHandle>>{{"a", r.a}, {"fin", fin}, {"hole", hole}}) {
      cd::PointerAccessor p;
      p.get = [h](const cd::PointerRef &, cd::Context &c) { return dcc::complex_ref(*c.library(), h); };
      root.addPointer(cd::PropertyDef::pointerProp(name, cd::StructId::of(dcc::kComplexStruct)), std::move(p));
    }
    UT_CHECK(reg.add(std::move(root)).ok());
    static int unused = 0;
    UT_CHECK(reg.addRuntimeOwner("ut.membersRoot", cd::StructId::of("ut.MembersRoot"), []() {
                  return static_cast<void *>(&unused);
                }).ok());
    ctx = std::make_unique<cd::Context>(&r.rt, &r.lib, reg.runtimeOwner("ut.membersRoot"));
    ctx->setExecutor(&r.ex);
    add_column = *cd::addNativeCommand<AddColumn>(
        r.rt, cd::CommandDef("ut.addColumn").input(cd::PropertyDef::pointerProp("block", cd::StructId())));
  }

  cd::BlockHandle add_block(const char *name, Complex<C> k)
  {
    k.faces.group().template ensure<litestl::attr::Column<float>>(dcc::kFaceWeightColumn, 0.0f);
    cd::Result<cd::BlockHandle> h = dcc::create_complex_block<C>(r.lib, name, std::move(k));
    UT_CHECK(h.ok());
    r.lib.setFlag(*h, cd::BlockFlags::Root, true);
    return *h;
  }
  const Complex<C> &k(cd::BlockHandle h)
  {
    return r.data(h).complex();
  }

  cd::PropValue get(const std::string &path)
  {
    cd::Result<cd::PropValue> v = cd::getValue(*ctx, path);
    UT_CHECK(v.ok());
    if (!v.ok()) {
      fprintf(stderr, "  %s: %s\n", path.c_str(), v.status().message());
      return cd::PropValue();
    }
    return *v;
  }
  std::vector<std::string> strings(const std::string &path)
  {
    const cd::PropValue v = get(path);
    std::vector<std::string> out;
    for (size_t i = 0; i < v.listSize(); i++) {
      out.push_back(v.listItem(i).asString().c_str());
    }
    return out;
  }
  std::vector<int64_t> ints(const std::string &path)
  {
    const cd::PropValue v = get(path);
    std::vector<int64_t> out;
    for (size_t i = 0; i < v.listSize(); i++) {
      out.push_back(v.listItem(i).asInt());
    }
    return out;
  }
  std::string str(const std::string &path)
  {
    return get(path).asString().c_str();
  }
  int64_t version(const char *blk)
  {
    return get(std::string(blk) + ".version").asInt();
  }
  int64_t length(cd::BlockHandle h, const char *collection)
  {
    const cd::ApiMember *m =
        r.rt.ext<cd::ApiRegistry>().findMember(cd::StructId::of(dcc::kComplexStruct), collection);
    UT_CHECK(m != nullptr);
    return m ? m->collection().length(dcc::complex_ref(r.lib, h), *ctx) : -1;
  }
};

std::string elem(const char *blk, const char *coll, ident::PersistentId id)
{
  return std::string(blk) + "." + coll + "[\"" + id_key(id) + "\"]";
}

/* The keys of a face's corners and edges, walked in C++, loop by loop in
 * stored order. */
struct Walked {
  std::vector<std::vector<std::string>> verts, edges;
};
Walked walk_face(const Complex<C> &k, FaceRef f)
{
  Walked w;
  k.for_each_loop(f, [&](LoopRef l) {
    w.verts.emplace_back();
    w.edges.emplace_back();
    k.for_each_coedge(l, [&](CoedgeRef c) {
      w.verts.back().push_back(id_key(k.vert_id(k.start_vert(c))));
      w.edges.back().push_back(id_key(k.edge_id(k.edge_of(c))));
    });
  });
  return w;
}

/* Every edgeKeys[i] joins vertKeys[i] to the next corner of its loop. */
void check_parallel(Doc &d, const char *blk, const std::string &face)
{
  const std::vector<int64_t> sizes = d.ints(face + ".loopSizes");
  const std::vector<std::string> vk = d.strings(face + ".vertKeys"), ek = d.strings(face + ".edgeKeys");
  UT_CHECK(vk.size() == ek.size());
  size_t base = 0;
  for (const int64_t n : sizes) {
    for (size_t i = 0; i < size_t(n) && base + i < ek.size(); i++) {
      const std::string a = vk[base + i], b = vk[base + (i + 1) % size_t(n)];
      const std::vector<std::string> ends = d.strings(std::string(blk) + ".edges[\"" + ek[base + i] + "\"].vertKeys");
      UT_CHECK(ends.size() == 2 && std::set<std::string>(ends.begin(), ends.end()) == std::set<std::string>({a, b}));
    }
    base += size_t(n);
  }
  UT_CHECK(base == vk.size());
}

void test_box()
{
  Doc d;
  const Complex<C> &k = d.k(d.r.a);
  UT_CHECK(d.length(d.r.a, "faces") == 6 && d.length(d.r.a, "edges") == 12 && d.length(d.r.a, "verts") == 8);
  k.faces.for_each_live([&](uint32_t f) {
    const std::string p = elem("a", "faces", k.face_id(FaceRef(f)));
    UT_CHECK(d.str(p + ".key") == id_key(k.face_id(FaceRef(f))));
    UT_CHECK(d.ints(p + ".loopSizes") == std::vector<int64_t>({4}));
    const Walked w = walk_face(k, FaceRef(f));
    UT_CHECK(d.strings(p + ".vertKeys") == w.verts[0]);
    UT_CHECK(d.strings(p + ".edgeKeys") == w.edges[0]);
    check_parallel(d, "a", p);
  });
  k.edges.for_each_live([&](uint32_t e) {
    const std::string p = elem("a", "edges", k.edge_id(EdgeRef(e)));
    UT_CHECK(d.str(p + ".key") == id_key(k.edge_id(EdgeRef(e))));
    const auto vs = k.edge_verts(EdgeRef(e));
    UT_CHECK(d.strings(p + ".vertKeys") == std::vector<std::string>({id_key(k.vert_id(vs[0])), id_key(k.vert_id(vs[1]))}));
    UT_CHECK(d.strings(p + ".faceKeys").size() == 2);
  });
  k.verts.for_each_live([&](uint32_t v) {
    const std::string p = elem("a", "verts", k.vert_id(VertRef(v)));
    std::vector<std::string> want;
    k.for_each_edge_at(VertRef(v), [&](EdgeRef e) { want.push_back(id_key(k.edge_id(e))); });
    UT_CHECK(want.size() == 3 && d.strings(p + ".edgeKeys") == want);
  });
  /* edges[i] by index reads edge IDs */
  std::set<std::string> by_index;
  for (int i = 0; i < 12; i++) {
    const std::string key = d.str("a.edges[" + std::to_string(i) + "].key");
    ident::PersistentId id;
    UT_CHECK(dcc::parse_id_key(key, &id) && d.r.data(d.r.a).editor().find_id(Grp::Edges, id).count == 1);
    UT_CHECK(d.r.data(d.r.a).editor().find_id(Grp::Verts, id).count == 0);
    by_index.insert(key);
  }
  UT_CHECK(by_index.size() == 12);
  /* faces[key] finds the face; an unknown key is NotFound */
  const ident::PersistentId f0 = k.face_id(FaceRef(dcc::datapath_detail::nth_live(k, Grp::Faces, 0)));
  UT_CHECK(d.str(elem("a", "faces", f0) + ".key") == id_key(f0));
  for (const char *coll : {"faces", "edges", "verts"}) {
    UT_CHECK(cd::getValue(*d.ctx, elem("a", coll, ident::PersistentId{1, 2}) + ".key").status().code() ==
             cd::StatusCode::NotFound);
  }
  /* an edge's key isn't a face's */
  const ident::PersistentId e0 = k.edge_id(EdgeRef(dcc::datapath_detail::nth_live(k, Grp::Edges, 0)));
  UT_CHECK(cd::getValue(*d.ctx, elem("a", "faces", e0) + ".key").status().code() == cd::StatusCode::NotFound);
}

void test_holes()
{
  Doc d;
  const Complex<C> &k = d.k(d.hole);
  int stored_hole_first = 0;
  k.faces.for_each_live([&](uint32_t f) {
    const std::string p = elem("hole", "faces", k.face_id(FaceRef(f)));
    const Walked w = walk_face(k, FaceRef(f));
    UT_CHECK(w.verts.size() == 2);
    const bool hole_first = w.verts.size() == 2 && w.verts[0].size() == 3;
    stored_hole_first += hole_first;
    /* the outer loop (4 corners) first, whichever is stored first */
    UT_CHECK(d.ints(p + ".loopSizes") == std::vector<int64_t>({4, 3}));
    std::vector<std::string> want_v, want_e;
    for (const size_t l : hole_first ? std::vector<size_t>{1, 0} : std::vector<size_t>{0, 1}) {
      want_v.insert(want_v.end(), w.verts[l].begin(), w.verts[l].end());
      want_e.insert(want_e.end(), w.edges[l].begin(), w.edges[l].end());
    }
    UT_CHECK(d.strings(p + ".vertKeys") == want_v);
    UT_CHECK(d.strings(p + ".edgeKeys") == want_e);
    check_parallel(d, "hole", p);
  });
  /* the fixture really stores one face's hole first */
  UT_CHECK(stored_hole_first == 1);
  /* the block's name */
  UT_CHECK(d.str("hole.name") == "Hole" && d.str("a.name") == "A");
  /* the frame's origin */
  const cd::PropValue o = d.get("hole.origin");
  UT_CHECK(o.component(0) == 100 && o.component(1) == 200 && o.component(2) == 300);
  const cd::PropValue o0 = d.get("a.origin");
  UT_CHECK(o0.component(0) == 0 && o0.component(1) == 0 && o0.component(2) == 0);
}

void test_three_faces()
{
  Doc d;
  const Complex<C> &k = d.k(d.fin);
  int found = 0;
  k.edges.for_each_live([&](uint32_t e) {
    std::vector<std::string> want;
    k.for_each_radial(EdgeRef(e), [&](CoedgeRef c) { want.push_back(id_key(k.face_id(k.face_of(c)))); });
    const std::vector<std::string> got = d.strings(elem("fin", "edges", k.edge_id(EdgeRef(e))) + ".faceKeys");
    UT_CHECK(got == want);
    found += got.size() == 3;
  });
  UT_CHECK(found == 1);
}

void test_version()
{
  Doc d;
  const Complex<C> &k = d.k(d.r.a);
  const int64_t v0 = d.version("a");
  UT_CHECK(v0 == int64_t(k.version()));
  /* a weight write */
  const ident::PersistentId f0 = k.face_id(FaceRef(dcc::datapath_detail::nth_live(k, Grp::Faces, 0)));
  UT_CHECK(cd::setValueUndo(*d.ctx, elem("a", "faces", f0) + ".weight", cd::PropValue::ofFloat(2)).ok());
  const int64_t v1 = d.version("a");
  UT_CHECK(v1 > v0);
  /* a co write, on a free vertex */
  UT_CHECK(d.r.run(d.r.add, d.r.a, 900).ok());
  const int64_t v2 = d.version("a");
  UT_CHECK(v2 > v1);
  const ident::PersistentId fv =
      k.vert_id(VertRef(dcc::datapath_detail::nth_live(k, Grp::Verts, int64_t(k.verts.live_count()) - 1)));
  const double c[3] = {30, 1, 1};
  UT_CHECK(cd::setValueUndo(*d.ctx, elem("a", "verts", fv) + ".co",
                            cd::PropValue::ofComponents(cd::valueTypeFor(cd::PropKind::Vec3), c))
               .ok());
  const int64_t v3 = d.version("a");
  UT_CHECK(v3 > v2);
  /* undo moves it too: an undo rewrites the rows it captured, which takes a
   * new stamp (only a barrier's undo puts the old stamps back) */
  std::set<int64_t> seen = {v0, v1, v2, v3};
  for (int i = 0; i < 3; i++) {
    UT_CHECK(d.r.ex.undo(d.r.ctx).ok());
    const int64_t v = d.version("a");
    UT_CHECK(seen.count(v) == 0);
    seen.insert(v);
  }
  UT_CHECK(d.r.ex.redo(d.r.ctx).ok() && seen.count(d.version("a")) == 0);
}

void test_barrier_undo()
{
  Doc d;
  const Complex<C> &k = d.k(d.r.a);
  /* a value write first, so the barrier isn't the first step */
  const ident::PersistentId f0 = k.face_id(FaceRef(dcc::datapath_detail::nth_live(k, Grp::Faces, 0)));
  UT_CHECK(cd::setValueUndo(*d.ctx, elem("a", "faces", f0) + ".weight", cd::PropValue::ofFloat(3)).ok());
  const int64_t v0 = d.version("a");
  const ident::PersistentId h0 = content_hash(k);
  cd::PropertyBag in = d.add_column->newInputs();
  UT_CHECK(in.set("block", block_ptr(d.r.lib, d.r.a)).ok());
  const cd::Status s = d.r.ex.run(d.r.ctx, *d.add_column, std::move(in)).status();
  UT_CHECK(s.ok());
  if (!s.ok()) {
    fprintf(stderr, "  ut.addColumn: %s\n", s.message());
  }
  UT_CHECK(k.verts.group().find_any("mtest") != nullptr);
  const int64_t v1 = d.version("a");
  UT_CHECK(v1 > v0 && content_hash(k) != h0);
  UT_CHECK(d.r.ex.undo(d.r.ctx).ok());
  UT_CHECK(k.verts.group().find_any("mtest") == nullptr);
  UT_CHECK(d.version("a") == v0 && content_hash(k) == h0);
  UT_CHECK(d.r.ex.redo(d.r.ctx).ok() && k.verts.group().find_any("mtest") != nullptr);
  UT_CHECK(d.version("a") > v0);
}

} // namespace

int main()
{
  register_column_types();
  test_box();
  test_holes();
  test_three_faces();
  test_version();
  test_barrier_undo();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
