/* ops/triangulate (plan 2026-12-27-bent-faces, stage 2), faces that stay where they are: special faces (holes, corners
 * along a side, very thin ones, points and wires on a face, curved ones), the values and the solid and empty marks, the
 * new ids, undo and redo, refusals, and a face that touches something only once it is split. No coredcc. */

#include "ubertopo/ops/hole.h"
#include "ubertopo/ops/primitives.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/occupancy.h"

#include "support/curve_fixture.h"
#include "support/road_sheet.h"
#include "support/twists.h"

#include <cstring>
#include <map>
#include <set>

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
using P = topo::Editor<double>::Point;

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

uint32_t corners(const topo::Complex<double> &k, FaceRef f)
{
  uint32_t n = 0;
  k.for_each_loop(f, [&](topo::LoopRef l) { k.for_each_coedge(l, [&](topo::CoedgeRef) { n++; }); });
  return n;
}

using IdPairs = std::set<std::pair<std::pair<uint64_t, uint64_t>, std::pair<uint64_t, uint64_t>>>;
IdPairs pairs(const ops::TriangulateResult &r)
{
  UT_CHECK(r.face_ids.size() == r.source_ids.size());
  IdPairs out;
  for (size_t i = 0; i < r.face_ids.size(); i++) {
    out.insert({{r.face_ids[i].hi, r.face_ids[i].lo}, {r.source_ids[i].hi, r.source_ids[i].lo}});
  }
  UT_CHECK(out.size() == r.face_ids.size());
  return out;
}

bool undo_to(Made &m, topo::Editor<double> &ed, uint32_t steps)
{
  while (m.j.undo_count() > steps) {
    if (ed.undo() != EditCode::Ok) {
      return false;
    }
  }
  return true;
}

/* Splits every face of @p m, of which @p faces aren't triangles, into @p triangles, and checks all that is always true.
 */
bool splits(Made &m, topo::Editor<double> &ed, uint32_t faces, uint32_t triangles, const char *what,
            double volume_error = 1e-9)
{
  UT_CHECK(m.ok);
  const PersistentId h0 = content_hash(m.k);
  const double v0 = volume(m.k);
  const uint32_t steps = m.j.undo_count(), verts = m.live(Grp::Verts), edges = m.live(Grp::Edges),
                 all = m.live(Grp::Faces);
  const std::vector<FaceRef> fs = every_face(m.k);
  ops::TriangulateResult r;
  const EditCode c = split(ed, fs, r);
  bool ok = c == EditCode::Ok && r.face_ids.size() == triangles && r.rows.size() == triangles;
  if (!ok) {
    fprintf(stderr, "  %s: %s, %d triangles, not %u (%s)\n", what, topo::edit_code_name(c), int(r.face_ids.size()),
            triangles, r.issue.detail ? r.issue.detail : "");
    return false;
  }
  ok = m.valid(ed) && m.j.undo_count() <= steps + 2; /* the second step: the regions */
  for (const FaceRef f : every_face(m.k)) {
    ok = ok && corners(m.k, f) == 3;
  }
  /* each cut adds an edge and a face, except one through holes: that joins their loops */
  ok = ok && m.live(Grp::Verts) == verts && m.live(Grp::Faces) == all + triangles - faces;
  ok = ok && m.live(Grp::Edges) >= edges + triangles - faces;
  ok = ok && std::fabs(volume(m.k) - v0) <= volume_error;
  if (!ok) {
    fprintf(stderr, "  %s: not every face became valid triangles, or the volume went from %.12g to %.12g\n", what, v0,
            volume(m.k));
  }
  for (const PersistentId &id : r.face_ids) {
    ok = ok && ed.find_id(Grp::Faces, id).count == 1;
  }
  const PersistentId h1 = content_hash(m.k);
  const uint32_t after = m.j.undo_count();
  ops::TriangulateResult again;
  ok = ok && split(ed, every_face(m.k), again) == EditCode::Ok && again.face_ids.size() == 0;
  ok = ok && m.j.undo_count() == after && content_hash(m.k) == h1;
  ok = ok && undo_to(m, ed, steps);
  ok = ok && content_hash(m.k) == h0;
  for (uint32_t i = steps; i < after; i++) {
    ok = ok && ed.redo() == EditCode::Ok;
  }
  ok = ok && content_hash(m.k) == h1;
  ok = ok && undo_to(m, ed, steps);
  /* any order of the list gives the same ids */
  std::vector<FaceRef> other(fs.rbegin(), fs.rend());
  std::rotate(other.begin(), other.begin() + other.size() / 3, other.end());
  ok = ok && split(ed, other, again) == EditCode::Ok && pairs(again) == pairs(r) && m.valid(ed);
  if (!ok) {
    fprintf(stderr, "  %s: split, but something is wrong\n", what);
  }
  return ok;
}

