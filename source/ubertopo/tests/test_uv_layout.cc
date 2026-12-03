/* UV layouts and UvTestMesh (plan 2026-12-02-uv-generation §4.2, W2):
 *  - the family's names, roles and domains; unset UVs (the canonical quiet
 *    NaN, bit for bit) against faults, and the Interp mix's NaN results;
 *  - two layouts on one complex, one with an imported name ("UVMap.001"):
 *    enumeration in byte order, removal of one leaving the other, names that
 *    need escaping, conflicts that add nothing, and layouts made through the
 *    editor (undo removes them); a new layout's corners are unset;
 *  - pin semantics (hard, soft on conflict, unset and faulty targets
 *    ignored) and non-finite UVs (stored bit for bit, read as not set);
 *  - build_complex round trip for double, float and Lattice: n-gons, a hole,
 *    a projected face, corner UVs, pins, seams and materials read back per
 *    coedge; and each rejection it reports.
 * Propagation through the editor is in test_uv_layout_edit.cc. */

#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <string_view>

#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "support/uv_layout_check.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/io.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/uv/layout.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::uvt;
using litestl::math::double3;
using litestl::math::float2;
using litestl::test::SplitMix64;
using test::UvBuildReport;
using test::UvMeshCode;
using test::UvTestMesh;
using uv::LayoutView;
using uv::PinState;
using uv::PinTarget;
using uv::UvFamily;
using uv::UvState;
namespace util = litestl::util;

