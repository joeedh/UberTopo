/* Editor::split_edges: edges split at fractions of their length, many cuts as
 * one primitive (plan 2026-12-27-mesh-bands, stage 2). Without coredcc. */

#include "ubertopo/ident/id.h"
#include "ubertopo/topo/edit/editor.h"

#include "litestl/attr/column.h"
#include "support/edit_fixture.h"
#include "support/turned.h"
#include "ut_test.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <random>
#include <set>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::topo;
using ident::PersistentId;
using test::Fixture;
using test::h;
using test::I3;
using test::pt;

namespace {

using litestl::attr::Column;

template <geom::CoordType C> std::vector<EdgeRef> live_edges(const Complex<C> &k)
{
  std::vector<EdgeRef> out;
  k.edges.for_each_live([&](uint32_t e) { out.push_back(EdgeRef(e)); });
  return out;
}

/* ---- every edge of a box in quarters, for all coordinate types ---- */
template <geom::CoordType C> void test_quarters()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const PersistentId h0 = h(fx.k);
  std::vector<EdgeCut> cuts;
  for (const EdgeRef e : live_edges(fx.k)) {
    for (const double t : {0.25, 0.5, 0.75}) {
      cuts.push_back({e, t});
    }
  }
  litestl::util::Vector<VertRef> made;
  const uint32_t undo0 = fx.j.undo_count();
  EXPECT_EDIT(ed, ed.split_edges(cuts, &made), EditCode::Ok);
  UT_CHECK(fx.j.undo_count() == undo0 + 1);
  UT_CHECK(made.size() == 36);
  UT_CHECK(live_edges(fx.k).size() == 48);
  UT_CHECK(!fx.k.regions_dirty); /* exactly planar before and after */
  UT_CHECK(fx.valid());
  /* the points, in the order of the cuts */
  const EdgeRef e = cuts[0].edge;
  const auto vs = fx.k.edge_verts(e);
  UT_CHECK(vs[1] == made[0]);
  const auto a = geom::to_double3<C>(fx.k.pos(vs[0])), p1 = geom::to_double3<C>(fx.k.pos(made[0])),
             p3 = geom::to_double3<C>(fx.k.pos(made[2]));
  for (int i = 0; i < 3; i++) {
    UT_CHECK(p3[i] - a[i] == 3 * (p1[i] - a[i]));
  }
  const PersistentId h1 = h(fx.k);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  UT_CHECK(h(fx.k) == h0 && fx.valid());
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(h(fx.k) == h1 && fx.valid());
}

/* ---- the same keys whatever the order of the edges ---- */
void test_order()
{
  PersistentId want{};
  for (int round = 0; round < 4; round++) {
    Fixture<double> fx;
    UT_CHECK(fx.box());
    Editor<double> ed(fx.k, &fx.j);
    std::vector<EdgeRef> es = live_edges(fx.k);
    std::mt19937 rng(round);
    if (round) {
      std::shuffle(es.begin(), es.end(), rng);
    }
    std::vector<EdgeCut> cuts;
    for (const EdgeRef e : es) {
      cuts.push_back({e, 0.3});
      cuts.push_back({e, 0.6});
    }
    EXPECT_EDIT(ed, ed.split_edges(cuts), EditCode::Ok);
    /* the keys alone: the rows and the cycles' starts differ */
    std::vector<PersistentId> ids;
    fx.k.verts.for_each_live([&](uint32_t v) { ids.push_back(fx.k.vert_id(VertRef(v))); });
    fx.k.edges.for_each_live([&](uint32_t e) { ids.push_back(fx.k.edge_id(EdgeRef(e))); });
    std::sort(ids.begin(), ids.end());
    ident::Hasher128 hash(ident::tag::TestOnly);
    for (const PersistentId id : ids) {
      hash.h128(id);
    }
    const PersistentId got = hash.finish();
    UT_CHECK(round == 0 || got == want);
    want = got;
  }
}