/* refused at the face @p id, with nothing changed */
bool refuses(Made &m, topo::Editor<double> &ed, const std::vector<FaceRef> &fs, EditCode want, PersistentId id,
             const char *words)
{
  const PersistentId h0 = content_hash(m.k);
  const uint32_t steps = m.j.undo_count();
  ops::TriangulateResult r;
  const EditCode c = split(ed, fs, r);
  const bool ok = c == want && r.issue.code == want && r.issue.kind == ident::ElemKind::Face && r.issue.id == id &&
                  r.issue.detail && std::strstr(r.issue.detail, words) && r.face_ids.size() == 0 &&
                  r.source_ids.size() == 0 && content_hash(m.k) == h0 && m.j.undo_count() == steps;
  if (!ok) {
    fprintf(stderr, "  -> %s (%s), not %s (%s)\n", topo::edit_code_name(c), r.issue.detail ? r.issue.detail : "",
            topo::edit_code_name(want), words);
  }
  return ok;
}

void test_plain()
{
  for (uint32_t seed = 0; seed < 4; seed++) {
    Shuffled m(box(4, 5, 6), seed);
    UT_CHECK(splits(m, m.ed, 6, 12, "box"));
    Shuffled two(box(4, 5, 6), seed); /* a list of some of the faces */
    ops::TriangulateResult r;
    UT_CHECK(split(two.ed, {two.face_on(2, 6), two.face_on(0, 0)}, r) == EditCode::Ok && r.face_ids.size() == 4);
    UT_CHECK(two.live(Grp::Faces) == 8 && two.valid(two.ed));
  }
  /* a star's caps, which aren't convex; a face of 200 corners */
  Outline star;
  for (int i = 0; i < 10; i++) {
    const double r = i % 2 ? 1 : 2.5;
    star.push_back({r * std::cos(kPi * i / 5), r * std::sin(kPi * i / 5)});
  }
  Shuffled s(bar(star, 4, 1), 1);
  UT_CHECK(splits(s, s.ed, 12, 36, "star"));
  Shuffled round(bar(regular(200, 10), 1, 1), 1);
  UT_CHECK(splits(round, round.ed, 202, 400 + 2 * 198, "200 sides"));
  /* turned: flat except for rounding */
  std::mt19937 rng(1);
  for (int i = 0; i < 8; i++) {
    Shuffled t(random_turn(rng, 1000)(bar(star, 4, 1)), 1);
    UT_CHECK(splits(t, t.ed, 12, 36, "turned star", 1e-4));
  }
  /* corners in the middle of straight edges */
  Shuffled mid(box(4, 4, 4), 1);
  std::vector<EdgeRef> es;
  mid.k.edges.for_each_live([&](uint32_t e) { es.push_back(EdgeRef(e)); });
  for (const EdgeRef e : es) {
    const auto vs = mid.k.edge_verts(e);
    UT_CHECK(mid.ed.split_edge(e, (mid.k.pos(vs[0]) + mid.k.pos(vs[1])) * 0.5) == EditCode::Ok);
  }
  UT_CHECK(splits(mid, mid.ed, 6, 36, "corners along the sides"));
  /* very thin */
  for (const double w : {1e-4, 1e-8, 1e-12}) {
    Shuffled thin(bar(rectangle(4, w), 100, 1), 1);
    UT_CHECK(splits(thin, thin.ed, 6, 12, "thin"));
  }
}

/* square holes of the box's top, cut one after another */
bool cut(Made &m, topo::Editor<double> &ed, double x, double y, double half, const Turn &t, uint32_t i)
{
  std::vector<P> p;
  for (const V3 &c :
       {V3{x - half, y - half, 4}, V3{x + half, y - half, 4}, V3{x + half, y + half, 4}, V3{x - half, y + half, 4}})
  {
    p.push_back(point(t(c)));
  }
  FaceRef top;
  uint32_t most = 0;
  m.k.faces.for_each_live([&](uint32_t f) {
    const V3 probe = t({x, y, 4});
    topo::FacePoints<double> fp;
    fp.gather(m.k, FaceRef(f));
    bool on = true; /* the top: all corners at height 4 */
    for (const auto &q : fp.pts) {
      double h = 0;
      for (int a = 0; a < 3; a++) {
        h += (q[a] - probe[a]) * t.m[a][2];
      }
      on = on && std::fabs(h) < 1e-6;
    }
    if (on && fp.pts.size() > most) {
      most = uint32_t(fp.pts.size()), top = FaceRef(f);
    }
  });
  ops::HoleResult r;
  return bool(top) && ops::cut_hole<double>(ed, top, {p.data(), p.size()}, "h" + std::to_string(i), r) == EditCode::Ok;
}