namespace {

bool names_are(const util::Vector<util::string> &got, std::initializer_list<std::string_view> want)
{
  if (got.size() != int(want.size())) {
    return false;
  }
  int i = 0;
  for (const std::string_view w : want) {
    if (std::string_view(got[i++]) != w) {
      return false;
    }
  }
  return true;
}
/* ---- names, roles and domains ---- */

void test_family()
{
  static_assert(uv::role_grp<"coord">() == Grp::Coedges && uv::role_grp<"pin">() == Grp::Coedges);
  static_assert(uv::role_grp<"seam">() == Grp::Edges);
  static_assert(uv::role_grp<"chart">() == Grp::Faces && uv::role_grp<"page">() == Grp::Faces);
  static_assert(std::is_same_v<uv::RoleColumn<"coord">, litestl::attr::Column<float2>>);
  static_assert(std::is_same_v<uv::RoleColumn<"seam">, litestl::attr::BoolColumn>);
  static_assert(std::is_same_v<uv::RoleColumn<"chart">, litestl::attr::Column<uint32_t>>);
  UT_CHECK(std::string_view(UvFamily::column_name<"coord">("UVMap.001")) == "uv.UVMap%2E001.coord");
  UT_CHECK(std::string_view(UvFamily::column_name<"seam">("main")) == "uv.main.seam");
  UT_CHECK(uv::RoleDef<"chart">::default_value() == NONE && uv::RoleDef<"page">::default_value() == 0);
  UT_CHECK(uv::finite_uv(float2(0.0f, -1.0f)) && !uv::finite_uv(float2(kNaN, 0.0f)) &&
           !uv::finite_uv(float2(0.0f, -kInf)));

  /* coord's default is unset: the canonical quiet NaN in both components */
  const float2 d = uv::RoleDef<"coord">::default_value();
  uint32_t bits[2];
  std::memcpy(bits, &d, sizeof(bits));
  UT_CHECK(bits[0] == 0x7FC00000u && bits[1] == 0x7FC00000u);
  UT_CHECK(uv::is_unset_uv(d) && same_bits(d, uv::unset_uv()) && uv::uv_state(d) == UvState::Unset);
  /* only those bits are unset: other NaNs, half-NaN pairs and infinities are
   * faults, and finite values (signed zeros included) are set */
  const float qnan = bits_float(0x7FC00000u);
  for (const float2 &f : {payload_nan(), float2(bits_float(0xFFC00000u), bits_float(0xFFC00000u)),
                          float2(bits_float(0x7F800001u), bits_float(0x7F800001u)), float2(qnan, 0.0f),
                          float2(0.0f, qnan), float2(kInf, kInf), float2(-kInf, qnan)})
  {
    UT_CHECK(!uv::is_unset_uv(f) && uv::uv_state(f) == UvState::Fault);
  }
  for (const float2 &f : {float2(0.0f, 0.0f), float2(-0.0f, 1e30f), float2(-1.0f, 0.5f)}) {
    UT_CHECK(!uv::is_unset_uv(f) && uv::uv_state(f) == UvState::Set);
  }
  /* the Interp mix canonicalises NaN results: an unset or NaN source gives
   * exactly unset_uv(), even at weight 0 */
  using Ops = litestl::attr::ValueOps<float2>;
  const auto interp = [](const float2 &a, const float2 &b, double t) {
    const float2 src[2] = {a, b};
    const double w[2] = {1.0 - t, t};
    return Ops::combine(litestl::attr::MixPolicy::Interpolate, src, w, 2);
  };
  for (const double t : {0.0, 0.25, 0.5, 1.0}) {
    UT_CHECK(uv::is_unset_uv(interp(uv::unset_uv(), float2(1.0f, 2.0f), t)));
    UT_CHECK(uv::is_unset_uv(interp(float2(-3.0f, 4.0f), payload_nan(), t)));
  }
  /* an infinity stays a fault */
  UT_CHECK(uv::uv_state(interp(float2(kInf, 0.0f), float2(1.0f, 2.0f), 0.5)) == UvState::Fault);
}

/* ---- two layouts on one complex ---- */

template <geom::CoordType C> void test_two_layouts()
{
  UvTestMesh m = two_quads();
  Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(test::build_complex(m, k, rep));
  UT_CHECK(uv::layouts(k).size() == 0);

  UT_CHECK(uv::create_layout(k, "main") && uv::create_layout(k, "UVMap.001"));
  UT_CHECK(uv::create_layout(k, "main")); /* existing columns are kept */
  UT_CHECK(names_are(uv::layouts(k), {"UVMap.001", "main"}));
  UT_CHECK(uv::has_layout(k, "UVMap.001") && !uv::has_layout(k, "UVMap") && !uv::has_layout(k, ""));
  /* a new layout's corners are unset */
  for (const std::string_view name : {"main", "UVMap.001"}) {
    const LayoutView v = LayoutView::of(k, name);
    k.coedges.for_each_live([&](uint32_t c) {
      UT_CHECK(uv::is_unset_uv(v.uv(c)) && v.uv_state(c) == UvState::Unset && !v.has_uv(c));
    });
  }
  /* each role on its own domain */
  UT_CHECK(k.coedges.group().find_any("uv.UVMap%2E001.coord") && k.coedges.group().find_any("uv.UVMap%2E001.pin"));
  UT_CHECK(k.edges.group().find_any("uv.UVMap%2E001.seam") && !k.edges.group().find_any("uv.UVMap%2E001.coord"));
  UT_CHECK(!k.faces.group().find_any("uv.main.chart")); /* outputs are made on demand */
  /* the domain-level accessors reach the same columns */
  UT_CHECK(uv::find<"coord">(k.coedges, "main") == uv::find<"coord">(k, "main"));
  UT_CHECK(uv::find<"seam">(k.edges, "main") == uv::find<"seam">(k, "main"));
  auto *chart = uv::ensure<"chart">(k.faces, "main");
  auto *page = uv::ensure<"page">(k, "main");
  UT_CHECK(chart && page && chart == uv::find<"chart">(k, "main"));
  UT_CHECK((*chart)[rep.face_of[0]] == NONE && (*page)[rep.face_of[0]] == 0);

  /* values in both, then remove one */
  auto *a = uv::find<"coord">(k, "main");
  auto *b = uv::find<"coord">(k, "UVMap.001");
  k.coedges.for_each_live([&](uint32_t c) {
    a->set(c, float2(float(c), 1.0f));
    b->set(c, float2(2.0f, float(c)));
  });
  litestl::attr::set_bool(*uv::find<"seam">(k, "main"), 0, true);
  UT_CHECK(uv::remove_layout(k, "UVMap.001") == 3);
  UT_CHECK(names_are(uv::layouts(k), {"main"}));
  UT_CHECK(!k.coedges.group().find_any("uv.UVMap%2E001.coord") && !k.edges.group().find_any("uv.UVMap%2E001.seam"));
  const LayoutView v = LayoutView::of(k, "main");
  UT_CHECK(v && v.is_seam(0) && v.seam && v.pin);
  k.coedges.for_each_live([&](uint32_t c) { UT_CHECK(same_bits(v.uv(c), float2(float(c), 1.0f))); });
  UT_CHECK(uv::remove_layout(k, "UVMap.001") == 0);

  /* names that need escaping round trip, and sort by their decoded bytes */
  const std::string_view odd = "my layout %41.\xc3\xa9";
  UT_CHECK(uv::create_layout(k, odd) && uv::create_layout(k, "Main"));
  UT_CHECK(names_are(uv::layouts(k), {"Main", "main", odd}));
  UT_CHECK(!uv::create_layout(k, ""));

  /* a name that holds another column: nothing is added, and enumeration
   * skips a coord column of the wrong type */
  k.edges.group().template ensure<litestl::attr::Column<double>>("uv.bad.seam");
  UT_CHECK(!uv::create_layout(k, "bad"));
  UT_CHECK(!k.coedges.group().find_any("uv.bad.coord") && !uv::has_layout(k, "bad"));
  k.coedges.group().template ensure<litestl::attr::Column<double>>("uv.odd.coord");
  UT_CHECK(names_are(uv::layouts(k), {"Main", "main", odd}));
  UT_CHECK(LayoutView::of(k, "odd").coord == nullptr && !LayoutView::of(k, "odd"));
  /* remove_layout takes every column under the prefix, whatever its type */
  UT_CHECK(uv::remove_layout(k, "bad") == 1 && uv::remove_layout(k, "odd") == 1);
  UT_CHECK(uv::remove_layout(k, "main") == 5); /* coord, pin, seam, chart, page */
  UT_CHECK(names_are(uv::layouts(k), {"Main", odd}));

  /* through the editor: barrier transactions that undo removes */
  Journal<C> j;
  Editor<C> ed(k, &j);
  UT_CHECK(uv::create_layout(ed, "UVMap.002") == EditCode::Ok && j.undo_count() == 3);
  UT_CHECK(uv::create_layout(ed, "UVMap.002") == EditCode::Ok && j.undo_count() == 3);
  UT_CHECK(uv::has_layout(k, "UVMap.002") && uv::find<"seam">(k, "UVMap.002") && uv::find<"pin">(k, "UVMap.002"));
  k.coedges.for_each_live([&](uint32_t c) { UT_CHECK(uv::is_unset_uv((*uv::find<"coord">(k, "UVMap.002"))[c])); });
  UT_CHECK(uv::create_layout(ed, "") == EditCode::BadArgument);
  for (int i = 0; i < 3; i++) {
    UT_CHECK(ed.undo() == EditCode::Ok);
  }
  UT_CHECK(!uv::has_layout(k, "UVMap.002") && !k.edges.group().find_any("uv.UVMap%2E002.seam"));
  for (int i = 0; i < 3; i++) {
    UT_CHECK(ed.redo() == EditCode::Ok);
  }
  UT_CHECK(names_are(uv::layouts(k), {"Main", "UVMap.002", odd}));
}
/* ---- pins and non-finite input ---- */

template <geom::CoordType C> void test_pins()
{
  UvTestMesh m = two_quads();
  test::UvTestLayout &l = m.layout("main");
  l.pin.resize(int(m.corner_count()));
  for (int c = 0; c < l.pin.size(); c++) {
    l.pin[c] = 0;
  }
  /* corners 0..3 are quad 0's; 4..7 are quad 1's and stay unset */
  l.uv[0] = float2(kNaN, 0.5f);
  l.uv[1] = float2(0.25f, -kInf);
  l.uv[2] = float2(0.25f, 0.5f);
  l.uv[3] = float2(0.75f, 0.0f);
  l.pin[0] = l.pin[2] = l.pin[3] = l.pin[4] = 1;
  Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(test::build_complex(m, k, rep));
  if (!rep.ok()) {
    return;
  }
  const uint32_t c0 = rep.coedge_of[0], c1 = rep.coedge_of[1], c2 = rep.coedge_of[2], c3 = rep.coedge_of[3];
  const uint32_t c4 = rep.coedge_of[4];
  const LayoutView v = LayoutView::of(k, "main");
  /* stored bit for bit; faults and unset UVs both read as not set */
  UT_CHECK(same_bits(v.uv(c0), float2(kNaN, 0.5f)) && same_bits(v.uv(c1), float2(0.25f, -kInf)));
  UT_CHECK(!v.has_uv(c0) && !v.has_uv(c1) && v.has_uv(c2) && !v.has_uv(c4));
  UT_CHECK(v.uv_state(c0) == UvState::Fault && v.uv_state(c1) == UvState::Fault && v.uv_state(c2) == UvState::Set &&
           v.uv_state(c4) == UvState::Unset);
  UT_CHECK(v.pin_state(c0) == PinState::Fault && v.pin_state(c1) == PinState::Unpinned &&
           v.pin_state(c2) == PinState::Pinned && v.pin_state(c4) == PinState::Unset);

  auto resolve = [&](std::initializer_list<uint32_t> cs) {
    return uv::resolve_pin(v, std::span<const uint32_t>(cs.begin(), cs.size()));
  };
  /* nothing pinned with a finite target */
  PinTarget t = resolve({c1});
  UT_CHECK(t.kind == PinTarget::Kind::None && t.pinned == 0 && t.ignored == 0);
  t = resolve({c0, c1});
  UT_CHECK(t.kind == PinTarget::Kind::None && t.pinned == 0 && t.ignored == 1);
  t = resolve({c4, c0});
  UT_CHECK(t.kind == PinTarget::Kind::None && t.pinned == 0 && t.ignored == 2);
  /* one target, or several that agree: hard */
  t = resolve({c1, c2});
  UT_CHECK(t.kind == PinTarget::Kind::Hard && t.pinned == 1 && t.target[0] == 0.25 && t.target[1] == 0.5);
  auto *coord = uv::find<"coord">(k, "main");
  coord->set(c3, float2(0.25f, 0.5f));
  t = resolve({c0, c2, c3});
  UT_CHECK(t.kind == PinTarget::Kind::Hard && t.pinned == 2 && t.ignored == 1 && t.target[0] == 0.25);
  /* disagreeing targets: soft, at their mean */
  coord->set(c3, float2(0.75f, 0.0f));
  t = resolve({c2, c0, c3});
  UT_CHECK(t.kind == PinTarget::Kind::Soft && t.pinned == 2 && t.ignored == 1);
  UT_CHECK(t.target[0] == 0.5 && t.target[1] == 0.25);
  /* -0 and +0 agree */
  coord->set(c2, float2(-0.0f, 1.0f));
  coord->set(c3, float2(0.0f, 1.0f));
  UT_CHECK(resolve({c2, c3}).kind == PinTarget::Kind::Hard);
  /* no pin column: nothing is pinned */
  uv::ensure<"coord">(k, "bare");
  const LayoutView bare = LayoutView::of(k, "bare");
  UT_CHECK(bare && !bare.pin && !bare.seam && !bare.is_pinned(c2) && !bare.is_seam(0));
  const uint32_t cs[2] = {c2, c3};
  UT_CHECK(uv::resolve_pin(bare, cs).kind == PinTarget::Kind::None);
  UT_CHECK(uv::resolve_pin(LayoutView{}, cs).kind == PinTarget::Kind::None);

  /* a corner at a new vertex interpolates: here from (NaN, 0.5) and
   * (0.25, -inf), so it is the fault (canonical NaN, -inf) */
  RegionReport rr;
  UT_CHECK(build_regions(k, rr));
  const PropagationRules rules = uv::propagation_rules("main");
  Editor<C> ed(k, nullptr, &rules);
  const VertRef v0(rep.vert_of[0]), v1(rep.vert_of[1]);
  VertRef mid;
  EXPECT_EDIT(ed, ed.split_edge(edge_between(k, v0, v1), point<C>(0.5, 0, 0), &mid), EditCode::Ok);
  const LayoutView after = LayoutView::of(k, "main");
  k.coedges.for_each_live([&](uint32_t c) {
    if (k.start_vert(CoedgeRef(c)) == mid && k.face_of(CoedgeRef(c)) == FaceRef(rep.face_of[0])) {
      UT_CHECK(same_bits(after.uv(c), float2(bits_float(0x7FC00000u), -kInf)));
      UT_CHECK(after.uv_state(c) == UvState::Fault && after.pin_state(c) == PinState::Unpinned);
    }
  });
}
/* ---- build_complex ---- */

/* a quad and a triangle sharing an edge, an octagon, a square with a square
 * hole, and a non-planar (projected) quad; positions exact in every C */
UvTestMesh mixed_mesh()
{
  UvTestMesh m;
  const uint32_t a = m.vertex(0, 0, 0), b = m.vertex(1, 0, 0), c = m.vertex(1, 1, 0), d = m.vertex(0, 1, 0);
  const uint32_t e = m.vertex(2, 0.5, 0);
  m.polygon({{a, b, c, d}});
  m.polygon({{b, e, c}});
  const double oct[8][2] = {{2, 0}, {3, 0}, {4, 1}, {4, 2}, {3, 3}, {2, 3}, {1, 2}, {1, 1}};
  uint32_t o[8];
  for (int i = 0; i < 8; i++) {
    o[i] = m.vertex(10 + oct[i][0], oct[i][1], 2);
  }
  m.polygon({{o[0], o[1], o[2], o[3], o[4], o[5], o[6], o[7]}});
  uint32_t s[8];
  const double sq[8][2] = {{0, 0}, {4, 0}, {4, 4}, {0, 4}, {1, 1}, {1, 3}, {3, 3}, {3, 1}}; /* hole: clockwise */
  for (int i = 0; i < 8; i++) {
    s[i] = m.vertex(20 + sq[i][0], sq[i][1], 4);
  }
  m.polygon({{s[0], s[1], s[2], s[3]}, {s[4], s[5], s[6], s[7]}});
  const uint32_t p0 = m.vertex(30, 0, 6), p1 = m.vertex(31, 0, 6), p2 = m.vertex(31, 1, 6.25), p3 = m.vertex(30, 1, 6);
  m.polygon({{p0, p1, p2, p3}});
  m.polygons[0].material[0] = 3;
  m.polygons[0].material[1] = 4;
  return m;
}

void fill_random(UvTestMesh &m, test::UvTestLayout &l, SplitMix64 &r)
{
  l.pin.resize(int(m.corner_count()));
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    l.uv[int(c)] = float2(float(r.unit() * 4 - 1), float(r.unit()));
    l.pin[int(c)] = uint8_t(r.coin());
  }
}