/* ---- values: vertices, corners on both sides of a seam, and edges ---- */
void test_values()
{
  Fixture<double> fx;
  UT_CHECK(fx.box());
  Complex<double> &k = fx.k;
  auto *heat = k.verts.group().ensure<Column<double>>("heat");
  auto *u = k.coedges.group().ensure<Column<double>>("u");
  auto *length = k.edges.group().ensure<Column<double>>("length");
  auto *seam = k.edges.group().ensure<litestl::attr::BoolColumn>("seam");
  if (!heat || !u || !length || !seam) {
    UT_CHECK(false);
    return;
  }
  PropagationRules rules;
  rules.conserved(Grp::Edges, "length");
  Editor<double> ed(k, &fx.j, &rules);
  const EdgeRef e = fx.edge_between({0, 0, 0}, {4, 0, 0});
  const VertRef a = k.edge_verts(e)[0], b = k.edge_verts(e)[1];
  heat->set(a.i, 10);
  heat->set(b.i, 20);
  length->set(e.i, 8);
  seam->set(e.i, true);
  /* each face has values of its own at the edge's ends */
  double base = 100;
  std::vector<std::pair<FaceRef, double>> bases;
  k.for_each_radial(e, [&](CoedgeRef c) {
    const CoedgeRef ca = k.start_vert(c) == a ? c : k.next(c), cb = k.start_vert(c) == a ? k.next(c) : c;
    u->set(ca.i, base);
    u->set(cb.i, base + 1);
    bases.push_back({k.face_of(c), base});
    base += 100;
  });
  UT_CHECK(bases.size() == 2);
  const std::vector<EdgeCut> cuts = {{e, 0.25}, {e, 0.5}, {e, 0.875}};
  litestl::util::Vector<VertRef> made;
  EXPECT_EDIT(ed, ed.split_edges(cuts, &made), EditCode::Ok);
  std::vector<VertRef> along = {a, made[0], made[1], made[2], b};
  const double t[] = {0, 0.25, 0.5, 0.875, 1};
  for (int i = 0; i < 5; i++) {
    UT_CHECK((*heat)[along[i].i] == 10 + 10 * t[i]);
  }
  for (const auto &[f, from] : bases) {
    int seen = 0;
    k.for_each_loop(f, [&](LoopRef l) {
      k.for_each_coedge(l, [&](CoedgeRef c) {
        for (int i = 0; i < 5; i++) {
          if (k.start_vert(c) == along[i]) {
            seen++;
            UT_CHECK((*u)[c.i] == from + t[i]);
          }
        }
      });
    });
    UT_CHECK(seen == 5);
  }
  double sum = 0;
  int seams = 0;
  for (const EdgeRef x : live_edges(k)) {
    if ((*seam)[x.i]) {
      seams++;
      sum += (*length)[x.i];
    }
  }
  UT_CHECK(seams == 4 && sum == 8);
  UT_CHECK(fx.valid());
}

/* ---- an edge that comes back with the key it had: the keys get a number ---- */
void test_key_taken()
{
  Fixture<double> fx;
  UT_CHECK(fx.box());
  Complex<double> &k = fx.k;
  EditorOptions opt;
  opt.validate = ValidateMode::None; /* the edge that comes back lies on the pieces; only the keys matter here */
  Editor<double> ed(k, &fx.j, nullptr, opt);
  const EdgeRef e = fx.edge_between({0, 0, 0}, {4, 0, 0});
  const VertRef a = k.edge_verts(e)[0], b = k.edge_verts(e)[1];
  const PersistentId eid = k.edge_id(e);
  EdgeCut cut{e, 0.5};
  EXPECT_EDIT(ed, ed.split_edges({&cut, 1}), EditCode::Ok);
  for (int i = 0; i < 3; i++) {
    EXPECT_EDIT(ed, ed.make_edge(a, b, ident::kNoId, &cut.edge), EditCode::Ok);
    UT_CHECK(k.edge_id(cut.edge) == eid);
    EXPECT_EDIT(ed, ed.split_edges({&cut, 1}), EditCode::Ok);
  }
  std::set<PersistentId> ids;
  uint32_t n = 0;
  k.edges.for_each_live([&](uint32_t x) { ids.insert(k.edge_id(EdgeRef(x))), n++; });
  k.verts.for_each_live([&](uint32_t x) { ids.insert(k.vert_id(VertRef(x))), n++; });
  UT_CHECK(ids.size() == n);
  const PersistentId h1 = h(k);
  EXPECT_EDIT(ed, ed.undo(), EditCode::Ok);
  EXPECT_EDIT(ed, ed.redo(), EditCode::Ok);
  UT_CHECK(h(k) == h1); /* redo finds the same keys */
}

