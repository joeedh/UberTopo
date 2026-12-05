/* Container checks (plan 2026-11-24-bvh W4b): ContainerGeometry of vertices and
 * wires in regions and faces, against an exact oracle on the integers.
 *  - random prisms (concave, holed, sheared) outdoors or in a room, with a
 *    concave sheet in the plane of their roof: points in the planes of caps
 *    but beside them, in holes, on faces, edges and corners;
 *  - without a filter, with one, and with grids whose cells are so small that
 *    faces are entered by triangles, or so large that they all share cells;
 *  - caps that have no T(f). Curved edges are in test_face_skeleton. */

#include <algorithm>
#include <set>
#include <vector>

#include "support/prisms.h"
#include "support/region0_check.h"
#include "support/splitmix64.h"
#include "support/topo_fixtures.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/topo/validate.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::prisms;
using litestl::test::SplitMix64;
using test::I3;

namespace {

/* one grid unit of test::pt<C>() in doubles */
template <geom::CoordType C> double unit()
{
  return geom::CoordTraits<C>::to_double(test::pt<C>({1, 0, 0})[0]);
}

/* a prism, its sheet, and the room around both */
struct Scene {
  Prism p, sheet, room;
  bool has_room = false;

  bool on_sheet(int64_t x, int64_t y, int64_t z) const
  {
    return z == p.h && locate(sheet, 4 * x, 4 * y, 0) < 0;
  }
  /* 0: outside, 1: in the room, 2: in the prism, -1: on a face */
  int region(int64_t x, int64_t y, int64_t z) const
  {
    const int in_room = has_room ? locate(room, 4 * x, 4 * y, 4 * (z + 6)) : 0;
    const int in = locate(p, 4 * x, 4 * y, 4 * z);
    return in < 0 || in_room < 0 || on_sheet(x, y, z) ? -1 : in > 0 ? 2 : in_room;
  }
  /* on face i of add_prism(p), boundary included */
  bool on_face(size_t i, int64_t x, int64_t y, int64_t z) const
  {
    for (const auto &l : p.loops) {
      if (i < l.size()) {
        const UV a = l[i], b = l[(i + 1) % l.size()];
        return (b[0] - a[0]) * (y - a[1]) == (b[1] - a[1]) * (x - a[0]) && std::min(a[0], b[0]) <= x &&
               x <= std::max(a[0], b[0]) && std::min(a[1], b[1]) <= y && y <= std::max(a[1], b[1]) && 0 <= z && z <= p.h;
      }
      i -= l.size();
    }
    return z == (i == 0 ? p.h : 0) && locate(p, 4 * x, 4 * y, 0) < 0;
  }
};

Scene random_scene(SplitMix64 &r, int64_t offset)
{
  Scene s;
  s.p = random_prism(r, offset);
  s.sheet = s.p;
  s.sheet.loops = {star(r, int(r.range(5, 8)), 50, 0, 6, 14)};
  s.has_room = r.below(2) != 0;
  s.room = s.p;
  s.room.loops = {{{-80, -80}, {80, -80}, {80, 80}, {-80, 80}}};
  s.room.h = s.p.h + 12;
  s.room.o = s.p.map(0, 0, -6);
  return s;
}

template <geom::CoordType C> void test_scenes(int64_t offset)
{
  SplitMix64 r(61);
  int bad = 0, wrong_set = 0, large = 0;
  int count[2][4] = {}; /* refused or accepted; in region 0, in another, in a face, a wire */
  int beside = 0;       /* accepted in a region, in the plane of a cap */
  for (int t = 0; t < 80; t++) {
    const Scene s = random_scene(r, offset);
    const ident::PersistentId labels[3] = {ident::unbounded_region_id(), test::pid(901), test::pid(902)};
    const ident::PersistentId around = labels[s.has_room ? 1 : 0];
    test::GridBuilder<C> g;
    const std::vector<uint32_t> faces = add_prism<C>(g, s.p, around, labels[2]);
    if (s.has_room) {
      add_prism<C>(g, s.room, labels[0], labels[1]);
    }
    std::vector<I3> sheet;
    for (const UV &q : s.sheet.loops[0]) {
      sheet.push_back(s.p.map(q[0], q[1], s.p.h));
    }
    g.face({sheet}, around, around);
    std::set<std::pair<ident::ElemKind, ident::PersistentId>> want;
    struct Pt {
      I3 x;
      uint32_t key;
    };
    std::vector<Pt> pts;
    const auto next = [&]() -> I3 {
      int64_t x = r.range(-90, 90), y = r.range(-90, 90), z = r.range(-9, s.p.h + 9);
      const auto &l = s.p.loops[r.below(s.p.loops.size())];
      const UV a = l[r.below(l.size())], b = l[r.below(l.size())];
      const size_t side = r.below(l.size());
      const UV c = l[side], d = l[(side + 1) % l.size()];
      switch (r.below(8)) {
        case 0: /* in the plane of a cap */
        case 1:
          x = r.range(-34, 34);
          y = r.range(-34, 34);
          z = r.below(2) ? 0 : s.p.h;
          break;
        case 2: /* over a corner */
          x = a[0];
          y = a[1];
          break;
        case 3: /* between two corners */
          x = (a[0] + b[0]) / 2;
          y = (a[1] + b[1]) / 2;
          z = r.below(2) ? s.p.h : z;
          break;
        case 4: /* in a side's plane */
          x = 2 * d[0] - c[0];
          y = 2 * d[1] - c[1];
          break;
        case 5: /* at the sheet */
          x = r.range(34, 66);
          y = r.range(-16, 16);
          z = r.below(3) ? s.p.h : z;
          break;
        case 6: /* near the middle: in holes */
          x = r.range(-10, 10);
          y = r.range(-5, 5);
          break;
        default:
          break;
      }
      return {x, y, z};
    };
    /* what contains it: a region, one near the truth more often, or a face */
    const auto hint = [&](const I3 &x, int *kind, ContainerHint *h) {
      if (r.below(3) == 0) {
        const size_t f = r.below(faces.size());
        *kind = 2;
        *h = ContainerHint::in_face(faces[f]);
        return f;
      }
      const int truth = s.region(x[0], x[1], x[2]);
      int reg = truth >= 0 && r.below(2) ? truth : int(r.below(3));
      reg = reg == 1 && !s.has_room ? 0 : reg;
      *kind = reg == 0 ? 0 : 1;
      *h = ContainerHint::in_region(labels[reg]);
      return size_t(reg);
    };
    const auto inside = [&](int kind, size_t which, const I3 &x) {
      return kind == 2 ? s.on_face(which, x[0], x[1], x[2]) : s.region(x[0], x[1], x[2]) == int(which);
    };
    for (uint64_t n = 0; n < 60; n++) {
      const I3 x = next();
      int kind = 0;
      ContainerHint h;
      const size_t which = hint(x, &kind, &h);
      const ident::PersistentId id = test::pid(5000 + n);
      pts.push_back({x, g.b.vertex(id, test::pt<C>(s.p.map(x[0], x[1], x[2])), h)});
      const bool ok = inside(kind, which, x);
      if (!ok) {
        want.insert({ident::ElemKind::Vertex, id});
      }
      count[ok][kind]++;
      beside += ok && kind != 2 && (x[2] == 0 || x[2] == s.p.h);
    }
    for (uint64_t n = 0; n < 12; n++) {
      /* vertices without a container, so only the wire can be wrong */
      I3 x[2] = {next(), next()};
      uint32_t key[2];
      for (int e = 0; e < 2; e++) {
        key[e] = g.b.vertex(test::pid(6000 + 2 * n + uint64_t(e)), test::pt<C>(s.p.map(x[e][0], x[e][1], x[e][2])));
      }
      int kind = 0;
      ContainerHint h;
      const size_t which = hint(x[0], &kind, &h);
      const ident::PersistentId id = test::pid(7000 + n);
      g.b.wire(id, key[0], key[1], h);
      const bool ok = inside(kind, which, x[0]) && inside(kind, which, x[1]);
      if (!ok) {
        want.insert({ident::ElemKind::Edge, id});
      }
      count[ok][3]++;
    }
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    if (!g.b.build(k, br) || !build_regions(k, rr)) {
      bad++;
      continue;
    }
    ValidateFilter flt;
    k.verts.for_each_live([&](uint32_t v) { flt.verts.append(v); });
    k.edges.for_each_live([&](uint32_t e) { flt.edges.append(e); });
    FaceGrid grids[3];
    grids[0].build(k);
    grids[1].build_with_cell(k, 12 * unit<C>());
    grids[2].build_with_cell(k, 4096 * unit<C>());
    k.faces.for_each_live([&](uint32_t f) { large += grids[1].face_rec(f)->tri_boxes.size() > 0; });
    TessCache<C> tc;
    tc.build(k);
    for (int way = 0; way < 5; way++) {
      flt.grid = way >= 2 ? &grids[way - 2] : nullptr;
      flt.tess = way >= 3 ? &tc : nullptr; /* way 2: the grid without a cache */
      ValidationReport rep;
      validate_embedding(k, rep, way == 0 ? nullptr : &flt);
      std::set<std::pair<ident::ElemKind, ident::PersistentId>> got;
      for (const ValidationIssue &x : rep.issues) {
        bad += x.code != ValidateCode::ContainerGeometry;
        got.insert({x.kind, x.kind == ident::ElemKind::Vertex ? k.verts.template get<".id">()[x.index] :
                                                                k.edges.template get<".id">()[x.index]});
      }
      wrong_set += got != want || rep.total != want.size(); /* each once */
    }
  }
  UT_CHECK(bad == 0 && wrong_set == 0);
  UT_CHECK(large > 100 && beside > 100);
  for (int ok = 0; ok < 2; ok++) {
    for (int kind = 0; kind < 4; kind++) {
      UT_CHECK(count[ok][kind] > 25);
    }
  }
}

/* points in region 0, between nested things and around them, through grids */
template <geom::CoordType C> void test_region0(int64_t offset)
{
  SplitMix64 r(67);
  int bad = 0, inside = 0, large = 0;
  for (int t = 0; t < 25; t++) {
    const Scene s = random_scene(r, offset);
    test::GridBuilder<C> g;
    add_prism<C>(g, s.p);
    if (s.has_room) {
      add_prism<C>(g, s.room);
    }
    Complex<C> k;
    BuildReport br;
    RegionReport rr;
    if (!g.b.build(k, br) || !build_regions(k, rr)) {
      bad++;
      continue;
    }
    bad += test::check_region0<C>(
        k, 200, {0.0, 9 * unit<C>(), 1000 * unit<C>()},
        [&] { return test::pt<C>(s.p.map(r.range(-90, 90), r.range(-90, 90), r.range(-9, s.p.h + 9))); }, &inside, &large);
  }
  UT_CHECK(bad == 0 && inside > 200 && large > 25);
}

/* a tube of walls with pentagrams as caps, which have no T(f): through a grid
 * their fans are used, as without one. As containers they are even-odd */
template <geom::CoordType C> void test_not_simple()
{
  const std::vector<UV> star5 = {{59, -81}, {-95, 31}, {95, 31}, {-59, -81}, {0, 100}};
  test::GridBuilder<C> g;
  std::vector<I3> top, bottom;
  for (size_t i = 0; i < 5; i++) {
    const UV a = star5[i], b = star5[(i + 1) % 5];
    top.push_back({a[0], a[1], 40});
    bottom.push_back({a[0], a[1], 0});
    g.face({{{a[0], a[1], 0}, {b[0], b[1], 0}, {b[0], b[1], 40}, {a[0], a[1], 40}}});
  }
  std::reverse(bottom.begin(), bottom.end());
  const uint32_t cap = g.face({top});
  g.face({bottom});
  g.b.vertex(test::pid(1), test::pt<C>({0, 0, 40}), ContainerHint::in_face(cap));   /* the middle: wound twice */
  g.b.vertex(test::pid(2), test::pt<C>({0, 80, 40}), ContainerHint::in_face(cap));  /* a tip */
  g.b.vertex(test::pid(3), test::pt<C>({0, 80, 41}), ContainerHint::in_face(cap));  /* above it */
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr));
  ValidationReport rep;
  validate_embedding(k, rep);
  std::set<uint64_t> refused;
  for (const ValidationIssue &x : rep.issues) {
    UT_CHECK(x.code == ValidateCode::ContainerGeometry && x.kind == ident::ElemKind::Vertex);
    refused.insert(k.verts.template get<".id">()[x.index].lo);
  }
  UT_CHECK(refused == (std::set<uint64_t>{1, 3}));
  SplitMix64 r(71);
  int inside = 0, large = 0;
  const int bad = test::check_region0<C>(
      k, 2000, {0.0, 10 * unit<C>()}, [&] { return test::pt<C>({r.range(-99, 99), r.range(-85, 103), r.range(-1, 41)}); },
      &inside, &large);
  UT_CHECK(bad == 0 && inside > 300 && large > 2); /* the caps stay whole */
}

