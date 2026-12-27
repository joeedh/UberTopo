/* ops/bands (plan 2026-12-27-mesh-bands, stage 2), what the bands are for and what is refused: twists and bends after
 * the cuts, values and the solid and empty marks, float and quantized coordinates, points, wires and curves in the way,
 * and wrong calls. No coredcc. */

#include "ubertopo/ops/primitives.h"
#include "ubertopo/topo/occupancy.h"

#include "support/bands_fixture.h"
#include "support/curve_fixture.h"
#include "support/road_sheet.h"

using namespace ubertopo;
using ident::PersistentId;
using namespace ops_test;
using litestl::attr::Column;
using topo::EdgeRef;
using topo::EditCode;
using topo::EmbedTarget;
using topo::FaceRef;
using topo::Grp;
using topo::VertRef;

namespace {

PersistentId pid(std::string_view name, uint32_t i = 0)
{
  return ident::derive(ident::tag::TestOnly, name, i);
}
Lists box(double x, double y, double z)
{
  Lists l;
  l.box({0, 0, 0}, {x, y, z});
  return l;
}

/* a bar that was cut twists and bends as one that was built of bands */
void test_bends()
{
  const double plates[3] = {0.9936, 0.9996, 1.0000};
  for (int i = 0; i < 3; i++) {
    const int n = 4 << (2 * i);
    for (const double thick : {4.0, 0.2}) {
      const Outline o = rectangle(4, thick);
      Shuffled m(bar(o, 10, 1), uint32_t(i + 1));
      m.ed.options().validate = topo::ValidateMode::OnCommit;
      ops::CutBandsResult r;
      UT_CHECK(cut(m.ed, every_face(m.k), bands({0, 0, 1}, uint32_t(n)), r) == EditCode::Ok);
      ops::TriangulateResult t;
      UT_CHECK(split_and_move(m, m.ed, twist(45, 10), t) == EditCode::Ok && m.valid(m.ed));
      const double got = volume(m.k) / (area(o) * 10);
      if (!(std::fabs(got - plates[i]) < 1e-4)) {
        fprintf(stderr, "  twisted, %d bands: %.4f, not %.4f\n", n, got, plates[i]);
        UT_CHECK(false);
      }
    }
  }
  /* a wall with windows bent to a quarter of a circle: its middle keeps its length, so its volume stays */
  Shuffled wall(box(20, 1, 6), 1);
  ops::BandCuts c = bands({1, 0, 0}, 80);
  Made windows(tunnels({{0, 0}, {20, 0}, {20, 6}, {0, 6}}, {square(5, 3, 1), diamond(12, 3, 1.5)}, 1), "wall");
  topo::Editor<double> ed(windows.k, &windows.j);
  ed.options().validate = topo::ValidateMode::OnCommit;
  const double v0 = volume(windows.k), radius = 40 / kPi;
  ops::CutBandsResult r;
  UT_CHECK(cut(ed, every_face(windows.k), c, r) == EditCode::Ok);
  const Bend bend = [&](const V3 &p) {
    const double a = p[0] / radius, d = radius - (p[2] - 0.5);
    return V3{d * std::sin(a), p[1], radius - d * std::cos(a)};
  };
  ops::TriangulateResult t;
  UT_CHECK(split_and_move(windows, ed, bend, t) == EditCode::Ok && windows.valid(ed));
  UT_CHECK(std::fabs(volume(windows.k) / v0 - 1) < 2e-4);
  /* without bands there is nothing to bend */
  UT_CHECK(split_and_move(wall, wall.ed, bend, t) == EditCode::Ok && std::fabs(volume(wall.k) / 120 - 1) > 0.05);
}

/* the values of faces, sides, corners, edges and vertices, and keys */
void test_values()
{
  Made m(tunnels(regular(7, 5), {diamond(0, 0, 1.5)}, 4), "values");
  auto &k = m.k;
  auto *paint = k.faces.group().ensure<Column<double>>("paint", 0.0);
  auto *side = topo::group_of(k, Grp::Sides).ensure<Column<uint32_t>>("side", 0u);
  auto *u = k.coedges.group().ensure<Column<double>>("u", 0.0);
  auto *crease = k.edges.group().ensure<Column<float>>("crease", 0.5f);
  auto *heat = k.verts.group().ensure<Column<double>>("heat", 0.0);
  const auto linear = [&](VertRef v) {
    const auto &p = k.pos(v);
    return p[0] + 2 * p[1] - 3 * p[2];
  };
  std::map<Id, uint32_t> number; /* a source face by its id */
  std::map<Id, uint32_t> verts, edges;
  k.faces.for_each_live([&](uint32_t f) {
    number[id_of(k.face_id(FaceRef(f)))] = f;
    paint->set(f, 1), side->set(2 * f, 1000 + 2 * f), side->set(2 * f + 1, 1001 + 2 * f);
    k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) { /* every edge is a seam */
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { u->set(c.i, 1000.0 * f + linear(k.start_vert(c))); });
    });
  });
  k.edges.for_each_live([&](uint32_t e) { crease->set(e, 2.0f), edges[id_of(k.edge_id(EdgeRef(e)))] = e; });
  k.verts.for_each_live([&](uint32_t v) { heat->set(v, linear(VertRef(v))), verts[id_of(k.vert_id(VertRef(v)))] = v; });
  const uint32_t before = m.live(Grp::Verts);
  topo::PropagationRules rules;
  rules.conserved(Grp::Faces, "paint");
  topo::Editor<double> ed(k, &m.j, &rules);
  ops::CutBandsResult r;
  UT_CHECK(cut(ed, every_face(k), bands({1, 0.2, 0.4}, 9), r) == EditCode::Ok && m.valid(ed));
  std::map<uint32_t, double> total;
  for (size_t i = 0; i < r.pieces.face_ids.size(); i++) {
    const uint32_t f = ed.find_id(Grp::Faces, r.pieces.face_ids[i]).row, from = number[id_of(r.pieces.source_ids[i])];
    UT_CHECK((*side)[2 * f] == 1000 + 2 * from && (*side)[2 * f + 1] == 1001 + 2 * from);
    total[from] += (*paint)[f];
    k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        UT_CHECK(std::fabs((*u)[c.i] - 1000.0 * from - linear(k.start_vert(c))) < 1e-10 * 10000);
      });
    });
  }
  for (const auto &[f, sum] : total) {
    UT_CHECK(std::fabs(sum - 1) < 1e-12);
  }
  uint32_t kept = 0;
  k.verts.for_each_live([&](uint32_t v) {
    UT_CHECK(std::fabs((*heat)[v] - linear(VertRef(v))) < 1e-12 * 100);
    const auto it = verts.find(id_of(k.vert_id(VertRef(v))));
    kept += it != verts.end() && it->second == v;
  });
  UT_CHECK(kept == before && m.live(Grp::Verts) == before + r.vert_ids.size());
  /* pieces of old edges are creased, edges across faces aren't; uncut edges keep their keys */
  uint32_t creased = 0, across = 0;
  k.edges.for_each_live([&](uint32_t e) {
    creased += (*crease)[e] == 2.0f, across += (*crease)[e] == 0.5f;
    UT_CHECK((*crease)[e] == 2.0f || !edges.count(id_of(k.edge_id(EdgeRef(e)))));
  });
  UT_CHECK(creased == edges.size() + r.vert_ids.size() && across > 0);
}