/* ---- slanted edges with double coordinates; other types refuse them ---- */
void test_slanted()
{
  std::mt19937 rng(7);
  for (int round = 0; round < 40; round++) {
    ops_test::Lists l;
    l.box({0, 0, 0}, {4, 3, 2});
    l.box({4, 0, 0}, {7, 3, 2}); /* two boxes that share a wall */
    l.faces.erase(l.faces.begin() + 6);
    const double far = round % 2 ? 1000 : 0;
    ops_test::Shuffled m(ops_test::random_turn(rng, far)(l), uint32_t(round));
    std::vector<EdgeCut> cuts;
    for (const EdgeRef e : live_edges(m.k)) {
      const int n = 1 + int(rng() % 5);
      for (int i = 1; i <= n; i++) {
        cuts.push_back({e, (i + ops_test::between(rng, -0.3, 0.3)) / (n + 1)});
      }
    }
    const PersistentId h0 = h(m.k);
    EXPECT_EDIT(m.ed, m.ed.split_edges(cuts), EditCode::Ok);
    UT_CHECK(m.valid(m.ed));
    const PersistentId h1 = h(m.k);
    EXPECT_EDIT(m.ed, m.ed.undo(), EditCode::Ok);
    if (h(m.k) != h0) { /* the regions' own step */
      EXPECT_EDIT(m.ed, m.ed.undo(), EditCode::Ok);
      UT_CHECK(h(m.k) == h0);
      EXPECT_EDIT(m.ed, m.ed.redo(), EditCode::Ok);
    }
    EXPECT_EDIT(m.ed, m.ed.redo(), EditCode::Ok);
    UT_CHECK(h(m.k) == h1);
  }
}

/* ---- edges that lean by a few rounding steps, so that many cuts share a coordinate with an end ---- */
double steps_from(double x, int n)
{
  for (int i = 0; i < std::abs(n); i++) {
    x = std::nextafter(x, n > 0 ? 1e300 : -1e300);
  }
  return x;
}