/* corrupted faces: point_on_face is false, without reading past anything */
template <geom::CoordType C> void test_degenerate()
{
  test::GridBuilder<C> g;
  g.face({{{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}}});
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  {
    Skeleton<C> sk(k);
    UT_CHECK(point_on_face<C>(k, FaceRef(0), test::pt<C>({5, 5, 0}), sk));
    UT_CHECK(!point_on_face<C>(k, FaceRef(0), test::pt<C>({5, 5, 1}), sk));
  }
  for (uint32_t v = 0; v < 4; v++) {
    k.verts.template get<"pos">().set(v, test::pt<C>({int64_t(v), 0, 0}));
  }
  Skeleton<C> sk(k);
  UT_CHECK(!point_on_face<C>(k, FaceRef(0), test::pt<C>({1, 0, 0}), sk));
}

/* region checks in any order, and one object for all of them: clear() leaves
 * nothing of the set before */
template <geom::CoordType C> void test_clear()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {40, 40, 40});
  g.box({100, 0, 0}, {110, 10, 10});
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(g.b.build(k, br) && build_regions(k, rr) && k.regions.live_count() == 3);
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  SideWinding<C> w;
  int in[2] = {};
  for (const uint32_t reg : {1u, 2u, 1u, 2u, 2u}) {
    w.clear();
    UT_CHECK(w.triangle_count() == 0);
    vdetail::add_region_sides<C>(k, RegionRef(reg), sk, tess, w);
    w.finish();
    UT_CHECK(w.triangle_count() == 12);
    const int a = w.winding(test::pt<C>({5, 5, 5})).winding, b = w.winding(test::pt<C>({105, 5, 5})).winding;
    UT_CHECK(a + b == 1);
    in[a] += reg == 1;
  }
  UT_CHECK(in[0] == 0 || in[1] == 0);
}

template <geom::CoordType C> void all()
{
  test_scenes<C>(0);
  test_region0<C>(0);
  test_not_simple<C>();
  test_degenerate<C>();
  test_clear<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  all<double>();
  all<float>();
  all<geom::Lattice>();
  test_scenes<double>(int64_t(1) << 18);
  test_scenes<float>(int64_t(1) << 18);
  test_scenes<geom::Lattice>((int64_t(1) << 26) - 1000);
  test_scenes<geom::Lattice>(1000 - (int64_t(1) << 26));
  test_region0<double>(int64_t(1) << 18);
  test_region0<geom::Lattice>((int64_t(1) << 26) - 1000);
  return ut_test_end();
}
