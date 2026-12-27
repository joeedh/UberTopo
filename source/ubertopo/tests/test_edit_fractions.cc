/* Editor::split_edges: edges split at fractions of their length, many cuts as
 * one primitive (plan 2026-12-27-mesh-bands, stage 2). Without coredcc. */

#include "ubertopo/ident/id.h"
#include "ubertopo/topo/edit/editor.h"

#include "litestl/attr/column.h"
#include "support/edit_fixture.h"
#include "support/turned.h"
#include "ut_test.h"

#include <algorithm>
#include <cmath>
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
  test_refusals<double>();
  test_refusals<float>();
  test_refusals<geom::Lattice>();
  test_exact_and_wires();
  return ut_test_end();
}
