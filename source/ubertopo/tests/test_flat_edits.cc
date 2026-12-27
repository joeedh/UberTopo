/* Edits of faces that are flat except for rounding (topo/flat_enough.h; plan 2026-12-27-bent-faces, stage 1): a slanted top
 * extruded in any direction; holes computed on slanted faces, holes off the face and holes in bent faces; points and wires on
 * a face that turns; joining faces, which refuses the sides of a turned box; an edge split and vertices welded; and the open
 * loops of a turned box with a face missing. Each result is valid at the Global level. No coredcc. */

#include "ubertopo/ops/add_face.h"
#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/hole.h"
#include "ubertopo/ops/primitives.h"
#include "ubertopo/topo/face_tess.h"

#include "support/turned.h"

#include <cstdio>
#include <cstring>

using namespace ubertopo;
using ident::PersistentId;
using ops_test::Lists;
using ops_test::Shuffled;
using ops_test::Turn;
using ops_test::V3;
using ops_test::between;
using topo::EdgeRef;
using topo::EditCode;
using topo::EmbedTarget;
using topo::FaceRef;
using topo::VertRef;
using P = topo::Editor<double>::Point;

namespace {

Lists box(const V3 &size)
{
  Lists l;
  l.box({0, 0, 0}, size);
  return l;
}

/* the face of @p m with the corners of face @p f of @p l */
FaceRef face_of(const Shuffled &m, const Lists &l, size_t f)
{
  const ops_test::Corners want(l.faces[f].begin(), l.faces[f].end());
  FaceRef out;
  m.k.faces.for_each_live([&](uint32_t i) {
    ops_test::Corners c;
    m.k.for_each_loop(FaceRef(i), [&](topo::LoopRef lp) {
      m.k.for_each_coedge(lp, [&](topo::CoedgeRef x) { c.insert(m.number(m.k.start_vert(x).i)); });
    });
    out = c == want ? FaceRef(i) : out;
  });
  UT_CHECK(bool(out));
  return out;
}

PersistentId pid(std::string_view name, uint32_t i = 0)
{
  return ident::derive(ident::tag::TestOnly, name, i);
}

bool said(EditCode got, EditCode want, const topo::Editor<double> &ed)
{
  if (got != want) {
    const auto &v = ed.report().validation.issues;
    fprintf(stderr, "  -> %s, not %s (%s, off %g)\n", topo::edit_code_name(got), topo::edit_code_name(want),
            v.size() ? topo::validate_code_name(v[0].code) : "", ed.report().off);
  }
  return got == want;
}

void undo_all(Shuffled &m, PersistentId h0)
{
  while (m.j.undo_count()) {
    UT_CHECK(m.ed.undo() == EditCode::Ok);
  }
  UT_CHECK(content_hash(m.k) == h0);
}

/* ---- the top of a turned box in a random direction, away from the box ---- */
void test_extrude()
{
  std::mt19937 rng(51);
  uint32_t marks = 0;
  for (int i = 0; i < 200; i++) {
    const Lists b = box({between(rng, 0.5, 5), between(rng, 0.5, 5), between(rng, 0.5, 5)});
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    Shuffled m(t(b), uint32_t(i));
    const FaceRef top = face_of(m, b, 5);
    const PersistentId h0 = content_hash(m.k), id = m.k.face_id(top);
    const V3 by{between(rng, -0.7, 0.7), between(rng, -0.7, 0.7), between(rng, 0.3, 2)};
    const V3 a = t(by), o = t({0, 0, 0});
    ops::ExtrudeResult r;
    const EditCode c = ops::extrude<double>(m.ed, {&top, 1}, {a[0] - o[0], a[1] - o[1], a[2] - o[2]},
                                            ops::extrude_root("", {&id, 1}), r);
    UT_CHECK(said(c, EditCode::Ok, m.ed) && r.side_ids.size() == 4);
    UT_CHECK(m.valid(m.ed));
    marks += ops_test::marked(m.k);
    undo_all(m, h0);
  }
  UT_CHECK(marks > 200);
}

/* a rectangle in the front of a box, y = 0, as @p t puts it, @p out in front of the face */
std::vector<P> window(const Turn &t, double x0, double z0, double x1, double z1, double out = 0)
{
  std::vector<P> ps;
  for (const V3 &p : {V3{x0, -out, z0}, V3{x1, -out, z0}, V3{x1, -out, z1}, V3{x0, -out, z1}}) {
    ps.push_back(ops_test::point(t(p)));
  }
  return ps;
}

/* ---- holes computed on slanted faces; two in a face; a corner that isn't on it ---- */
void test_holes()
{
  std::mt19937 rng(52);
  const Lists b = box({4, 4, 4});
  for (int i = 0; i < 200; i++) {
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    Shuffled m(t(b), uint32_t(i));
    const FaceRef front = face_of(m, b, 2);
    const PersistentId h0 = content_hash(m.k);
    const std::vector<P> one = window(t, 0.5, 0.5, 1.5, 3), two = window(t, 2, 1, 3.75, 3.5);
    ops::HoleResult r;
    UT_CHECK(said(ops::cut_hole<double>(m.ed, front, {one.data(), one.size()}, "", r), EditCode::Ok, m.ed) && r.vert_ids.size() == 4);
    UT_CHECK(m.valid(m.ed));
    UT_CHECK(said(ops::cut_hole<double>(m.ed, front, {two.data(), two.size()}, "", r), EditCode::Ok, m.ed) && m.valid(m.ed));
    undo_all(m, h0);
    /* a little off is rounding, more is a mistake */
    const std::vector<P> near = window(t, 1, 1, 2, 2, 3e-6);
    UT_CHECK(said(ops::cut_hole<double>(m.ed, front, {near.data(), near.size()}, "", r), EditCode::Ok, m.ed) && m.valid(m.ed));
    undo_all(m, h0);
    std::vector<P> far = window(t, 1, 1, 2, 2);
    far[2] = window(t, 1, 1, 2, 2, 1e-5)[2];
    UT_CHECK(ops::cut_hole<double>(m.ed, front, {far.data(), far.size()}, "", r) == EditCode::NonPlanarFace);
    UT_CHECK(r.issue.kind == ident::ElemKind::Face && r.issue.id == m.k.face_id(front));
    UT_CHECK(r.issue.corner == 2 && std::fabs(r.issue.off - 1e-5) < 1e-8 && strstr(r.issue.detail, "isn't on the face"));
    UT_CHECK(content_hash(m.k) == h0 && m.j.undo_count() == 0);
  }
}

/* ---- a hole in a face that is really bent, refused wherever it is ---- */
void test_hole_in_bent_face()
{
  ops::MeshArrays a = ops::box_arrays(4, 4, 4);
  for (size_t v = 0; v < 8; v++) {
    if (a.positions[3 * v] == 4 && a.positions[3 * v + 1] == 0 && a.positions[3 * v + 2] == 4) {
      a.positions[3 * v + 1] = -1;
    }
  }
  ops_test::Made m(a, "bent", true);
  UT_CHECK(m.ok && ops_test::marked(m.k) > 0);
  topo::Editor<double> ed(m.k, &m.j);
  const PersistentId h0 = content_hash(m.k);
  uint32_t bent = 0;
  topo::Skeleton<double> sk(m.k);
  std::vector<FaceRef> faces;
  m.k.faces.for_each_live([&](uint32_t f) { faces.push_back(FaceRef(f)); });
  for (const FaceRef f : faces) {
    if (!topo::face_is_bent<double>(m.k, f, sk)) {
      continue;
    }
    bent++;
    /* a triangle within one half of the face, on its fold's surface */
    topo::FaceTess<double> tess;
    UT_CHECK(tess.build(m.k, f, sk) == topo::TessStatus::Ok);
    const geom::Triangle &tr = tess.triangles()[0];
    std::vector<P> hole;
    for (int i = 0; i < 3; i++) {
      P p{0, 0, 0};
      for (int c = 0; c < 3; c++) {
        const P &q = tess.corner(tr, c);
        for (int x = 0; x < 3; x++) {
          p[x] += q[x] * (c == i ? 0.5 : 0.25);
        }
      }
      hole.push_back(p);
    }
    ops::HoleResult r;
    UT_CHECK(ops::cut_hole<double>(ed, f, {hole.data(), hole.size()}, "", r) == EditCode::NonPlanarFace);
    UT_CHECK(r.issue.detail && strstr(r.issue.detail, "the face is bent"));
  }
  UT_CHECK(bent > 0 && content_hash(m.k) == h0 && m.j.undo_count() == 0);
  /* a face of the same mesh that is flat takes one */
  const std::vector<P> ok = {{1, 1, 0}, {2, 1, 0}, {2, 2, 0}, {1, 2, 0}};
  ops::HoleResult r;
  UT_CHECK(ops::cut_hole<double>(ed, m.face_on(2, 0), {ok.data(), ok.size()}, "", r) == EditCode::Ok && m.valid(ed));
}

/* ---- a point and a wire on a face: made on a turned box, and turned with it ---- */
void test_on_faces()
{
  std::mt19937 rng(53);
  const Lists b = box({4, 3, 5});
  uint32_t off_plane = 0;
  for (int i = 0; i < 100; i++) {
    const Turn first = i % 2 ? ops_test::random_turn(rng, i % 4 == 1 ? 1000 : 0) : Turn();
    Shuffled m(first(b), uint32_t(i));
    const FaceRef front = face_of(m, b, 2);
    VertRef lone, w0, w1;
    const V3 at[3] = {{1, 0, 1}, {2, 0, 0.5}, {3.5, 0, 4.25}};
    VertRef *to[3] = {&lone, &w0, &w1};
    for (int p = 0; p < 3; p++) {
      const P q = ops_test::point(first(at[p]));
      UT_CHECK(said(m.ed.make_vertex(q, pid("on", uint32_t(p)), to[p]), EditCode::Ok, m.ed));
      UT_CHECK(said(m.ed.embed_vertex(*to[p], EmbedTarget::face(front)), EditCode::Ok, m.ed));
    }
    UT_CHECK(said(m.ed.make_edge(w0, w1, ident::kNoId, nullptr, EmbedTarget::face(front)), EditCode::Ok, m.ed));
    UT_CHECK(m.valid(m.ed));
    const PersistentId h1 = content_hash(m.k);
    for (int turn = 0; turn < 3; turn++) {
      UT_CHECK(said(ops_test::move_all(m, m.ed, ops_test::random_turn(rng, turn == 2 ? 1000 : 0)), EditCode::Ok, m.ed));
      UT_CHECK(m.valid(m.ed));
    }
    off_plane += m.k.face_proj_axis(front) >= 0;
    const PersistentId h2 = content_hash(m.k);
    uint32_t steps = 0;
    while (content_hash(m.k) != h1 && m.ed.undo() == EditCode::Ok) {
      steps++;
    }
    UT_CHECK(content_hash(m.k) == h1);
    for (uint32_t s = 0; s < steps; s++) {
      UT_CHECK(m.ed.redo() == EditCode::Ok);
    }
    UT_CHECK(content_hash(m.k) == h2);
  }
  UT_CHECK(off_plane > 20);
  /* a point that is off the face stays refused, on an exact face and on a turned one */
  for (const bool turned : {false, true}) {
    const Turn t = turned ? Turn({1, 2, 3}, 33) : Turn();
    Shuffled m(t(b), 0);
    const FaceRef front = face_of(m, b, 2);
    VertRef v;
    UT_CHECK(m.ed.make_vertex(ops_test::point(t({2, -1e-4, 2})), pid("off"), &v) == EditCode::Ok);
    UT_CHECK(m.ed.embed_vertex(v, EmbedTarget::face(front)) == EditCode::Invalid);
    UT_CHECK(m.ed.report().validation.count(topo::ValidateCode::ContainerGeometry) > 0);
    /* and one outside the outline */
    VertRef o;
    UT_CHECK(m.ed.make_vertex(ops_test::point(t({4.5, 0, 2})), pid("beside"), &o) == EditCode::Ok);
    UT_CHECK(m.ed.embed_vertex(o, EmbedTarget::face(front)) == EditCode::Invalid);
  }
}

/* a box of two pieces side by side, so that four pairs of its faces are in one plane */
Lists two_pieces()
{
  Lists l;
  const auto p = [](int x, int y, int z) { return V3{x * 2.0, y * 3.0, z * 4.0}; };
  l.quad(p(0, 0, 0), p(0, 0, 1), p(0, 1, 1), p(0, 1, 0));
  l.quad(p(2, 0, 0), p(2, 1, 0), p(2, 1, 1), p(2, 0, 1));
  for (int x = 0; x < 2; x++) {
    l.quad(p(x, 0, 0), p(x + 1, 0, 0), p(x + 1, 0, 1), p(x, 0, 1));
    l.quad(p(x, 1, 0), p(x, 1, 1), p(x + 1, 1, 1), p(x + 1, 1, 0));
    l.quad(p(x, 0, 0), p(x, 1, 0), p(x + 1, 1, 0), p(x + 1, 0, 0));
    l.quad(p(x, 0, 1), p(x + 1, 0, 1), p(x + 1, 1, 1), p(x, 1, 1));
  }
  return l;
}

Lists cylinder(int n)
{
  Lists l;
  ops_test::Face low, high;
  for (int i = 0; i < n; i++) {
    const double a = 2 * 3.14159265358979323846 * i / n;
    low.push_back(l.add({std::cos(a), std::sin(a), 0}));
    high.push_back(l.add({std::cos(a), std::sin(a), 3}));
  }
  for (uint32_t i = 0; i < uint32_t(n); i++) {
    const uint32_t j = (i + 1) % uint32_t(n);
    l.faces.push_back({low[i], low[j], high[j], high[i]});
  }
  l.faces.push_back(high);
  std::reverse(low.begin(), low.end());
  l.faces.push_back(low);
  return l;
}

std::vector<EdgeRef> edges(const topo::Complex<double> &k)
{
  std::vector<EdgeRef> out;
  k.edges.for_each_live([&](uint32_t e) { out.push_back(EdgeRef(e)); });
  return out;
}

/* ---- joining: never round a corner, however the mark is set; always across a plane ---- */
void test_joins()
{
  std::mt19937 rng(54);
  uint32_t uneven = 0;
  for (int i = 0; i < 30; i++) {
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    const int sides = i % 3 == 0 ? 180 : 24;
    for (const Lists &l : {box({4, 3, 2}), cylinder(sides)}) {
      if (sides == 180 && i > 3 && l.faces.size() > 6) {
        continue; /* the long one takes a while */
      }
      Shuffled m(t(l), uint32_t(i));
      const PersistentId h0 = content_hash(m.k);
      for (const EdgeRef e : edges(m.k)) {
        UT_CHECK(m.ed.join_faces(e) == EditCode::NotJoinable && m.ed.unimprint(e) == EditCode::NotJoinable);
      }
      UT_CHECK(content_hash(m.k) == h0);
    }
    Shuffled m(t(two_pieces()), uint32_t(i));
    const PersistentId h0 = content_hash(m.k);
    uint32_t joined = 0;
    for (const EdgeRef e : edges(m.k)) {
      std::vector<FaceRef> two;
      m.k.for_each_radial(e, [&](topo::CoedgeRef c) { two.push_back(m.k.face_of(c)); });
      const EditCode c = m.ed.join_faces(e);
      UT_CHECK(c == EditCode::Ok || c == EditCode::NotJoinable);
      if (c == EditCode::Ok) {
        joined++;
        UT_CHECK(m.valid(m.ed));
        undo_all(m, h0);
        uneven += (m.k.face_proj_axis(two[0]) >= 0) != (m.k.face_proj_axis(two[1]) >= 0);
      }
    }
    UT_CHECK(joined == 4);
  }
  printf("  %u of 120 joins had one face with a mark and one without\n", uneven);
  UT_CHECK(uneven > 0);
}

/* ---- a wire across a turned face cut into it, and taken out again ---- */
void test_imprint()
{
  std::mt19937 rng(55);
  const Lists b = box({4, 3, 5});
  for (int i = 0; i < 50; i++) {
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    Shuffled m(t(b), uint32_t(i));
    const FaceRef front = face_of(m, b, 2);
    const uint32_t faces = m.k.faces.live_count();
    VertRef mid;
    UT_CHECK(m.ed.make_vertex(ops_test::point(t({1, 0, 3})), pid("mid"), &mid) == EditCode::Ok);
    UT_CHECK(said(m.ed.embed_vertex(mid, EmbedTarget::face(front)), EditCode::Ok, m.ed));
    EdgeRef chain[2];
    /* corner to corner over a point beside the diagonal */
    const VertRef from = m.vert(b.faces[2][0]), to = m.vert(b.faces[2][2]);
    UT_CHECK(said(m.ed.make_edge(from, mid, ident::kNoId, &chain[0], EmbedTarget::face(front)), EditCode::Ok, m.ed));
    UT_CHECK(said(m.ed.make_edge(mid, to, ident::kNoId, &chain[1], EmbedTarget::face(front)), EditCode::Ok, m.ed));
    const PersistentId h0 = content_hash(m.k);
    FaceRef other;
    UT_CHECK(said(m.ed.imprint(front, chain, &other), EditCode::Ok, m.ed) && m.valid(m.ed));
    UT_CHECK(m.k.faces.live_count() == faces + 1);
    UT_CHECK(said(m.ed.unimprint(chain[0]), EditCode::Ok, m.ed) && m.valid(m.ed));
    UT_CHECK(m.k.faces.live_count() == faces);
    while (content_hash(m.k) != h0 && m.ed.undo() == EditCode::Ok) {
    }
    UT_CHECK(content_hash(m.k) == h0);
  }
}

/* ---- an edge of a turned box split where a point is exactly on it, and two turned boxes welded ---- */
void test_split_and_weld()
{
  std::mt19937 rng(56);
  uint32_t splits = 0;
  for (int i = 0; i < 60; i++) {
    Shuffled m(ops_test::random_turn(rng)(box({4, 3, 5})), uint32_t(i));
    for (const EdgeRef e : edges(m.k)) {
      const auto vs = m.k.edge_verts(e);
      const P a = m.k.pos(vs[0]), b = m.k.pos(vs[1]);
      VertRef v;
      const EditCode c = m.ed.split_edge(e, P{(a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2}, &v);
      UT_CHECK(c == EditCode::Ok || c == EditCode::NotOnEdge);
      if (c == EditCode::Ok) {
        splits++;
        UT_CHECK(m.valid(m.ed) && m.ed.join_edge(v) == EditCode::Ok && m.valid(m.ed));
      }
    }
  }
  printf("  %u edges split at a point that is exactly on them\n", splits);
  UT_CHECK(splits > 20);

  for (int i = 0; i < 50; i++) {
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    /* the second box has no left side and vertices of its own where it touches the first */
    Lists l = box({4, 3, 5});
    Lists right;
    right.box({4, 0, 0}, {8, 3, 5});
    const uint32_t from = uint32_t(l.points.size());
    for (const V3 &p : right.points) {
      l.points.push_back(p);
    }
    for (size_t f = 1; f < 6; f++) {
      l.faces.push_back(right.faces[f]);
      for (uint32_t &v : l.faces.back()) {
        v += from;
      }
    }
    Shuffled m(t(l), 0);
    std::vector<std::pair<VertRef, VertRef>> pairs;
    m.k.verts.for_each_live([&](uint32_t x) {
      m.k.verts.for_each_live([&](uint32_t y) {
        if (x < y && geom::lex_compare<double>(m.k.pos(VertRef(x)), m.k.pos(VertRef(y))) == 0) {
          pairs.push_back({VertRef(x), VertRef(y)});
        }
      });
    });
    UT_CHECK(pairs.size() == 4);
    UT_CHECK(said(m.ed.weld({pairs.data(), pairs.size()}), EditCode::Ok, m.ed) && m.valid(m.ed));
    UT_CHECK(m.k.regions.live_count() == 3);
    UT_CHECK(said(ops_test::move_all(m, m.ed, ops_test::random_turn(rng)), EditCode::Ok, m.ed) && m.valid(m.ed));
  }
}

/* ---- the open loop of a turned box without a face, and the face added over it ---- */
void test_open_loops()
{
  std::mt19937 rng(57);
  for (int i = 0; i < 100; i++) {
    const Turn t = ops_test::random_turn(rng, i % 2 ? 1000 : 0);
    for (const Lists &l : {box({4, 3, 2}), cylinder(24)}) {
      const size_t f = rng() % l.faces.size();
      Shuffled m(t(l.without({f})), uint32_t(i));
      const PersistentId h0 = content_hash(m.k);
      const std::vector<std::vector<uint32_t>> loops = m.loops();
      UT_CHECK(loops.size() == 1 && loops[0].size() == l.faces[f].size());
      if (loops.size() != 1) {
        continue;
      }
      std::vector<VertRef> vs;
      for (const uint32_t v : loops[0]) {
        vs.push_back(VertRef(v));
      }
      const uint32_t size = uint32_t(vs.size());
      ops::AddFaceResult r;
      UT_CHECK(said(ops::add_face<double>(m.ed, {vs.data(), vs.size()}, {&size, 1}, "", r), EditCode::Ok, m.ed));
      UT_CHECK(m.valid(m.ed) && m.k.regions.live_count() == 2 && m.loops().empty());
      undo_all(m, h0);
    }
  }
}

} // namespace

int main()
{
  test_extrude();
  test_holes();
  test_hole_in_bent_face();
  test_on_faces();
  test_joins();
  test_imprint();
  test_split_and_weld();
  test_open_loops();
  return ut_test_end();
}