/* two rooms that share a wall, one marked solid and one empty; the cuts go through both, then beside the wall */
void test_marks()
{
  Lists l;
  l.box({0, 0, 0}, {4, 4, 4});
  l.box({4, 0, 0}, {7, 4, 4});
  l.faces.erase(l.faces.begin() + 6);
  Shuffled m(l, 1);
  const auto inside = [&](double x) { /* the region behind the end at @p x */
    const auto &rs = m.k.faces.get<".f.region">()[m.face_on(0, x).i];
    return topo::RegionRef(rs[0] ? rs[0] : rs[1]);
  };
  UT_CHECK(topo::set_occupancy(m.k, inside(0), topo::Occupancy::Solid) &&
           topo::set_occupancy(m.k, inside(7), topo::Occupancy::Empty));
  UT_CHECK(cuts_well(m, m.ed, bands({0, 0, 1}, 3), "two rooms"));
  UT_CHECK(cuts_well(m, m.ed, places({1, 0, 0}, {3.5, 4.5}), "beside the wall"));
  const auto end = [&](double x) { /* a piece of the end */
    topo::RegionRef out;
    m.k.faces.for_each_live([&](uint32_t f) {
      bool on = true;
      m.k.for_each_loop(FaceRef(f), [&](topo::LoopRef lp) {
        m.k.for_each_coedge(lp, [&](topo::CoedgeRef c) { on = on && m.k.pos(m.k.start_vert(c))[0] == x; });
      });
      const auto &rs = m.k.faces.get<".f.region">()[f];
      out = on ? topo::RegionRef(rs[0] ? rs[0] : rs[1]) : out;
    });
    return out;
  };
  UT_CHECK(topo::occupancy(m.k, end(0)) == topo::Occupancy::Solid);
  UT_CHECK(topo::occupancy(m.k, end(7)) == topo::Occupancy::Empty);
}

