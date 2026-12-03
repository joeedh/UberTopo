/* UV layouts through the editor (plan 2026-12-02-uv-generation §4.2, W2),
 * for double, float and Lattice:
 *  - propagation through split_edge, split_face, flip_face and join_edge,
 *    with two layouts' rules: UVs stay the linear map of the positions,
 *    seams split with their edge, pins stay on moved corners and are cleared
 *    on new ones, chart and page copy; undo and redo are exact;
 *  - unset UVs: interpolating from an unset or NaN corner gives exactly
 *    unset_uv(), a moved corner keeps its NaN payload, and an infinity gives
 *    a fault; the corners make_face, add_hole and imprint make with no source
 *    are unset, while split_face and connect_loops copy theirs;
 *  - seams: a joined edge is a seam if either half was (OR), with undo. */

#include <cmath>
#include <span>
#include <string_view>
#include <vector>

#include "support/cut_fixture.h"
#include "support/edit_fixture.h"
#include "support/uv_layout_check.h"
#include "support/uv_mesh.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/uv/layout.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using namespace ubertopo::test::uvt;
using litestl::math::double3;
using litestl::math::float2;
using test::UvBuildReport;
using test::UvTestMesh;
using uv::LayoutView;
using uv::UvState;

namespace {

/* ---- propagation through the editor ---- */

/* Every corner's UVs are the linear maps of its vertex's position; exactly
 * the corners at @p unpinned are unpinned in "main"; "UVMap.001" has none. */
template <geom::CoordType C> void check_corners(const Complex<C> &k, VertRef unpinned)
{
  const LayoutView main = LayoutView::of(k, "main"), alt = LayoutView::of(k, "UVMap.001");
  UT_CHECK(main && alt);
  if (!main || !alt) {
    return;
  }
  k.coedges.for_each_live([&](uint32_t c) {
    const VertRef v = k.start_vert(CoedgeRef(c));
    const double3 p = world(k, v);
    UT_CHECK(same_bits(main.uv(c), uv_main(p)));
    UT_CHECK(same_bits(alt.uv(c), uv_alt(p)));
    UT_CHECK(main.is_pinned(c) == (v != unpinned));
    UT_CHECK(!alt.is_pinned(c));
  });
}

template <geom::CoordType C> uint32_t corners_at(const Complex<C> &k, VertRef v)
{
  uint32_t n = 0;
  k.coedges.for_each_live([&](uint32_t c) { n += k.start_vert(CoedgeRef(c)) == v; });
  return n;
}

template <geom::CoordType C> void test_propagation()
{
  UvTestMesh m = two_quads();
  test::UvTestLayout &main = linear_layout(m, "main", uv_main);
  main.pin.resize(int(m.corner_count()));
  for (int c = 0; c < main.pin.size(); c++) {
    main.pin[c] = 1;
  }
  main.seams.append({1, 4});
  linear_layout(m, "UVMap.001", uv_alt);
  Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(test::build_complex(m, k, rep));
  if (!rep.ok()) {
    return;
  }
  const FaceRef q0(rep.face_of[0]), q1(rep.face_of[1]);
  uv::ensure<"chart">(k, "main")->set(q0.i, 7);
  uv::ensure<"chart">(k, "main")->set(q1.i, 8);
  uv::ensure<"page">(k, "main")->set(q0.i, 2);
  RegionReport rr;
  UT_CHECK(build_regions(k, rr));

  PropagationRules rules = uv::propagation_rules("main");
  uv::add_propagation_rules(rules, "UVMap.001");
  UT_CHECK(rules.find(Grp::Coedges, "uv.UVMap%2E001.pin") && rules.find(Grp::Edges, "uv.main.seam"));
  Journal<C> j;
  Editor<C> ed(k, &j, &rules);
  const VertRef v0(rep.vert_of[0]), v1(rep.vert_of[1]), v4(rep.vert_of[4]);
  const EdgeRef e14 = edge_between(k, v1, v4);
  /* the shared edge's coedges have opposite senses: split_edge makes a new
   * corner after one and moves the other's corner to a new coedge */
  uint32_t senses = 0;
  k.for_each_radial(e14, [&](CoedgeRef c) { senses |= k.sense(c) ? 1u : 2u; });
  UT_CHECK(senses == 3);
  check_corners(k, VertRef());
  const ident::PersistentId h0 = test::h(k);

  VertRef mid;
  EdgeRef e2;
  EXPECT_EDIT(ed, ed.split_edge(e14, point<C>(1, 0.5, 0), &mid, &e2), EditCode::Ok);
  UT_CHECK(corners_at(k, mid) == 2);
  check_corners(k, mid);
  {
    const LayoutView lm = LayoutView::of(k, "main"), la = LayoutView::of(k, "UVMap.001");
    UT_CHECK(lm.is_seam(e14.i) && lm.is_seam(e2.i) && !la.is_seam(e14.i) && !la.is_seam(e2.i));
  }
  const ident::PersistentId h1 = test::h(k);

  FaceRef fr;
  EdgeRef chord;
  EXPECT_EDIT(ed, ed.split_face(q0, v0, v4, &fr, &chord), EditCode::Ok);
  check_corners(k, mid); /* the chord's corners copy the parent's, pins included */
  {
    const LayoutView lm = LayoutView::of(k, "main");
    UT_CHECK(!lm.is_seam(chord.i));
    const auto *ch = uv::find<"chart">(k, "main");
    const auto *pg = uv::find<"page">(k, "main");
    UT_CHECK((*ch)[q0.i] == 7 && (*ch)[fr.i] == 7 && (*ch)[q1.i] == 8);
    UT_CHECK((*pg)[q0.i] == 2 && (*pg)[fr.i] == 2);
  }
  const ident::PersistentId h2 = test::h(k);

  EXPECT_EDIT(ed, ed.flip_face(fr), EditCode::Ok); /* corners follow their vertices */
  check_corners(k, mid);
  EdgeRef joined;
  EXPECT_EDIT(ed, ed.join_edge(mid, &joined), EditCode::Ok); /* moved corners keep their pins */
  check_corners(k, VertRef());
  UT_CHECK(LayoutView::of(k, "main").is_seam(joined.i));
  const ident::PersistentId h4 = test::h(k);

  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(test::h(k) == h2);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(test::h(k) == h1);
  check_corners(k, mid);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(test::h(k) == h0);
  check_corners(k, VertRef());
  for (int i = 0; i < 4; i++) {
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  }
  UT_CHECK(test::h(k) == h4);
  check_corners(k, VertRef());
  UT_CHECK(valid_global(k));
}
/* ---- unset UVs through the editor ---- */

/* Interpolation from unset and NaN corners gives exactly unset_uv(); a
 * moved corner keeps its NaN payload; an infinity gives a fault. */
template <geom::CoordType C> void test_unset_interp()
{
  UvTestMesh m = two_quads();
  test::UvTestLayout &l = linear_layout(m, "main", uv_main);
  /* corners: quad 0 = {0, 1, 4, 3}, quad 1 = {1, 2, 5, 4} (positions) */
  l.uv[0] = uv::unset_uv();  /* quad 0 at position 0 */
  l.uv[2] = payload_nan();   /* quad 0 at position 4 */
  l.uv[7] = payload_nan();   /* quad 1 at position 4 */
  l.uv[5] = float2(kInf, 1.0f); /* quad 1 at position 2 */
  Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(test::build_complex(m, k, rep));
  if (!rep.ok()) {
    return;
  }
  RegionReport rr;
  UT_CHECK(build_regions(k, rr));
  const PropagationRules rules = uv::propagation_rules("main");
  Journal<C> j;
  Editor<C> ed(k, &j, &rules);
  const ident::PersistentId h0 = test::h(k);
  VertRef vv[6];
  for (int i = 0; i < 6; i++) {
    vv[i] = VertRef(rep.vert_of[i]);
  }
  VertRef m01, m14, m25;
  EXPECT_EDIT(ed, ed.split_edge(edge_between(k, vv[0], vv[1]), point<C>(0.5, 0, 0), &m01), EditCode::Ok);
  EXPECT_EDIT(ed, ed.split_edge(edge_between(k, vv[1], vv[4]), point<C>(1, 0.5, 0), &m14), EditCode::Ok);
  EXPECT_EDIT(ed, ed.split_edge(edge_between(k, vv[2], vv[5]), point<C>(2, 0.5, 0), &m25), EditCode::Ok);
  const ident::PersistentId h1 = test::h(k);

  auto check = [&]() {
    const LayoutView v = LayoutView::of(k, "main");
    uint32_t at[4] = {0, 0, 0, 0};
    k.coedges.for_each_live([&](uint32_t c) {
      const VertRef s = k.start_vert(CoedgeRef(c));
      const float2 uv = v.uv(c);
      if (s == m01 || s == m14) {
        /* from (unset, set) and from (set, payload NaN): canonical unset */
        UT_CHECK(uv::is_unset_uv(uv) && v.uv_state(c) == UvState::Unset);
        at[s == m01 ? 0 : 1]++;
      }
      else if (s == m25) {
        UT_CHECK(v.uv_state(c) == UvState::Fault && uv[0] == kInf && std::isfinite(uv[1]));
        at[2]++;
      }
      else if (s == vv[4]) {
        UT_CHECK(same_bits(uv, payload_nan())); /* moved or not, the bits stay */
        at[3]++;
      }
      else if (s == vv[0]) {
        UT_CHECK(uv::is_unset_uv(uv));
      }
      else if (s == vv[2]) {
        UT_CHECK(same_bits(uv, float2(kInf, 1.0f)));
      }
      else {
        UT_CHECK(same_bits(uv, uv_main(world(k, s))));
      }
    });
    UT_CHECK(at[0] == 1 && at[1] == 2 && at[2] == 1 && at[3] == 2);
  };
  check();
  for (int i = 0; i < 3; i++) {
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  }
  UT_CHECK(test::h(k) == h0);
  for (int i = 0; i < 3; i++) {
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  }
  UT_CHECK(test::h(k) == h1);
  check();
  UT_CHECK(valid_global(k));
}

/* layout "main" on every corner: uv_main of the corner's vertex */
template <geom::CoordType C> void fill_main(Complex<C> &k)
{
  UT_CHECK(uv::create_layout(k, "main"));
  auto *coord = uv::find<"coord">(k, "main");
  k.coedges.for_each_live([&](uint32_t c) { coord->set(c, uv_main(world(k, k.start_vert(CoedgeRef(c))))); });
}

/* The number of unset corners in "main". Every other corner must still hold
 * uv_main of its vertex: a corner copied from its vertex's old corner. */
template <geom::CoordType C> uint32_t unset_corners(const Complex<C> &k)
{
  const LayoutView v = LayoutView::of(k, "main");
  uint32_t n = 0;
  k.coedges.for_each_live([&](uint32_t c) {
    if (uv::is_unset_uv(v.uv(c))) {
      n++;
    }
    else {
      UT_CHECK(same_bits(v.uv(c), uv_main(world(k, k.start_vert(CoedgeRef(c))))));
    }
  });
  return n;
}

template <geom::CoordType C> struct UvWires {
  Editor<C> &ed;
  uint32_t n = 0;
  VertRef vert(FaceRef f, const test::I3 &p)
  {
    VertRef v;
    EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>(p), ident::derive(ident::tag::TestOnly, std::string_view("uvw"), n++), &v),
                EditCode::Ok);
    if (f) {
      EXPECT_EDIT(ed, ed.embed_vertex(v, EmbedTarget::face(f)), EditCode::Ok);
    }
    return v;
  }
  EdgeRef edge(FaceRef f, VertRef a, VertRef b)
  {
    EdgeRef e;
    EXPECT_EDIT(ed, ed.make_edge(a, b, ident::kNoId, &e, f ? EmbedTarget::face(f) : EmbedTarget{}), EditCode::Ok);
    return e;
  }
  /* a closed square of wires on the plane y = 0, embedded in f */
  std::vector<EdgeRef> square(FaceRef f, int64_t lo, int64_t hi)
  {
    const VertRef a = vert(f, {lo, 0, lo}), b = vert(f, {hi, 0, lo}), c = vert(f, {hi, 0, hi}), d = vert(f, {lo, 0, hi});
    return {edge(f, a, b), edge(f, b, c), edge(f, c, d), edge(f, d, a)};
  }
};