void test_holes()
{
  std::mt19937 rng(2);
  for (int turned = 0; turned < 2; turned++) {
    const Turn t = turned ? random_turn(rng, 10) : Turn();
    /* n x n holes; a triangulation of a face with h holes and v corners has v + 2 h - 2 triangles */
    for (const int n : {1, 2, 4}) {
      Shuffled m(t(box(8, 8, 4)), 1);
      uint32_t i = 0;
      for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
          UT_CHECK(cut(m, m.ed, 8 * (x + 0.5) / n, 8 * (y + 0.5) / n, 2.0 / n, t, i++));
        }
      }
      const uint32_t h = uint32_t(n * n);
      UT_CHECK(splits(m, m.ed, 6, 10 + (4 + 4 * h) + 2 * h - 2, "holes"));
    }
    /* one hole behind another, where every cut from the outline meets the big one or a side first */
    Shuffled m(t(box(20, 4, 4)), 1);
    for (uint32_t i = 0; i < 6; i++) {
      UT_CHECK(cut(m, m.ed, 2 + 3 * i, 2, i % 2 ? 1.2 : 0.2, t, i));
    }
    UT_CHECK(splits(m, m.ed, 6, 10 + 28 + 12 - 2, "a row of holes"));
  }
  /* random holes in a regular outline */
  for (int it = 0; it < 30; it++) {
    Shuffled m(bar(regular(3 + it % 9, 10), 4, 1), uint32_t(it));
    uint32_t h = 0;
    for (uint32_t i = 0; i < 12; i++) {
      h += cut(m, m.ed, between(rng, -8, 8), between(rng, -8, 8), between(rng, 0.1, 2), Turn(), i);
    }
    const uint32_t n = uint32_t(3 + it % 9), bottom = n == 3 ? 0 : 1; /* a triangle already */
    UT_CHECK(h > 0 &&
             splits(m, m.ed, n + 1 + bottom, 2 * n + bottom * (n - 2) + (n + 4 * h + 2 * h - 2), "random holes"));
  }
}

/* points and wires on the top of a box */
void test_on_a_face()
{
  struct Case {
    std::vector<V3> at;
    bool ok;
  };
  /* the top's diagonal goes through the middle; (3, 1.9) is beside both that it could be */
  for (const Case &c : {Case{{{2, 2, 4}}, false}, Case{{{3, 1.9, 4}}, true}, Case{{{2, 1, 4}, {2, 3, 4}}, false},
                        Case{{{3, 1.5, 4}, {3.5, 2, 4}}, true}})
  {
    Shuffled m(box(4, 4, 4), 1);
    const FaceRef top = m.face_on(2, 4);
    std::vector<VertRef> vs;
    for (uint32_t i = 0; i < c.at.size(); i++) {
      VertRef v;
      UT_CHECK(m.ed.make_vertex(point(c.at[i]), pid("on", i), &v) == EditCode::Ok);
      UT_CHECK(m.ed.embed_vertex(v, EmbedTarget::face(top)) == EditCode::Ok);
      vs.push_back(v);
    }
    if (vs.size() == 2) {
      EdgeRef e;
      UT_CHECK(m.ed.make_edge(vs[0], vs[1], ident::kNoId, &e, EmbedTarget::face(top)) == EditCode::Ok);
    }
    if (c.ok) {
      ops::TriangulateResult r;
      UT_CHECK(split(m.ed, {top}, r) == EditCode::Ok && r.face_ids.size() == 2 && m.valid(m.ed));
    }
    else {
      const PersistentId id = m.k.face_id(top);
      UT_CHECK(refuses(m, m.ed, every_face(m.k), EditCode::InclusionOnChord, id, "in the way of a cut"));
    }
  }
}