/* refused with @p code and @p words, with nothing changed and the lists empty */
template <geom::CoordType C>
bool refuses(topo::Complex<C> &k, topo::Journal<C> &j, topo::Editor<C> &ed, const std::vector<FaceRef> &fs,
             const ops::BandCuts &c, EditCode code, const char *words, PersistentId id = ident::kNoId)
{
  const PersistentId h0 = content_hash(k);
  const uint32_t steps = j.undo_count();
  ops::CutBandsResult r;
  const EditCode got = ops::cut_bands<C>(ed, {fs.data(), fs.size()}, c, r);
  const std::string said = r.message + (r.pieces.issue.detail ? r.pieces.issue.detail : "");
  const size_t listed = r.pieces.face_ids.size() + r.pieces.source_ids.size() + r.vert_ids.size() + r.pieces.rows.size();
  const bool ok = got == code && r.pieces.issue.code == code && r.pieces.issue.id == id &&
                  said.find(words) != std::string::npos && listed + r.cuts == 0 && content_hash(k) == h0 &&
                  j.undo_count() == steps;
  if (!ok) {
    fprintf(stderr, "  %s: \"%s\", not %s: \"%s\"\n", topo::edit_code_name(got), said.c_str(),
            topo::edit_code_name(code), words);
  }
  return ok;
}

void test_wrong_calls()
{
  Shuffled m(box(4, 4, 10), 1);
  const auto wrong = [&](const ops::BandCuts &c, const char *words) {
    return refuses(m.k, m.j, m.ed, every_face(m.k), c, EditCode::BadArgument, words);
  };
  const auto part = [](std::optional<double> from, std::optional<double> to, uint32_t n) {
    ops::BandCuts c = bands({0, 0, 1}, n);
    c.from = from, c.to = to;
    return c;
  };
  UT_CHECK(wrong(bands({0, 0, 0}, 4), "`along` has no length") && wrong(bands({0, 0, NAN}, 4), "no length"));
  UT_CHECK(wrong(bands({0, 0, 1}, 0), "give `count`") && wrong(bands({0, 0, 1}, 1), "needs no cut"));
  ops::BandCuts both = bands({0, 0, 1}, 4);
  both.at = {3};
  UT_CHECK(wrong(both, "can't be combined"));
  both.count = 0, both.from = 1;
  UT_CHECK(wrong(both, "can't be combined"));
  UT_CHECK(wrong(part(-1, 5, 4), "`from` is -1, but along this direction the faces reach from 0 to 10"));
  UT_CHECK(wrong(part(1, 11, 4), "`to` is 11, but") && wrong(part(20, {}, 4), "`from` is 20"));
  UT_CHECK(wrong(part({}, -3, 4), "`to` is -3") && wrong(part(5, 5, 4), "must be below"));
  UT_CHECK(wrong(part(6, 5, 4), "must be below") && wrong(part(NAN, 5, 4), "finite"));
  UT_CHECK(wrong(places({0, 0, 1}, {5, 12}), "a place in `at` is 12, but along this direction"));
  UT_CHECK(wrong(places({0, 0, 1}, {5, 3, 5}), "the place 5 is in `at` twice"));
  UT_CHECK(wrong(places({0, 0, 1}, {INFINITY}), "finite"));
  UT_CHECK(wrong(places({0, 0, 1}, {5, 5 + 1e-14}), "closer to each other"));
  UT_CHECK(wrong(places({0, 0, 1}, {0, 10}), "no cut meets these faces"));
  UT_CHECK(wrong(bands({0, 0, 1}, 1002), "more than 1000") && wrong(bands({0, 0, 1}, 4000000000u), "more than 1000"));
  std::vector<double> many;
  for (int i = 1; i < 1002; i++) {
    many.push_back(i * 0.009);
  }
  UT_CHECK(wrong(places({0, 0, 1}, many), "more than 1000"));

  const FaceRef top = m.face_on(2, 10), front = m.face_on(1, 0);
  const auto faces = [&](const std::vector<FaceRef> &fs, EditCode c, const char *words, PersistentId id) {
    return refuses(m.k, m.j, m.ed, fs, bands({0, 0, 1}, 4), c, words, id);
  };
  UT_CHECK(faces({}, EditCode::BadArgument, "no faces", ident::kNoId));
  UT_CHECK(faces({front, top, front}, EditCode::BadArgument, "twice", m.k.face_id(front)));
  UT_CHECK(faces({front, FaceRef(1000)}, EditCode::DeadElement, "live", ident::kNoId));
  UT_CHECK(faces({top}, EditCode::BadArgument, "no length along this direction", ident::kNoId));
  ops::CutBandsResult r; /* the most that is allowed */
  UT_CHECK(cut(m.ed, {front}, bands({0, 0, 1}, 1001), r) == EditCode::Ok && r.cuts == 1000 && m.valid(m.ed));
}