void test_leaning()
{
  for (int turn = 0; turn < 3; turn++) {
    for (int lean = -3; lean <= 3; lean++) {
      for (const double from : {0.0, 1000.0}) {
        /* one face, square to an axis; its first side leans */
        const auto at = [&](double x, double y) {
          ops_test::V3 p;
          p[turn] = x, p[(turn + 1) % 3] = y, p[(turn + 2) % 3] = 0;
          return p;
        };
        ops_test::Lists l;
        l.quad(at(4, from), at(8, from), at(8, from + 4), at(steps_from(4, lean), from + 4));
        ops_test::Shuffled m(l, uint32_t(lean + 4));
        const PersistentId h0 = h(m.k);

        /* two cuts on one point, and a cut on an end */
        const std::vector<EdgeRef> es = live_edges(m.k);
        for (const EdgeRef e : es) {
          const std::vector<EdgeCut> same = {{e, 0.3}, {e, std::nextafter(0.3, 1.0)}};
          const std::vector<EdgeCut> start = {{e, 1e-30}, {e, 0.5}}, end = {{e, 0.5}, {e, 1 - 0x1p-53}};
          const auto vs = m.k.edge_verts(e);
          const double y0 = m.k.pos(vs[0])[(turn + 1) % 3], y1 = m.k.pos(vs[1])[(turn + 1) % 3];
          if (from > 0 && y0 != y1) {
            EXPECT_EDIT(m.ed, m.ed.split_edges(same), EditCode::NotOnEdge);
            EXPECT_EDIT(m.ed, m.ed.split_edges(start), EditCode::NotOnEdge);
            EXPECT_EDIT(m.ed, m.ed.split_edges(end), EditCode::NotOnEdge);
          }
        }
        UT_CHECK(h(m.k) == h0);

        std::vector<EdgeCut> cuts;
        std::vector<std::array<VertRef, 2>> ends;
        const int n = 50;
        for (const EdgeRef e : es) {
          ends.push_back({m.k.edge_verts(e)[0], m.k.edge_verts(e)[1]});
          for (int i = 1; i <= n; i++) {
            cuts.push_back({e, double(i) / (n + 1)});
          }
        }
        litestl::util::Vector<VertRef> made;
        EXPECT_EDIT(m.ed, m.ed.split_edges(cuts, &made), EditCode::Ok);
        UT_CHECK(m.valid(m.ed) && made.size() == cuts.size());
        for (size_t e = 0; e < es.size() && made.size() == cuts.size(); e++) {
          const auto a = m.k.pos(ends[e][0]), b = m.k.pos(ends[e][1]);
          auto last = a;
          for (int i = 0; i <= n; i++) { /* no coordinate turns back, and each point is a new one */
            const auto p = i < n ? m.k.pos(made[int(e) * n + i]) : b;
            bool moved = false;
            for (int c = 0; c < 3; c++) {
              UT_CHECK(a[c] <= b[c] ? last[c] <= p[c] && p[c] <= b[c] : last[c] >= p[c] && p[c] >= b[c]);
              moved = moved || last[c] != p[c];
            }
            UT_CHECK(moved);
            last = p;
          }
        }
        const PersistentId h1 = h(m.k);
        EXPECT_EDIT(m.ed, m.ed.undo(), EditCode::Ok);
        UT_CHECK(h(m.k) == h0);
        EXPECT_EDIT(m.ed, m.ed.redo(), EditCode::Ok);
        UT_CHECK(h(m.k) == h1);
      }
    }
  }

  /* an edge 8 steps long: it has room for 7 new corners, not for 15 */
  ops_test::Lists l;
  l.quad({4, 1, 0}, {8, 1, 0}, {8, 3, 0}, {steps_from(4, -1), steps_from(1, 8), 0});
  ops_test::Shuffled m(l, 0);
  const EdgeRef e = m.ed.find_edge(m.vert(3), m.vert(0));
  UT_CHECK(bool(e));
  std::vector<EdgeCut> many, few;
  for (int i = 1; i < 16; i++) {
    many.push_back({e, i / 16.0});
    if (i % 2 == 0) {
      few.push_back({e, i / 16.0});
    }
  }
  EXPECT_EDIT(m.ed, m.ed.split_edges(many), EditCode::NotOnEdge);
  EXPECT_EDIT(m.ed, m.ed.split_edges(few), EditCode::Ok);
  UT_CHECK(m.valid(m.ed));
}

/* The other coordinate types keep only points that are exactly on the edge. */
template <geom::CoordType C> void test_leaning_exact()
{
  const auto less = [](int steps) {
    if constexpr (std::is_same_v<C, float>) {
      return 4096.0f - 0x1p-12f * float(steps);
    }
    else {
      return C(4096 - steps);
    }
  };
  for (const int lean : {1, 2}) {
    Complex<C> k;
    Journal<C> j;
    Builder<C> b;
    const auto id = [](const char *s) { return ident::derive(ident::tag::TestOnly, std::string_view(s)); };
    const uint32_t vs[4] = {b.vertex(id("a"), {C(4096), C(0), C(0)}), b.vertex(id("b"), {C(8192), C(0), C(0)}),
                            b.vertex(id("c"), {C(8192), C(4096), C(0)}), b.vertex(id("d"), {less(lean), C(4096), C(0)})};
    b.face(id("f"), {{vs[0], vs[1], vs[2], vs[3]}});
    BuildReport br;
    RegionReport rr;
    UT_CHECK(b.build(k, br) && build_regions(k, rr));
    Editor<C> ed(k, &j);
    EdgeRef e;
    k.edges.for_each_live([&](uint32_t x) {
      const auto v = k.edge_verts(EdgeRef(x));
      const auto p = geom::to_double3<C>(k.pos(v[0])), q = geom::to_double3<C>(k.pos(v[1]));
      e = p[0] != q[0] && p[1] != q[1] ? EdgeRef(x) : e;
    });
    UT_CHECK(bool(e));
    const PersistentId h0 = h(k);
    const EdgeCut quarter{e, 0.25}, half{e, 0.5};
    EXPECT_EDIT(ed, ed.split_edges({&quarter, 1}), EditCode::NotOnEdge);
    EXPECT_EDIT(ed, ed.split_edges({&half, 1}), lean == 2 ? EditCode::Ok : EditCode::NotOnEdge);
    UT_CHECK((h(k) == h0) == (lean == 1));
    UT_CHECK(validate(k, ValidateLevel::Global).ok());
  }
}

