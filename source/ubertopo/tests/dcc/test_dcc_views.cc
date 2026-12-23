/* The topology view's columns (forgedcc plan 2026-12-22-script-geometry §3.4,
 * stage 2), against the complex's own columns:
 *
 * - a box, and a complex with dead rows (a face and a vertex killed first):
 *   every column's bytes, row by row, decoded and compared with the live
 *   columns; the row counts include dead rows;
 * - through the datapath (`a.topology.<member>`): the same bytes, `version`,
 *   and the row counts;
 * - `faceOuterLoop` names the outer loop of a face stored hole first;
 * - a column over the cap gives nothing, with a cap small enough for a box;
 *   an unknown name gives nothing. */

#include "dcc_rig.h"

#include "ubertopo/dcc/complex_views.h"

#include "coredcc/api/resolve.h"

#include <cstring>
#include <string>
#include <vector>

namespace {

namespace vd = dcc::views_detail;

uint32_t u32_at(const std::vector<uint8_t> &b, size_t o)
{
  return uint32_t(b[o]) | uint32_t(b[o + 1]) << 8 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 3]) << 24;
}
double f64_at(const std::vector<uint8_t> &b, size_t o)
{
  uint64_t bits = 0;
  for (int i = 0; i < 8; i++) {
    bits |= uint64_t(b[o + size_t(i)]) << (8 * i);
  }
  double d;
  std::memcpy(&d, &bits, 8);
  return d;
}
ident::PersistentId id_at(const std::vector<uint8_t> &b, size_t o)
{
  ident::PersistentId id;
  for (int i = 0; i < 8; i++) {
    id.hi = (id.hi << 8) | b[o + size_t(i)];
    id.lo = (id.lo << 8) | b[o + 8 + size_t(i)];
  }
  return id;
}

std::vector<uint8_t> column(const Complex<C> &k, const char *name)
{
  const auto c = dcc::topology_column(k, name, cd::kBytesMaxSize);
  UT_CHECK(c.has_value());
  return c ? *c : std::vector<uint8_t>();
}