void test_refusals()
{
  Shuffled m(box(4, 4, 4), 1);
  const FaceRef top = m.face_on(2, 4);
  UT_CHECK(refuses(m, m.ed, {top, m.face_on(2, 0), top}, EditCode::BadArgument, m.k.face_id(top), "twice"));
  UT_CHECK(refuses(m, m.ed, {top, FaceRef(1000)}, EditCode::DeadElement, ident::kNoId, "live"));

  /* a square with one side an arc in its plane */
  Lists l;
  l.quad({0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0});
  Shuffled arc(l, 0);
  litestl::attr::PoolRef ref;
  double s = 0;
  const EdgeRef e(0);
  const auto vs = arc.k.edge_verts(e);
  UT_CHECK(test::arc_carrier<double>(arc.ed, vs[0], vs[1], 0.1, &ref, &s) == EditCode::Ok);
  UT_CHECK(arc.ed.set_edge_curve(e, ref, 0, s) == EditCode::Ok);
  const std::vector<FaceRef> one = every_face(arc.k);
  UT_CHECK(refuses(arc, arc.ed, one, EditCode::CurvedEdge, arc.k.face_id(one[0]), "curved edge"));

  test::Sheet road; /* faces with a road's surface */
  UT_CHECK(test::build_sheet(road, true));
  topo::Editor<double> ed(road.k(), &road.fx.j);
  ops::TriangulateResult r;
  const PersistentId h0 = content_hash(road.k());
  UT_CHECK(split(ed, {road.f[0][0]}, r) == EditCode::SurfacedFace && r.issue.id == road.k().face_id(road.f[0][0]));
  UT_CHECK(content_hash(road.k()) == h0);
}

/* the values of faces, sides, corners, edges and vertices */
void test_values()
{
  Shuffled m(bar(regular(7, 3), 4, 3), 3);
  auto &k = m.k;
  auto *material = k.faces.group().ensure<Column<uint32_t>>("material", 0u);
  auto *paint = k.faces.group().ensure<Column<double>>("paint", 0.0);
  auto *side = topo::group_of(k, Grp::Sides).ensure<Column<uint32_t>>("side", 0u);
  auto *uv = k.coedges.group().ensure<Column<litestl::math::float2>>("uv", litestl::math::float2(0, 0));
  auto *crease = k.edges.group().ensure<Column<float>>("crease", 0.5f);
  auto *mark = k.verts.group().ensure<Column<uint32_t>>("mark", 0u);
  std::map<uint64_t, uint32_t> number;                   /* a source face by its id */
  std::map<std::pair<uint32_t, uint32_t>, float> corner; /* its value at a vertex */
  k.faces.for_each_live([&](uint32_t f) {
    number[k.face_id(FaceRef(f)).lo] = f;
    material->set(f, 100 + f), paint->set(f, 1), side->set(2 * f, 1000 + 2 * f), side->set(2 * f + 1, 1001 + 2 * f);
    k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) {
        uv->set(c.i, litestl::math::float2(float(c.i), 1));
        corner[{f, k.start_vert(c).i}] = float(c.i);
      });
    });
  });
  k.edges.for_each_live([&](uint32_t e) { crease->set(e, 2.0f); });
  k.verts.for_each_live([&](uint32_t v) { mark->set(v, v + 7); });
  const uint32_t edges = m.live(Grp::Edges);
  topo::PropagationRules rules;
  rules.conserved(Grp::Faces, "paint");
  topo::Editor<double> ed(k, &m.j, &rules);
  ops::TriangulateResult r;
  UT_CHECK(split(ed, every_face(k), r) == EditCode::Ok && r.face_ids.size() == 2 * 21 + 2 * 5);
  std::map<uint32_t, double> total;
  for (size_t i = 0; i < r.face_ids.size(); i++) {
    const uint32_t f = ed.find_id(Grp::Faces, r.face_ids[i]).row, from = number[r.source_ids[i].lo];
    UT_CHECK((*material)[f] == 100 + from && (*side)[2 * f] == 1000 + 2 * from &&
             (*side)[2 * f + 1] == 1001 + 2 * from);
    total[from] += (*paint)[f];
    UT_CHECK((*paint)[f] > 0 && (*paint)[f] < 1);
    k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
      k.for_each_coedge(l, [&](topo::CoedgeRef c) { UT_CHECK(((*uv)[c.i][0] == corner[{from, k.start_vert(c).i}])); });
    });
  }
  UT_CHECK(total.size() == number.size());
  for (const auto &[f, sum] : total) {
    UT_CHECK(std::fabs(sum - 1) < 1e-12);
  }
  uint32_t old = 0, made = 0;
  k.edges.for_each_live([&](uint32_t e) { old += (*crease)[e] == 2.0f, made += (*crease)[e] == 0.5f; });
  UT_CHECK(old == edges && made == r.face_ids.size() - number.size());
  k.verts.for_each_live([&](uint32_t v) { UT_CHECK((*mark)[v] == v + 7); });
}

