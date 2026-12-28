/* Radial cycles that are sorted once after many cuts (EditorOptions::cycles_at_commit; plan 2026-12-27-turned-cuts): the
 * complete result is that of sorting after each cut, turned or not, also after undo and redo; rollbacks and other primitives
 * in between; a tie that the commit finds, and what the operators then say; cuts without begin(); and how many faces are
 * triangulated for it. No coredcc. */

#include "ubertopo/ops/face_cutter.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/radial.h"

#include "support/bands_fixture.h"

#include <cstdio>
#include <cstring>

using namespace ubertopo;
using namespace ops_test;
using topo::CoedgeRef;
using topo::EditCode;
using topo::FaceRef;
using topo::VertRef;

namespace {

using Bytes = std::vector<uint8_t>;

/* every column of every group, live rows or not */
Bytes state(const topo::Complex<double> &k)
{
  Bytes out;
  for (uint32_t g = 0; g < topo::kGroupCount; g++) {
    const litestl::attr::AttrGroup &gr = topo::group_of(k, topo::Grp(g));
    for (uint32_t c = 0; c < gr.column_count(); c++) {
      const size_t n = gr.column(c).elem_size(), at = out.size();
      out.resize(at + n * gr.size());
      for (uint32_t r = 0; r < gr.size(); r++) {
        gr.column(c).get_bytes(r, out.data() + at + n * r);
      }
    }
  }
  return out;
}

topo::EditorOptions options(bool later)
{
  topo::EditorOptions o;
  o.validate = topo::ValidateMode::OnCommit;
  o.flat_at_commit = true;
  o.cycles_at_commit = later;
  return o;
}

/* face @p f of @p ed cut into the triangles of its T(f) */
EditCode cut_face(topo::Editor<double> &ed, FaceRef f)
{
  const topo::Complex<double> &k = ed.complex();
  topo::Skeleton<double> sk(k);
  topo::FaceTess<double> tess;
  if (tess.build(k, f, sk) != topo::TessStatus::Ok) {
    return EditCode::NotProjectable;
  }
  std::vector<ops::Tri> tris;
  for (const geom::Triangle &t : tess.triangles()) {
    const geom::Triangle v = tess.ids(t);
    tris.push_back({{v[0], v[1], v[2]}});
  }
  ops::FaceCutter<double> cutter(ed);
  return cutter.cut(f, tris);
}

Outline ring(int n, double r)
{
  Outline o;
  for (int i = 0; i < n; i++) {
    o.push_back({r * std::cos(6.283185307179586 * i / n), r * std::sin(6.283185307179586 * i / n)});
  }
  return o;
}

ops::MeshArrays arrays(const std::vector<V3> &points, const std::vector<std::vector<uint32_t>> &faces)
{
  ops::MeshArrays a;
  for (const V3 &p : points) {
    for (const double c : p) {
      a.positions.append(c);
    }
  }
  for (const auto &f : faces) {
    a.loop_sizes.append(uint32_t(f.size()));
    for (const uint32_t v : f) {
      a.loops.append(v);
    }
  }
  return a;
}

/* a prism with up to four holes */
ops::MeshArrays prism(std::mt19937 &rng, const Turn &t)
{
  std::vector<Outline> holes;
  const int n = int(rng() % 3);
  for (int i = 0; i < n * n; i++) {
    holes.push_back(square(-2 + 4 * (i % n), -2 + 4 * (i / n), between(rng, 0.2, 1.2)));
  }
  return tunnels(ring(7 + int(rng() % 9), 9), holes, between(rng, 0.5, 4), t);
}

/* rooms in a row, which share walls, so that edges have three faces */
ops::MeshArrays rooms(const Turn &t)
{
  Lists l;
  for (const double x : {0.0, 3.0, 6.0, 9.0}) {
    for (const V3 &p : {V3{x, 0, 0}, V3{x, 3, 0}, V3{x, 3, 3}, V3{x, 0, 3}}) {
      l.points.push_back(p);
    }
  }
  l.faces.push_back({0, 3, 2, 1});
  for (uint32_t a = 0; a < 12; a += 4) {
    for (uint32_t i = 0; i < 4; i++) {
      const uint32_t j = (i + 1) % 4;
      l.faces.push_back({a + i, a + j, a + 4 + j, a + 4 + i});
    }
    l.faces.push_back({a + 4, a + 5, a + 6, a + 7});
  }
  l = t(l);
  return arrays(l.points, l.faces);
}

/* ---- every face cut into triangles, sorted once or after each cut ---- */
void test_same()
{
  std::mt19937 rng(61);
  uint32_t inexact = 0, cuts = 0;
  for (int i = 0; i < 30; i++) {
    const Turn t = i % 4 == 0 ? Turn() : random_turn(rng, i % 4 == 1 ? 0 : i % 4 == 2 ? 100 : 1e5);
    const ops::MeshArrays a = i % 5 == 4 ? rooms(t) : prism(rng, t);
    Bytes after[2];
    for (const bool later : {false, true}) {
      Made m(a, "same");
      UT_CHECK(m.ok);
      inexact += marked(m.k);
      topo::Editor<double> ed(m.k, &m.j, nullptr, options(later));
      const Bytes before = state(m.k);
      UT_CHECK(ed.begin("cut") == EditCode::Ok);
      for (const FaceRef f : every_face(m.k)) {
        UT_CHECK(cut_face(ed, f) == EditCode::Ok);
      }
      UT_CHECK(ed.commit() == EditCode::Ok);
      after[later] = state(m.k);
      cuts += m.live(topo::Grp::Faces);
      UT_CHECK(ed.undo() == EditCode::Ok && state(m.k) == before);
      UT_CHECK(ed.redo() == EditCode::Ok && state(m.k) == after[later]);
      UT_CHECK(m.valid(ed));
    }
    UT_CHECK(after[0] == after[1]);
  }
  UT_CHECK(inexact > 150 && cuts > 1500);
}

/* ---- inner transactions and other primitives while cycles wait ---- */
void test_between()
{
  std::mt19937 rng(62);
  for (int i = 0; i < 16; i++) {
    const ops::MeshArrays a = i % 2 ? rooms(random_turn(rng, 5)) : prism(rng, random_turn(rng, 5));
    std::vector<Bytes> seen[2];
    for (const bool later : {false, true}) {
      Made m(a, "between");
      topo::Editor<double> ed(m.k, &m.j, nullptr, options(later));
      const std::vector<FaceRef> fs = every_face(m.k);
      const auto look = [&] { seen[later].push_back(state(m.k)); };
      const auto hint = [&](FaceRef f) { return ed.set_side_hint(f, 0, ident::derive(ident::tag::TestOnly, "hint")); };
      const Bytes before = state(m.k);
      UT_CHECK(ed.begin("outer") == EditCode::Ok);
      UT_CHECK(cut_face(ed, fs[0]) == EditCode::Ok);
      /* another primitive sorts them, and rolling it back leaves them waiting again */
      UT_CHECK(ed.begin("inner") == EditCode::Ok);
      UT_CHECK(hint(fs[1]) == EditCode::Ok);
      look();
      UT_CHECK(cut_face(ed, fs[1]) == EditCode::Ok && ed.rollback() == EditCode::Ok);
      /* so does the end of an inner transaction */
      UT_CHECK(ed.begin("inner") == EditCode::Ok);
      UT_CHECK(cut_face(ed, fs[2]) == EditCode::Ok && ed.commit() == EditCode::Ok);
      look();
      /* a cut that is refused takes nothing with it */
      UT_CHECK(cut_face(ed, fs.back()) == EditCode::Ok);
      UT_CHECK(ed.split_face(fs[0], VertRef(0), VertRef(0)) != EditCode::Ok);
      UT_CHECK(ed.commit() == EditCode::Ok);
      look();
      UT_CHECK(ed.undo() == EditCode::Ok && state(m.k) == before);
      UT_CHECK(ed.redo() == EditCode::Ok);
      look();
      UT_CHECK(m.valid(ed) && ed.undo() != EditCode::NothingToUndo);
    }
    UT_CHECK(seen[0] == seen[1]);
  }
}

/* ---- an operator that is refused after some cuts ---- */
void test_refused()
{
  std::mt19937 rng(63);
  for (int i = 0; i < 20; i++) {
    Made m(tunnels({{0, 0}, {4, 0}, {4, 4}, {0, 4}}, {}, 4, random_turn(rng, 5)), "refused");
    topo::Editor<double> ed(m.k, &m.j, nullptr, options(false));
    std::vector<FaceRef> fs = every_face(m.k);
    /* a wire on the last face, across both of its diagonals */
    const FaceRef last = fs.back();
    std::vector<V3> p;
    m.k.for_each_coedge(m.k.first_loop(last), [&](CoedgeRef c) {
      const auto &q = m.k.pos(m.k.start_vert(c));
      p.push_back({q[0], q[1], q[2]});
    });
    UT_CHECK(p.size() == 4);
    VertRef ends[2];
    for (uint32_t e = 0; e < 2; e++) {
      const double v = e ? 0.9 : 0.1;
      V3 at;
      for (int x = 0; x < 3; x++) {
        at[x] = (1 - v) * (p[0][x] + p[1][x]) / 2 + v * (p[3][x] + p[2][x]) / 2;
      }
      UT_CHECK(ed.make_vertex(point(at), ident::derive(ident::tag::TestOnly, "end", e), &ends[e]) == EditCode::Ok);
      UT_CHECK(ed.embed_vertex(ends[e], topo::EmbedTarget::face(last)) == EditCode::Ok);
    }
    UT_CHECK(ed.make_edge(ends[0], ends[1], ident::kNoId, nullptr, topo::EmbedTarget::face(last)) == EditCode::Ok);
    const Bytes before = state(m.k);
    ops::TriangulateResult r;
    UT_CHECK(split(ed, fs, r) == EditCode::InclusionOnChord && r.issue.id == m.k.face_id(last));
    UT_CHECK(state(m.k) == before && ed.depth() == 0);
    fs.pop_back();
    UT_CHECK(split(ed, fs, r) == EditCode::Ok && r.face_ids.size() == 10 && m.valid(ed));
  }
}

/* ---- two sheets that lie on each other at an edge ---- */
void test_tie()
{
  Made m(arrays({{0, 0, 0}, {4, 0, 0}, {5, 1e-15, 2}, {4, 0, 4}, {0, 0, 4}, {9, 0, 0}, {9, 0, 4}},
                {{0, 1, 2, 3, 4}, {0, 5, 6, 4}}),
         "tie");
  UT_CHECK(m.ok && marked(m.k) == 1);
  const Bytes before = state(m.k);
  for (const bool later : {false, true}) {
    topo::Editor<double> ed(m.k, &m.j, nullptr, options(later));
    UT_CHECK(ed.begin("cut") == EditCode::Ok);
    const FaceRef f = m.k.face_proj_axis(FaceRef(0)) >= 0 ? FaceRef(0) : FaceRef(1);
    UT_CHECK(cut_face(ed, f) == (later ? EditCode::Ok : EditCode::RadialTie));
    if (later) {
      UT_CHECK(ed.commit() == EditCode::RadialTie && ed.report().kind == ident::ElemKind::Face);
    }
    else {
      UT_CHECK(ed.rollback() == EditCode::Ok);
    }
    UT_CHECK(ed.depth() == 0 && state(m.k) == before);
    ops::TriangulateResult r; /* names the face, not a piece */
    UT_CHECK(split(ed, {f}, r) == EditCode::RadialTie && r.issue.code == EditCode::RadialTie);
    UT_CHECK(r.issue.kind == ident::ElemKind::Face && r.issue.id == m.k.face_id(f));
    UT_CHECK(state(m.k) == before);
  }
}

/* ---- the operators are refused as if they sorted after each cut ---- */
void test_first_refusal()
{
  /* test_tie's sheets, and a square with a wire across both of its diagonals */
  Made m(arrays({{0, 0, 0}, {4, 0, 0}, {5, 1e-15, 2}, {4, 0, 4}, {0, 0, 4}, {9, 0, 0}, {9, 0, 4},
                 {0, 9, 0}, {4, 9, 0}, {4, 9, 4}, {0, 9, 4}},
                {{0, 1, 2, 3, 4}, {0, 5, 6, 4}, {7, 8, 9, 10}}),
         "first");
  UT_CHECK(m.ok);
  topo::Editor<double> ed(m.k, &m.j, nullptr, options(false));
  FaceRef sheet, wired;
  for (const FaceRef f : every_face(m.k)) {
    if (m.k.face_proj_axis(f) >= 0) {
      sheet = f;
    }
    m.k.for_each_coedge(m.k.first_loop(f), [&](CoedgeRef c) { wired = m.k.pos(m.k.start_vert(c))[1] > 5 ? f : wired; });
  }
  VertRef ends[2];
  for (uint32_t e = 0; e < 2; e++) {
    UT_CHECK(ed.make_vertex(point({2, 9, e ? 3.5 : 0.5}), ident::derive(ident::tag::TestOnly, "end", e), &ends[e]) ==
             EditCode::Ok);
    UT_CHECK(ed.embed_vertex(ends[e], topo::EmbedTarget::face(wired)) == EditCode::Ok);
  }
  UT_CHECK(ed.make_edge(ends[0], ends[1], ident::kNoId, nullptr, topo::EmbedTarget::face(wired)) == EditCode::Ok);
  const Bytes before = state(m.k);
  ops::TriangulateResult r;
  UT_CHECK(split(ed, {sheet, wired}, r) == EditCode::RadialTie && r.issue.id == m.k.face_id(sheet));
  UT_CHECK(split(ed, {wired, sheet}, r) == EditCode::InclusionOnChord && r.issue.id == m.k.face_id(wired));
  UT_CHECK(state(m.k) == before && ed.depth() == 0 && !ed.options().cycles_at_commit);
}

/* ---- a tie that only pieces between two cuts have doesn't refuse the call ---- */
void test_passing_tie()
{
  Made m(arrays({{0x1.7428007acac58p-2, -0x1.c9266025aff3ap-1, 0x1.c079e4fc50782p-1},
                 {0x1.10775d6aee2c3p+2, 0x1.1e26f9ff95380p-6, 0x1.f19b0698ed2d6p-1},
                 {0x1.446f28275550cp+0, -0x1.1b021ebe77fffp+2, -0x1.29467f14e5934p+1},
                 {0x1.4a50a76d16d40p+2, -0x1.c17e577f84d88p+1, -0x1.1cfe36adbe660p+1},
                 {0x1.64dd2b9df9de3p+0, -0x1.3aa9b4d428140p+2, -0x1.62a6c83ae2472p+1},
                 {0x1.526c284abff76p+2, -0x1.0066c1d572805p+2, -0x1.565e7fd3bb19cp+1}},
                {{0, 2, 3, 1}, {0, 1, 5, 4}}),
         "t"); /* the ids come from the name */
  UT_CHECK(m.ok);
  topo::Editor<double> ed(m.k, &m.j, nullptr, {topo::ValidateMode::OnCommit});
  const ops::BandCuts c = bands({0x1.7dda6146c4958p-3, -0x1.74b9f155bc84cp-1, -0x1.51cba9fcd9081p-1}, 3);
  ops::CutBandsResult b;
  UT_CHECK(cut(ed, every_face(m.k), c, b) == EditCode::Ok);
  ops::TriangulateResult r;
  UT_CHECK(split(ed, every_face(m.k), r) == EditCode::Ok && m.valid(ed));
  const Bytes after = state(m.k);
  UT_CHECK(ed.undo() == EditCode::Ok && ed.redo() == EditCode::Ok && state(m.k) == after);
}

/* ---- a cut without begin() is a transaction of its own ---- */
void test_alone()
{
  std::mt19937 rng(66);
  for (int i = 0; i < 6; i++) {
    const ops::MeshArrays a = rooms(random_turn(rng, 5));
    Bytes after[2];
    for (const bool later : {false, true}) {
      Made m(a, "alone");
      topo::Editor<double> ed(m.k, &m.j, nullptr, options(later));
      const std::vector<FaceRef> fs = every_face(m.k);
      for (const FaceRef f : fs) {
        std::vector<VertRef> v;
        m.k.for_each_coedge(m.k.first_loop(f), [&](CoedgeRef c) { v.push_back(m.k.start_vert(c)); });
        UT_CHECK(ed.split_face(f, v[0], v[2]) == EditCode::Ok);
      }
      UT_CHECK(m.valid(ed) && ed.depth() == 0);
      UT_CHECK(ed.set_side_hint(fs[0], 0, ident::derive(ident::tag::TestOnly, "hint")) == EditCode::Ok);
      after[later] = state(m.k);
    }
    UT_CHECK(after[0] == after[1]);
  }
}

/* ---- the work: each face is triangulated at most once ---- */
void test_work()
{
  std::mt19937 rng(64);
  std::vector<Outline> holes;
  for (int i = 0; i < 25; i++) {
    holes.push_back(square(i % 5 + 0.5, i / 5 + 0.5, 0.3));
  }
  const Turn t = random_turn(rng, 5);
  Made m(tunnels({{0, 0}, {5, 0}, {5, 5}, {0, 5}}, holes, 1, t), "work");
  topo::Editor<double> ed(m.k, &m.j, nullptr, options(false));
  const auto work = [&](auto &&edit) {
    const uint64_t n = ed.cycle_faces();
    UT_CHECK(edit() == EditCode::Ok);
    return ed.cycle_faces() - n;
  };
  const uint32_t whole = m.live(topo::Grp::Faces);
  const V3 x = t({1, 0, 0}), o = t({0, 0, 0});
  ops::CutBandsResult r;
  const uint64_t banded = work([&] { return cut(ed, every_face(m.k), bands({x[0] - o[0], x[1] - o[1], x[2] - o[2]}, 20), r); });
  const uint32_t pieces = m.live(topo::Grp::Faces);
  UT_CHECK(pieces > 3 * whole && banded > 0 && banded <= whole + pieces); /* split_edges sorts once too */
  UT_CHECK(ed.undo() == EditCode::Ok);
  UT_CHECK(work([&] { return ed.redo(); }) <= whole + pieces);
  ops::TriangulateResult tr;
  UT_CHECK(work([&] { return split(ed, every_face(m.k), tr); }) <= m.live(topo::Grp::Faces));
  UT_CHECK(m.live(topo::Grp::Faces) > pieces);
  /* redo sorts when the first run did */
  UT_CHECK(ed.undo() == EditCode::Ok && ed.begin("cut") == EditCode::Ok);
  const uint64_t each = work([&] {
    EditCode c = EditCode::Ok;
    for (const FaceRef f : every_face(m.k)) {
      c = c == EditCode::Ok ? cut_face(ed, f) : c;
    }
    return c == EditCode::Ok ? ed.commit() : c;
  });
  UT_CHECK(each > m.live(topo::Grp::Faces) && ed.undo() == EditCode::Ok);
  UT_CHECK(work([&] { return ed.redo(); }) == each);
}

/* ---- the third point of each corner, against a search through all triangles ---- */
void test_third_points()
{
  std::mt19937 rng(65);
  for (int i = 0; i < 40; i++) {
    Made m(prism(rng, random_turn(rng, 5)), "third");
    topo::Skeleton<double> sk(m.k);
    for (const FaceRef f : every_face(m.k)) {
      litestl::util::Vector<std::pair<CoedgeRef, geom::Point<double>>> got;
      if (!topo::projected_third_vertices<double>(m.k, f, got, sk)) {
        UT_CHECK(m.k.face_proj_axis(f) < 0);
        continue;
      }
      topo::FaceTess<double> tess;
      UT_CHECK(tess.build(m.k, f, sk) == topo::TessStatus::Ok);
      size_t n = 0;
      m.k.for_each_loop(f, [&](topo::LoopRef l) { m.k.for_each_coedge(l, [&](CoedgeRef) { n++; }); });
      UT_CHECK(got.size() == n);
      for (const auto &[c, p] : got) {
        const uint32_t a = m.k.start_vert(c).i, b = m.k.end_vert(c).i;
        uint32_t hits = 0;
        for (const geom::Triangle &t : tess.triangles()) {
          const geom::Triangle v = tess.ids(t);
          for (int j = 0; j < 3; j++) {
            hits += v[j] == a && v[(j + 1) % 3] == b && m.k.pos(VertRef(v[(j + 2) % 3])) == p;
          }
        }
        UT_CHECK(hits == 1);
      }
    }
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_same();
  test_between();
  test_refused();
  test_tie();
  test_first_refusal();
  test_passing_tie();
  test_alone();
  test_work();
  test_third_points();
  return ut_test_end();
}