void test_in_the_way()
{
  /* points and wires on the front of a box: at a cut they are refused, beside it they stay on a piece */
  struct Case {
    std::vector<V3> at;
    EditCode code;
    const char *words;
  };
  for (const Case &c : {Case{{{2, 0, 5}}, EditCode::InclusionOnChord, "lies on a cut"},
                        Case{{{2, 0, 5.001}}, EditCode::Ok, ""},
                        Case{{{2, 0, 4}, {2, 0, 6}}, EditCode::InclusionOnChord, "lies on a cut"},
                        Case{{{1, 0, 5}, {3, 0, 5}}, EditCode::InclusionOnChord, "lies on a cut"},
                        Case{{{1, 0, 6}, {3, 0, 8}}, EditCode::Ok, ""}})
  {
    Shuffled m(box(4, 4, 10), 1);
    const FaceRef front = m.face_on(1, 0);
    std::vector<VertRef> vs;
    for (uint32_t i = 0; i < c.at.size(); i++) {
      VertRef v;
      UT_CHECK(m.ed.make_vertex(point(c.at[i]), pid("on", i), &v) == EditCode::Ok);
      UT_CHECK(m.ed.embed_vertex(v, EmbedTarget::face(front)) == EditCode::Ok);
      vs.push_back(v);
    }
    EdgeRef e;
    if (vs.size() == 2) {
      UT_CHECK(m.ed.make_edge(vs[0], vs[1], ident::kNoId, &e, EmbedTarget::face(front)) == EditCode::Ok);
    }
    const PersistentId h0 = content_hash(m.k);
    ops::CutBandsResult r;
    const EditCode code = cut(m.ed, every_face(m.k), places({0, 0, 1}, {5}), r);
    UT_CHECK(code == c.code && m.valid(m.ed));
    if (code != EditCode::Ok) {
      UT_CHECK(content_hash(m.k) == h0 && std::strstr(r.pieces.issue.detail, c.words) && r.pieces.face_ids.size() == 0);
      const bool vert = r.pieces.issue.kind == ident::ElemKind::Vertex && r.pieces.issue.id == m.k.vert_id(vs[0]);
      const bool wire = e && r.pieces.issue.kind == ident::ElemKind::Edge && r.pieces.issue.id == m.k.edge_id(e);
      UT_CHECK(vert || wire || (vs.size() == 2 && r.pieces.issue.id == m.k.vert_id(vs[1])));
    }
  }

  /* a square with an arc for its side at y = 0 */
  Lists l;
  l.quad({0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0});
  Shuffled arc(l, 0);
  litestl::attr::PoolRef ref;
  double s = 0;
  EdgeRef e;
  arc.k.edges.for_each_live([&](uint32_t i) {
    const auto vs = arc.k.edge_verts(EdgeRef(i));
    e = arc.k.pos(vs[0])[1] == 0 && arc.k.pos(vs[1])[1] == 0 ? EdgeRef(i) : e;
  });
  const auto vs = arc.k.edge_verts(e);
  UT_CHECK(test::arc_carrier<double>(arc.ed, vs[0], vs[1], 0.1, &ref, &s) == EditCode::Ok);
  UT_CHECK(arc.ed.set_edge_curve(e, ref, 0, s) == EditCode::Ok);
  const std::vector<FaceRef> one = every_face(arc.k);
  UT_CHECK(refuses(arc.k, arc.j, arc.ed, one, bands({1, 0, 0}, 3), EditCode::CurvedEdge, "curved edge",
                   arc.k.edge_id(e)));

  /* faces with a road's surface */
  test::Sheet road;
  UT_CHECK(test::build_sheet(road, true));
  topo::Editor<double> ed(road.k(), &road.fx.j);
  UT_CHECK(refuses(road.k(), road.fx.j, ed, {road.f[0][0]}, bands({1, 0, 0}, 3), EditCode::SurfacedFace,
                   "curved surface", road.k().face_id(road.f[0][0])));

  /* a bent face is refused if a cut crosses it, and doesn't matter otherwise */
  l = box(4, 4, 10);
  l.points[l.add({4, 4, 10})] = {4, 4, 11};
  ops::MeshArrays a;
  for (const V3 &p : l.points) {
    for (const double x : p) {
      a.positions.append(x);
    }
  }
  for (const Face &f : l.faces) {
    a.loop_sizes.append(uint32_t(f.size()));
    for (const uint32_t v : f) {
      a.loops.append(v);
    }
  }
  Made m(a, "bent", true);
  topo::Editor<double> bent(m.k, &m.j);
  FaceRef top;
  m.k.faces.for_each_live([&](uint32_t f) { top = m.k.face_proj_axis(FaceRef(f)) >= 0 ? FaceRef(f) : top; });
  UT_CHECK(refuses(m.k, m.j, bent, every_face(m.k), bands({1, 0, 0}, 2), EditCode::NonPlanarFace, "bent",
                   m.k.face_id(top)));
  UT_CHECK(cuts_well(m, bent, places({0, 0, 1}, {2, 9}), "below a bent face"));
}