/* two boxes that share a face, one solid and one empty */
void test_marks()
{
  Lists l;
  l.box({0, 0, 0}, {4, 4, 4});
  const auto q = [&](double z, int i) { return V3{i == 1 || i == 2 ? 4.0 : 0.0, i > 1 ? 4.0 : 0.0, z}; };
  for (int i = 0; i < 4; i++) {
    l.quad(q(4, i), q(4, (i + 1) % 4), q(7, (i + 1) % 4), q(7, i));
  }
  l.quad(q(7, 0), q(7, 1), q(7, 2), q(7, 3));
  for (uint32_t seed = 0; seed < 3; seed++) {
    Shuffled m(l, seed);
    const auto of = [&](double x) { /* the region inside, at the side x = 0 */
                                    topo::RegionRef out;
                                    m.k.faces.for_each_live([&](uint32_t f) {
                                      bool low = true, on = true;
                                      m.k.for_each_loop(FaceRef(f), [&](topo::LoopRef lp) {
                                        m.k.for_each_coedge(lp, [&](topo::CoedgeRef c) {
                                          const auto &p = m.k.pos(m.k.start_vert(c));
                                          on = on && p[0] == 0, low = low && (x < 4 ? p[2] <= 4 : p[2] >= 4);
                                        });
                                      });
                                      for (int s = 0; s < 2 && on && low; s++) {
                                        const uint32_t g = m.k.faces.get<".f.region">()[f][s];
                                        out = g ? topo::RegionRef(g) : out;
                                      }
                                    });
                                    return out;
    };
    UT_CHECK(topo::set_occupancy(m.k, of(2), topo::Occupancy::Solid) &&
             topo::set_occupancy(m.k, of(5), topo::Occupancy::Empty));
    UT_CHECK(splits(m, m.ed, 11, 22, "two boxes"));
    UT_CHECK(m.k.regions_dirty == false || m.ed.rebuild_regions() == EditCode::Ok);
    UT_CHECK(topo::occupancy(m.k, of(2)) == topo::Occupancy::Solid &&
             topo::occupancy(m.k, of(5)) == topo::Occupancy::Empty);
  }
}

/* A square that is flat except for rounding has two surfaces to choose from, and another solid's tip can be between
 * them: then a split that changes the surface makes the two meet. It has to be refused, by the check that exactly flat
 * faces don't need. */
void test_tip()
{
  uint32_t refused = 0, fine = 0;
  std::mt19937 rng(5);
  for (int it = 0; it < 40; it++) {
    const Turn t = random_turn(rng);
    const double h = 4e-6;
    for (int up = 0; up < 2; up++) {
      Lists l; /* the middle of the square is at 0 or at h, and the tip at h / 2 */
      l.quad({0, 0, up ? h : 0}, {4, 0, up ? 0 : h}, {4, 4, up ? h : 0}, {0, 4, up ? 0 : h});
      const V3 tip{2, 2, h / 2}, a{1, 1, 3}, b{3, 1, 3}, c{2, 3, 3};
      const uint32_t i = l.add(tip), j = l.add(a), k = l.add(b), n = l.add(c);
      l.faces.insert(l.faces.end(), {{i, k, j}, {i, n, k}, {i, j, n}, {j, k, n}});
      Shuffled m(t(l), uint32_t(it), false);
      if (!topo::validate(m.k, topo::ValidateLevel::Global).ok()) {
        continue; /* the tip is through the surface already */
      }
      const std::vector<FaceRef> fs = every_face(m.k);
      PersistentId square;
      for (const FaceRef f : fs) {
        square = corners(m.k, f) == 4 ? m.k.face_id(f) : square;
      }
      const PersistentId h0 = content_hash(m.k);
      ops::TriangulateResult r;
      const EditCode code = split(m.ed, fs, r);
      if (code == EditCode::Ok) {
        fine++;
        UT_CHECK(m.valid(m.ed));
      }
      else {
        refused++;
        UT_CHECK(code == EditCode::Invalid && content_hash(m.k) == h0 && r.face_ids.size() == 0);
        const auto &v = m.ed.report().validation.issues;
        UT_CHECK(v.size() && v[0].code == topo::ValidateCode::FaceIntersection);
      }
    }
  }
  printf("  tips: %u refused, %u fine\n", refused, fine);
  UT_CHECK(refused > 0 && fine > 0);
}

} // namespace

int main()
{
  test_plain();
  test_holes();
  test_on_a_face();
  test_refusals();
  test_values();
  test_marks();
  test_tip();
  return ut_test_end();
}