/* Every column, decoded, against the complex's columns. */
void check_columns(const Complex<C> &k)
{
  const uint32_t nv = k.verts.capacity(), ne = k.edges.capacity(), nc = k.coedges.capacity(),
                 nl = k.loops.capacity(), nf = k.faces.capacity();
  for (const vd::Column &c : vd::columns()) {
    const std::vector<uint8_t> b = column(k, c.name);
    UT_CHECK(b.size() == size_t(vd::rows(k, c.rows)) * c.bytes);
  }
  {
    const auto live = column(k, "vertLive"), e = column(k, "vertEdge"), p = column(k, "vertPositions"),
               ids = column(k, "vertIds");
    for (uint32_t r = 0; r < nv; r++) {
      UT_CHECK(live[r] == (k.verts.live(r) ? 1 : 0));
      UT_CHECK(u32_at(e, 4 * r) == k.verts.template get<".v.e">()[r]);
      for (int i = 0; i < 3; i++) {
        UT_CHECK(f64_at(p, 24 * r + 8 * size_t(i)) == k.verts.template get<"pos">()[r][i]);
      }
      UT_CHECK(id_at(ids, 16 * r) == k.verts.template get<".id">()[r]);
    }
  }
  {
    const auto live = column(k, "edgeLive"), vs = column(k, "edgeVerts"), disk = column(k, "edgeDisk"),
               c = column(k, "edgeCoedge"), ids = column(k, "edgeIds");
    for (uint32_t r = 0; r < ne; r++) {
      UT_CHECK(live[r] == (k.edges.live(r) ? 1 : 0));
      for (int i = 0; i < 2; i++) {
        UT_CHECK(u32_at(vs, 8 * r + 4 * size_t(i)) == k.edges.get<".e.vs">()[r][size_t(i)]);
      }
      for (int i = 0; i < 4; i++) {
        UT_CHECK(u32_at(disk, 16 * r + 4 * size_t(i)) == k.edges.get<".e.disk">()[r][size_t(i)]);
      }
      UT_CHECK(u32_at(c, 4 * r) == k.edges.get<".e.c">()[r]);
      UT_CHECK(id_at(ids, 16 * r) == k.edges.get<".id">()[r]);
    }
  }
  {
    const auto live = column(k, "coedgeLive"), flags = column(k, "coedgeFlags");
    const std::pair<const char *, uint32_t (*)(const Complex<C> &, uint32_t)> links[] = {
        {"coedgeEdge", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.e">()[r]; }},
        {"coedgeVert", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.v">()[r]; }},
        {"coedgeLoop", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.l">()[r]; }},
        {"coedgeNext", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.next">()[r]; }},
        {"coedgePrev", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.prev">()[r]; }},
        {"coedgeRadialNext", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.radial_next">()[r]; }},
        {"coedgeRadialPrev", [](const Complex<C> &k, uint32_t r) { return k.coedges.get<".c.radial_prev">()[r]; }},
    };
    for (const auto &[name, get] : links) {
      const auto b = column(k, name);
      for (uint32_t r = 0; r < nc; r++) {
        UT_CHECK(u32_at(b, 4 * r) == get(k, r));
      }
    }
    for (uint32_t r = 0; r < nc; r++) {
      UT_CHECK(live[r] == (k.coedges.live(r) ? 1 : 0));
      UT_CHECK(flags[r] == k.coedges.get<".c.flags">()[r]);
    }
  }
  {
    const auto live = column(k, "loopLive"), c = column(k, "loopCoedge"), f = column(k, "loopFace"),
               next = column(k, "loopNext"), size = column(k, "loopSize"), ids = column(k, "loopIds");
    for (uint32_t r = 0; r < nl; r++) {
      UT_CHECK(live[r] == (k.loops.live(r) ? 1 : 0));
      UT_CHECK(u32_at(c, 4 * r) == k.loops.get<".l.c">()[r]);
      UT_CHECK(u32_at(f, 4 * r) == k.loops.get<".l.f">()[r]);
      UT_CHECK(u32_at(next, 4 * r) == k.loops.get<".l.next">()[r]);
      UT_CHECK(u32_at(size, 4 * r) == k.loops.get<".l.size">()[r]);
      UT_CHECK(id_at(ids, 16 * r) == k.loops.get<".id">()[r]);
    }
  }
  {
    const auto live = column(k, "faceLive"), l = column(k, "faceLoop"), outer = column(k, "faceOuterLoop"),
               region = column(k, "faceRegion"), shell = column(k, "faceShell"), sn = column(k, "faceShellNext"),
               flags = column(k, "faceFlags"), ids = column(k, "faceIds");
    for (uint32_t r = 0; r < nf; r++) {
      UT_CHECK(live[r] == (k.faces.live(r) ? 1 : 0));
      UT_CHECK(u32_at(l, 4 * r) == k.faces.get<".f.l">()[r]);
      const uint32_t want_outer = k.faces.live(r) ? dcc::members_detail::loops_outer_first(k, FaceRef(r))[0].i : NONE;
      UT_CHECK(u32_at(outer, 4 * r) == want_outer);
      for (uint32_t s = 0; s < 2; s++) {
        UT_CHECK(u32_at(region, 8 * r + 4 * s) == k.faces.get<".f.region">()[r][s]);
        UT_CHECK(u32_at(shell, 8 * r + 4 * s) == k.faces.get<".f.shell">()[r][s]);
        UT_CHECK(u32_at(sn, 8 * r + 4 * s) == k.faces.sides().get<".fs.shell_next">()[face_side_index(FaceRef(r), s)]);
      }
      UT_CHECK(flags[r] == k.faces.get<".f.flags">()[r]);
      UT_CHECK(id_at(ids, 16 * r) == k.faces.get<".id">()[r]);
    }
  }
}

/* The datapath: `a.topology.*` gives what topology_column gives. */
struct Dp {
  Rig r;
  std::unique_ptr<cd::Context> ctx;
  Dp()
  {
    cd::ApiRegistry &reg = r.rt.ext<cd::ApiRegistry>();
    cd::ApiStruct root("ut.ViewsRoot");
    cd::PointerAccessor p;
    const cd::BlockHandle h = r.a;
    p.get = [h](const cd::PointerRef &, cd::Context &c) { return dcc::complex_ref(*c.library(), h); };
    root.addPointer(cd::PropertyDef::pointerProp("a", cd::StructId::of(dcc::kComplexStruct)), std::move(p));
    UT_CHECK(reg.add(std::move(root)).ok());
    static int unused = 0;
    UT_CHECK(reg.addRuntimeOwner("ut.viewsRoot", cd::StructId::of("ut.ViewsRoot"), []() {
                  return static_cast<void *>(&unused);
                }).ok());
    ctx = std::make_unique<cd::Context>(&r.rt, &r.lib, reg.runtimeOwner("ut.viewsRoot"));
    ctx->setExecutor(&r.ex);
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
};

void test_box()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box());
  check_columns(fx.k);
  UT_CHECK(fx.k.verts.capacity() == 8 && fx.k.edges.capacity() == 12 && fx.k.faces.capacity() == 6);
}

void test_dead_rows()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const FaceRef top = fx.face_with({{0, 0, 4}, {4, 0, 4}, {4, 4, 4}, {0, 4, 4}});
  UT_CHECK(bool(top));
  EXPECT_EDIT(ed, ed.kill_face(top), EditCode::Ok);
  /* a free vertex, then killed: a dead vertex row */
  VertRef free_v;
  EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({20, 0, 0}), test::pid(91), &free_v), EditCode::Ok);
  EXPECT_EDIT(ed, ed.kill_vertex(free_v), EditCode::Ok);
  UT_CHECK(fx.k.faces.live_count() == 5 && fx.k.faces.capacity() == 6);
  UT_CHECK(fx.k.verts.capacity() > fx.k.verts.live_count());
  check_columns(fx.k);
  const auto live = column(fx.k, "faceLive");
  UT_CHECK(live.size() == 6 && live[top.i] == 0);
}

void test_outer_loop()
{
  test::GridBuilder<C> g;
  const std::vector<test::I3> outer = {{0, 0, 0}, {8, 0, 0}, {8, 8, 0}, {0, 8, 0}};
  const std::vector<test::I3> hole = {{2, 2, 0}, {4, 6, 0}, {6, 2, 0}};
  g.face({hole, outer});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  check_columns(k);
  const auto outer_col = column(k, "faceOuterLoop"), first = column(k, "faceLoop");
  const uint32_t ol = u32_at(outer_col, 0);
  UT_CHECK(ol != u32_at(first, 0)); /* the hole is stored first */
  UT_CHECK(k.loop_size(LoopRef(ol)) == 4);
}

void test_datapath()
{
  Dp d;
  const Complex<C> &k = d.r.data(d.r.a).complex();
  UT_CHECK(d.get("a.topology.version").asInt() == int64_t(k.version()));
  UT_CHECK(d.get("a.topology.version").asInt() == d.get("a.version").asInt());
  UT_CHECK(d.get("a.topology.vertRows").asInt() == int64_t(k.verts.capacity()));
  UT_CHECK(d.get("a.topology.edgeRows").asInt() == int64_t(k.edges.capacity()));
  UT_CHECK(d.get("a.topology.coedgeRows").asInt() == int64_t(k.coedges.capacity()));
  UT_CHECK(d.get("a.topology.loopRows").asInt() == int64_t(k.loops.capacity()));
  UT_CHECK(d.get("a.topology.faceRows").asInt() == int64_t(k.faces.capacity()));
  for (const vd::Column &c : vd::columns()) {
    const cd::PropValue v = d.get(std::string("a.topology.") + c.name);
    const std::vector<uint8_t> want = column(k, c.name);
    const std::span<const uint8_t> got = v.asBytes();
    UT_CHECK(got.size() == want.size() && std::equal(got.begin(), got.end(), want.begin()));
  }
}

void test_cap()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box());
  /* 8 vertices of 24 bytes: 192 */
  UT_CHECK(dcc::topology_column(fx.k, "vertPositions", 192).has_value());
  UT_CHECK(!dcc::topology_column(fx.k, "vertPositions", 191).has_value());
  UT_CHECK(dcc::topology_column(fx.k, "vertLive", 191).has_value());
  UT_CHECK(!dcc::topology_column(fx.k, "noSuchColumn", cd::kBytesMaxSize).has_value());
}

} // namespace

int main()
{
  register_column_types();
  test_box();
  test_dead_rows();
  test_outer_loop();
  test_datapath();
  test_cap();
  UT_CHECK(live_commands().empty());
  return ut_test_end();
}