/* ---- an exact coordinate, wires, and refusals that change nothing ---- */
template <geom::CoordType C> void test_refusals()
{
  Fixture<C> fx;
  UT_CHECK(fx.box());
  Editor<C> ed(fx.k, &fx.j);
  const std::vector<EdgeRef> es = live_edges(fx.k);
  const PersistentId h0 = h(fx.k);
  const auto refuse = [&](std::vector<EdgeCut> cuts, EditCode want) {
    EXPECT_EDIT(ed, ed.split_edges(cuts), want);
    UT_CHECK(h(fx.k) == h0);
  };
  refuse({}, EditCode::BadArgument);
  refuse({{es[0], 0}}, EditCode::NotOnEdge);
  refuse({{es[0], 1}}, EditCode::NotOnEdge);
  refuse({{es[0], NAN}}, EditCode::NotOnEdge);
  refuse({{es[0], 0.5}, {es[0], 0.25}}, EditCode::NotOnEdge);
  refuse({{es[0], 0.5}, {es[0], 0.5}}, EditCode::NotOnEdge);
  refuse({{es[0], 1e-30}}, EditCode::NotOnEdge);
  refuse({{es[0], 0.5}, {es[1], 0.5}, {es[0], 0.75}}, EditCode::BadArgument);
  refuse({{es[0], 0.5, 3, 0}}, EditCode::BadArgument);
  refuse({{es[1], 0.5}, {EdgeRef(fx.k.edges.capacity() + 9), 0.5}}, EditCode::DeadElement);
}

void test_exact_and_wires()
{
  Fixture<double> fx;
  UT_CHECK(fx.box());
  Complex<double> &k = fx.k;
  Editor<double> ed(k, &fx.j);
  const EdgeRef e = fx.edge_between({0, 0, 0}, {4, 0, 0});
  const double x0 = k.pos(k.edge_verts(e)[0])[0], x1 = k.pos(k.edge_verts(e)[1])[0];
  const double at = x0 + (x1 - x0) / 3;
  const EdgeCut cut{e, 1.0 / 3, 0, at};
  litestl::util::Vector<VertRef> made;
  EXPECT_EDIT(ed, ed.split_edges({&cut, 1}, &made), EditCode::Ok);
  UT_CHECK(k.pos(made[0])[0] == at && k.pos(made[0])[1] == 0);
  UT_CHECK(fx.valid());

  VertRef a, b;
  EdgeRef w;
  const auto id = [](const char *s) { return ident::derive(ident::tag::TestOnly, std::string_view(s)); };
  EXPECT_EDIT(ed, ed.make_vertex(pt<double>({9, 9, 9}), id("a"), &a), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<double>({13, 9, 9}), id("b"), &b), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_edge(a, b, ident::kNoId, &w, EmbedTarget{EmbedTarget::Kind::Region, 0}), EditCode::Ok);
  const std::vector<EdgeCut> cuts = {{w, 0.25}, {w, 0.75}};
  EXPECT_EDIT(ed, ed.split_edges(cuts, &made), EditCode::Ok);
  UT_CHECK(made.size() == 3);
  UT_CHECK(k.vert_container(made[2]) == k.edges.get<".e.container">()[w.i]);
  UT_CHECK(fx.valid());
}

} // namespace

int main()
{
  test_quarters<double>();
  test_quarters<float>();
  test_quarters<geom::Lattice>();
  test_order();
  test_values();
  test_key_taken();
  test_slanted();
  test_leaning();
  test_leaning_exact<float>();
  test_leaning_exact<geom::Lattice>();
  test_refusals<double>();
  test_refusals<float>();
  test_refusals<geom::Lattice>();
  test_exact_and_wires();
  return ut_test_end();
}