/* Corners the editor makes with no source are unset; corners it makes at an
 * existing vertex copy that vertex's corner. */
template <geom::CoordType C> void test_unset_new_corners()
{
  const PropagationRules rules = uv::propagation_rules("main");
  /* make_face: a panel over four wires, beside the box */
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    fill_main(fx.k);
    Editor<C> ed(fx.k, &fx.j, &rules);
    UvWires<C> w{ed};
    VertRef v[4];
    const test::I3 ps[4] = {{8, 0, 0}, {12, 0, 0}, {12, 0, 4}, {8, 0, 4}};
    for (int i = 0; i < 4; i++) {
      v[i] = w.vert(FaceRef(), ps[i]);
    }
    for (int i = 0; i < 4; i++) {
      w.edge(FaceRef(), v[i], v[(i + 1) % 4]);
    }
    const uint32_t sz[1] = {4};
    FaceRef f;
    EXPECT_EDIT(ed, ed.make_face(v, sz, ident::derive(ident::tag::TestOnly, std::string_view("uvpanel")), 0,
                                 ident::kNoId, ident::kNoId, &f),
                EditCode::Ok);
    UT_CHECK(unset_corners(fx.k) == 4 && fx.valid());
  }
  /* add_hole: a closed chain of wires becomes a hole loop */
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box({0, 0, 0}, {8, 8, 8}));
    fill_main(fx.k);
    Editor<C> ed(fx.k, &fx.j, &rules);
    UvWires<C> w{ed};
    const FaceRef wall = fx.face_with({{0, 0, 0}, {8, 0, 0}, {8, 0, 8}, {0, 0, 8}});
    const std::vector<EdgeRef> sq = w.square(wall, 3, 5);
    EXPECT_EDIT(ed, ed.add_hole(wall, std::span<const EdgeRef>(sq.data(), sq.size())), EditCode::Ok);
    UT_CHECK(unset_corners(fx.k) == 4 && fx.valid());
  }
  /* imprint of a closed chain: a hole loop and the island face filling it */
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    fill_main(fx.k);
    Editor<C> ed(fx.k, &fx.j, &rules);
    UvWires<C> w{ed};
    const FaceRef wall = fx.face_with({{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}});
    const std::vector<EdgeRef> sq = w.square(wall, 1, 3);
    FaceRef island;
    EXPECT_EDIT(ed, ed.imprint(wall, std::span<const EdgeRef>(sq.data(), sq.size()), &island), EditCode::Ok);
    UT_CHECK(unset_corners(fx.k) == 8 && fx.valid());
  }
  /* imprint of an open path, as split_face: the corners at its two inner
   * vertices are unset; those at its ends copy the parent's */
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    fill_main(fx.k);
    Editor<C> ed(fx.k, &fx.j, &rules);
    UvWires<C> w{ed};
    const FaceRef wall = fx.face_with({{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}});
    const VertRef a = fx.vert_at({0, 0, 0}), b = fx.vert_at({4, 0, 4});
    const VertRef p = w.vert(wall, {2, 0, 1}), q = w.vert(wall, {3, 0, 2});
    const EdgeRef chain[3] = {w.edge(wall, a, p), w.edge(wall, p, q), w.edge(wall, q, b)};
    const uint32_t corners0 = fx.k.coedges.live_count();
    EXPECT_EDIT(ed, ed.imprint(wall, std::span<const EdgeRef>(chain, 3)), EditCode::Ok);
    UT_CHECK(fx.k.coedges.live_count() == corners0 + 6);
    UT_CHECK(unset_corners(fx.k) == 4 && fx.valid());
  }
  /* split_face and connect_loops: every new corner is at an existing vertex
   * and copies its corner there */
  {
    test::Fixture<C> fx;
    UT_CHECK(fx.box());
    fill_main(fx.k);
    Editor<C> ed(fx.k, &fx.j, &rules);
    const FaceRef wall = fx.face_with({{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}});
    EXPECT_EDIT(ed, ed.split_face(wall, fx.vert_at({0, 0, 0}), fx.vert_at({4, 0, 4})), EditCode::Ok);
    UT_CHECK(unset_corners(fx.k) == 0 && fx.valid());
  }
  {
    const test::CutCase c = test::cut_cases()[0]; /* the ring */
    test::Fixture<C> fx;
    UT_CHECK(test::sheet<C>(fx, c.face, c.fill));
    fill_main(fx.k);
    Editor<C> ed(fx.k, &fx.j, &rules);
    const FaceRef f = fx.face_with({c.path.front(), c.path.back()});
    const uint32_t corners0 = fx.k.coedges.live_count();
    EXPECT_EDIT(ed, ed.connect_loops(f, test::verts_at(fx, c.path)), EditCode::Ok);
    UT_CHECK(fx.k.coedges.live_count() == corners0 + 4);
    UT_CHECK(unset_corners(fx.k) == 0 && fx.valid());
  }
}