template <geom::CoordType C> void test_round_trip()
{
  UvTestMesh m = mixed_mesh();
  SplitMix64 r(42);
  test::UvTestLayout *l = &m.layout("main");
  fill_random(m, *l, r);
  l->uv[0] = float2(kNaN, 1.0f);
  l->uv[1] = float2(kInf, -kInf);
  l->uv[2] = float2(-0.0f, 0.0f);
  l->seams.append({1, 2});         /* quad | triangle */
  l->seams.append({2, 1});         /* the same edge again */
  l->seams.append({5 + 3, 5 + 4}); /* an octagon edge */
  l = &m.layout("UVMap.001");
  fill_random(m, *l, r);
  l->seams.append({13 + 4, 13 + 5}); /* a hole edge */
  Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(test::build_complex(m, k, rep));
  if (!rep.ok()) {
    return;
  }
  UT_CHECK(rep.build.projected_faces == 1 && k.allows_projectable());
  UT_CHECK(names_are(uv::layouts(k), {"UVMap.001", "main"}));
  UT_CHECK(k.coedges.live_count() == m.corner_count() && k.faces.live_count() == uint32_t(m.polygons.size()));

  /* every corner maps to the coedge of its face that starts at its vertex,
   * in loop order, and no coedge twice */
  util::Vector<uint8_t> seen;
  seen.resize(int(k.coedges.capacity()));
  for (int i = 0; i < seen.size(); i++) {
    seen[i] = 0;
  }
  for (uint32_t p = 0; p < uint32_t(m.polygons.size()); p++) {
    const test::UvTestPolygon &poly = m.polygons[int(p)];
    for (uint32_t lp = poly.first_loop; lp < poly.first_loop + poly.loop_count; lp++) {
      const uint32_t b = m.loop_start[int(lp)], e = m.loop_start[int(lp + 1)];
      for (uint32_t c = b; c < e; c++) {
        const CoedgeRef ce(rep.coedge_of[int(c)]);
        UT_CHECK(k.coedges.live(ce.i) && seen[int(ce.i)]++ == 0);
        UT_CHECK(k.start_vert(ce).i == rep.vert_of[int(m.corner_vert[int(c)])]);
        UT_CHECK(k.face_of(ce).i == rep.face_of[int(p)]);
        UT_CHECK(k.next(ce).i == rep.coedge_of[int(c + 1 < e ? c + 1 : b)]);
      }
    }
  }
  /* positions, UVs, pins and seams read back */
  for (uint32_t i = 0; i < uint32_t(m.positions.size()); i++) {
    const double3 w = world(k, VertRef(rep.vert_of[int(i)]));
    UT_CHECK(w[0] == m.positions[int(i)][0] && w[1] == m.positions[int(i)][1] && w[2] == m.positions[int(i)][2]);
  }
  for (const test::UvTestLayout &lay : m.layouts) {
    const LayoutView v = LayoutView::of(k, std::string_view(lay.name));
    UT_CHECK(v && v.pin && v.seam);
    for (uint32_t c = 0; c < m.corner_count(); c++) {
      UT_CHECK(same_bits(v.uv(rep.coedge_of[int(c)]), lay.uv[int(c)]));
      UT_CHECK(v.is_pinned(rep.coedge_of[int(c)]) == (lay.pin[int(c)] != 0));
    }
    uint32_t seamed = 0;
    k.edges.for_each_live([&](uint32_t e) { seamed += v.is_seam(e); });
    util::Set<uint64_t> want;
    for (const auto &s : lay.seams) {
      want.add(test::uv_mesh_detail::edge_key(s[0], s[1]));
      UT_CHECK(v.is_seam(edge_between(k, VertRef(rep.vert_of[int(s[0])]), VertRef(rep.vert_of[int(s[1])])).i));
    }
    UT_CHECK(seamed == uint32_t(want.size()));
  }
  const auto *mat = k.faces.sides().group().template find<litestl::attr::Column<uint32_t>>(test::kUvTestMaterial);
  UT_CHECK(mat && (*mat)[2 * rep.face_of[0]] == 3 && (*mat)[2 * rep.face_of[0] + 1] == 4);
  UT_CHECK(mat && (*mat)[2 * rep.face_of[1]] == 0 && (*mat)[2 * rep.face_of[1] + 1] == 0);
  UT_CHECK(validate(k, ValidateLevel::Embedding).ok());
}