/* a cube in the coordinates @p C */
template <geom::CoordType C> void test_type()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {400, 400, 400}));
  topo::Editor<C> ed(fx.k, &fx.j);
  std::vector<FaceRef> fs;
  double hi = 0;
  fx.k.faces.for_each_live([&](uint32_t f) { fs.push_back(FaceRef(f)); });
  fx.k.verts.for_each_live([&](uint32_t v) { hi = std::max(hi, geom::to_double3<C>(fx.k.pos(VertRef(v)))[0]); });
  UT_CHECK(refuses(fx.k, fx.j, ed, fs, bands({1, 1, 0}, 3), EditCode::BadArgument, "square to an axis"));
  const PersistentId h0 = content_hash(fx.k);
  for (const uint32_t n : {4u, 3u, 7u}) { /* thirds and sevenths go to the nearest coordinate */
    ops::CutBandsResult r;
    UT_CHECK(ops::cut_bands<C>(ed, {fs.data(), fs.size()}, bands({0, -1, 0}, n), r) == EditCode::Ok);
    UT_CHECK(r.cuts == n - 1 && r.pieces.face_ids.size() == 4 * n && fx.valid());
    std::map<double, int> at;
    fx.k.verts.for_each_live([&](uint32_t v) { at[geom::to_double3<C>(fx.k.pos(VertRef(v)))[1]]++; });
    UT_CHECK(at.size() == n + 1);
    int i = 0;
    for (const auto &[y, count] : at) {
      UT_CHECK(count == 4 && std::fabs(y - hi * i++ / n) < 0.01 * hi);
    }
    const PersistentId h1 = content_hash(fx.k);
    UT_CHECK(ed.undo() == EditCode::Ok && content_hash(fx.k) == h0);
    UT_CHECK(ed.redo() == EditCode::Ok && content_hash(fx.k) == h1);
    UT_CHECK(ed.undo() == EditCode::Ok);
  }
  UT_CHECK(refuses(fx.k, fx.j, ed, fs, places({1, 0, 0}, {hi / 2, hi / 2 * (1 + 1e-12)}), EditCode::BadArgument,
                   "closer to each other"));
}

} // namespace

int main()
{
  test_bends();
  test_values();
  test_marks();
  test_wrong_calls();
  test_in_the_way();
  test_type<float>();
  test_type<geom::Lattice>();
  return ut_test_end();
}