/* ---- seams through join_edge: OR ---- */

template <geom::CoordType C> void test_seam_or()
{
  UvTestMesh m = two_quads();
  linear_layout(m, "main", uv_main).seams.append({1, 4});
  linear_layout(m, "UVMap.001", uv_alt);
  Complex<C> k;
  UvBuildReport rep;
  UT_CHECK(test::build_complex(m, k, rep));
  if (!rep.ok()) {
    return;
  }
  RegionReport rr;
  UT_CHECK(build_regions(k, rr));
  PropagationRules rules = uv::propagation_rules("main");
  uv::add_propagation_rules(rules, "UVMap.001");
  {
    const ColumnRule *r = rules.find(Grp::Edges, "uv.main.seam");
    UT_CHECK(r && r->merge == litestl::attr::MixPolicy::Custom && r->custom && r->split &&
             *r->split == litestl::attr::MixPolicy::CopyFirst);
  }
  Journal<C> j;
  Editor<C> ed(k, &j, &rules);
  VertRef mid;
  EdgeRef e1 = edge_between(k, VertRef(rep.vert_of[1]), VertRef(rep.vert_of[4])), e2;
  EXPECT_EDIT(ed, ed.split_edge(e1, point<C>(1, 0.5, 0), &mid, &e2), EditCode::Ok);
  UT_CHECK(LayoutView::of(k, "main").is_seam(e1.i) && LayoutView::of(k, "main").is_seam(e2.i));
  const int col = k.edges.group().index_of("uv.main.seam");
  UT_CHECK(col >= 0);
  const uint8_t no = 0;
  auto clear_seam = [&](EdgeRef e) {
    EXPECT_EDIT(ed, ed.set_attr(Grp::Edges, e.i, uint32_t(col), std::span<const uint8_t>(&no, 1)), EditCode::Ok);
  };
  /* which half is cleared: e2, e1 (one is the survivor, the other is
   * absorbed), or both */
  const int cases[3][2] = {{0, 1}, {1, 0}, {1, 1}};
  for (const auto &cs : cases) {
    const ident::PersistentId h0 = test::h(k);
    uint32_t edits = 0;
    if (cs[0]) {
      clear_seam(e1);
      edits++;
    }
    if (cs[1]) {
      clear_seam(e2);
      edits++;
    }
    EdgeRef joined;
    EXPECT_EDIT(ed, ed.join_edge(mid, &joined), EditCode::Ok);
    edits++;
    const bool want = !(cs[0] && cs[1]);
    UT_CHECK(LayoutView::of(k, "main").is_seam(joined.i) == want);
    UT_CHECK(!LayoutView::of(k, "UVMap.001").is_seam(joined.i));
    k.coedges.for_each_live([&](uint32_t c) {
      const double3 p = world(k, k.start_vert(CoedgeRef(c)));
      UT_CHECK(same_bits(LayoutView::of(k, "main").uv(c), uv_main(p)));
    });
    const ident::PersistentId h1 = test::h(k);
    EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
    UT_CHECK(test::h(k) == h1);
    for (uint32_t i = 0; i < edits; i++) {
      EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
    }
    UT_CHECK(test::h(k) == h0);
  }
  UT_CHECK(valid_global(k));
}
template <geom::CoordType C> void run()
{
  test_propagation<C>();
  test_unset_interp<C>();
  test_unset_new_corners<C>();
  test_seam_or<C>();
}

} // namespace

int main()
{
  register_column_types();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  return ut_test_end();
}