/* a failed build reports why and leaves the complex empty */
template <geom::CoordType C> bool fails(const UvTestMesh &m, UvMeshCode want, uint32_t index, uint32_t layout)
{
  Complex<C> k;
  UvBuildReport rep;
  const bool built = test::build_complex(m, k, rep);
  bool found = false;
  for (const test::UvMeshIssue &i : rep.issues) {
    found = found || (i.code == want && i.index == index && i.layout == layout);
  }
  return !built && !rep.ok() && found && k.verts.capacity() == 0 && k.faces.capacity() == 0 &&
         uv::layouts(k).size() == 0;
}

template <geom::CoordType C> void test_rejects()
{
  {
    /* the builder refuses polygon 1 (collinear): its key is the polygon */
    UvTestMesh m = two_quads();
    const uint32_t a = m.vertex(5, 0, 0), b = m.vertex(6, 0, 0), c = m.vertex(7, 0, 0);
    m.polygon({{a, b, c}});
    m.layout("main");
    UT_CHECK(fails<C>(m, UvMeshCode::Builder, NONE, NONE));
    Complex<C> k;
    UvBuildReport rep;
    test::build_complex(m, k, rep);
    bool keyed = false;
    for (const BuildIssue &i : rep.build.issues) {
      keyed = keyed || (build_code_is_error(i.code) && i.key == 2);
    }
    UT_CHECK(keyed);
  }
  {
    UvTestMesh m = two_quads();
    m.layout("main").seams.append({0, 4}); /* a diagonal */
    UT_CHECK(fails<C>(m, UvMeshCode::SeamNotAnEdge, 0, 0));
  }
  {
    UvTestMesh m = two_quads();
    m.layout("main");
    m.layout("UVMap");
    m.layout("main");
    m.layout("");
    UT_CHECK(fails<C>(m, UvMeshCode::DuplicateLayoutName, NONE, 2));
    UT_CHECK(fails<C>(m, UvMeshCode::EmptyLayoutName, NONE, 3));
  }
  {
    UvTestMesh m = two_quads();
    m.layout("main").uv.resize(3);
    UT_CHECK(fails<C>(m, UvMeshCode::BadLayoutSize, NONE, 0));
    m.layouts[0].uv.clear(); /* empty is allowed: every coord stays unset */
    Complex<C> k;
    UvBuildReport rep;
    UT_CHECK(test::build_complex(m, k, rep) && uv::has_layout(k, "main"));
    const LayoutView v = LayoutView::of(k, "main");
    k.coedges.for_each_live([&](uint32_t c) { UT_CHECK(uv::is_unset_uv(v.uv(c))); });
    m.layouts[0].pin.resize(1);
    UT_CHECK(fails<C>(m, UvMeshCode::BadLayoutSize, NONE, 0));
  }
  {
    UvTestMesh m = two_quads();
    m.corner_vert[5] = 99;
    UT_CHECK(fails<C>(m, UvMeshCode::BadCornerVertex, 5, NONE));
  }
  {
    UvTestMesh m = two_quads();
    m.polygons[1].first_loop = 0;
    UT_CHECK(fails<C>(m, UvMeshCode::BadPolygon, 1, NONE));
    m = two_quads();
    m.loop_start[1] = 9;
    UT_CHECK(fails<C>(m, UvMeshCode::BadLoops, NONE, NONE));
  }
  {
    UvTestMesh m = two_quads();
    m.positions[2] = double3(std::numeric_limits<double>::quiet_NaN(), 0, 0);
    m.positions[4] = double3(0, std::numeric_limits<double>::infinity(), 0);
    UT_CHECK(fails<C>(m, UvMeshCode::NonFinitePosition, 2, NONE));
    UT_CHECK(fails<C>(m, UvMeshCode::NonFinitePosition, 4, NONE));
  }
  {
    /* finite, but not representable in C: float overflows past 3.4e38, the
     * lattice ends at 2^26 quanta (8192 m) */
    UvTestMesh m = two_quads();
    const double far = std::is_same_v<C, float> ? 1e39 : 1e4;
    const uint32_t a = m.vertex(far, 0, 0), b = m.vertex(far + 1, 0, 0), c = m.vertex(far, 1, 0);
    m.polygon({{a, b, c}});
    if constexpr (std::is_same_v<C, double>) {
      Complex<C> k;
      UvBuildReport rep;
      UT_CHECK(test::build_complex(m, k, rep));
    }
    else {
      UT_CHECK(fails<C>(m, UvMeshCode::PositionOutOfRange, a, NONE));
    }
  }
}
template <geom::CoordType C> void run()
{
  test_two_layouts<C>();
  test_pins<C>();
  test_round_trip<C>();
  test_rejects<C>();
}

} // namespace

int main()
{
  register_column_types();
  test_family();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  return ut_test_end();
}
