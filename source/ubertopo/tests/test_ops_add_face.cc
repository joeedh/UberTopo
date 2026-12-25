/* ops/add_face (plan 2026-12-24-open-edges-add-face): faces taken out of a box, a ring, rooms and random grids of boxes, and
 * added again over the loops that open_loops gives, wound as they were; a hole that isn't flat; and each refusal, with the
 * element and the words it names, and nothing changed. No coredcc. */

#include "ubertopo/ops/add_face.h"
#include "ubertopo/ops/extrude.h"
#include "ubertopo/ops/hole.h"

#include "support/face_lists.h"

#include <cstdio>
#include <cstring>
#include <map>
#include <string>

using namespace ubertopo;
using ident::ElemKind;
using ident::PersistentId;
using ops_test::Face;
using ops_test::Lists;
using ops_test::Shuffled;
using ops_test::V3;
using topo::EditCode;
using topo::FaceRef;
using topo::VertRef;

namespace {

/* adds loops of vertex rows */
ops::AddFaceResult add_rows(Shuffled &m, const std::vector<std::vector<uint32_t>> &loops, EditCode want = EditCode::Ok,
                            const char *seed = "")
{
  std::vector<VertRef> vs;
  std::vector<uint32_t> sizes;
  for (const auto &l : loops) {
    sizes.push_back(uint32_t(l.size()));
    for (const uint32_t v : l) {
      vs.push_back(VertRef(v));
    }
  }
  ops::AddFaceResult r;
  const EditCode c = ops::add_face<double>(m.ed, {vs.data(), vs.size()}, {sizes.data(), sizes.size()}, seed, r);
  if (c != want) {
    fprintf(stderr, "  -> add_face gave %s (%s), not %s\n", topo::edit_code_name(c), r.issue.detail ? r.issue.detail : "",
            topo::edit_code_name(want));
  }
  UT_CHECK(c == want && r.issue.ok() == (c == EditCode::Ok));
  return r;
}

/* the same, by the lists' numbers */
ops::AddFaceResult add(Shuffled &m, const std::vector<Face> &loops, EditCode want = EditCode::Ok, const char *seed = "")
{
  std::vector<std::vector<uint32_t>> rows;
  for (const Face &l : loops) {
    rows.emplace_back();
    for (const uint32_t v : l) {
      rows.back().push_back(m.vert(v).i);
    }
  }
  return add_rows(m, rows, want, seed);
}

/* the directed sides of every face, by the lists' numbers: how the complex is wound */
std::set<std::pair<uint32_t, uint32_t>> sides(const Shuffled &m)
{
  std::set<std::pair<uint32_t, uint32_t>> out;
  m.k.coedges.for_each_live([&](uint32_t c) {
    out.emplace(m.number(m.k.start_vert(topo::CoedgeRef(c)).i), m.number(m.k.end_vert(topo::CoedgeRef(c)).i));
  });
  return out;
}

uint32_t regions(const Shuffled &m)
{
  return m.k.regions.live_count();
}

void test_box()
{
  Lists b;
  b.box({0, 0, 0}, {4, 4, 4});
  const Shuffled whole(b, 0);
  for (size_t f = 0; f < 6; f++) {
    PersistentId first;
    for (uint32_t i = 0; i < 8; i++) {
      Shuffled m(b.without({f}), 0);
      UT_CHECK(regions(m) == 1);
      Face q = b.faces[f];
      std::rotate(q.begin(), q.begin() + i % 4, q.end());
      if (i >= 4) {
        std::reverse(q.begin(), q.end());
      }
      const PersistentId h0 = content_hash(m.k);
      const ops::AddFaceResult r = add(m, {q});
      UT_CHECK(r.turned == (i >= 4) && m.face(r.face));
      UT_CHECK(m.valid(m.ed) && regions(m) == 2 && m.loops().empty() && sides(m) == sides(whole));
      /* the corners give the key, whatever their order */
      UT_CHECK(i == 0 || r.face == first);
      first = r.face;
      while (m.j.undo_count()) {
        UT_CHECK(m.ed.undo() == EditCode::Ok);
      }
      UT_CHECK(content_hash(m.k) == h0);
    }
  }
  /* an open tray needs edges too: the sides between top and bottom */
  Shuffled m(b.without({0, 1, 2, 3}), 0);
  for (size_t f = 0; f < 4; f++) {
    add(m, {b.faces[f]});
  }
  UT_CHECK(m.valid(m.ed) && regions(m) == 2 && sides(m) == sides(whole));
}

/* A square pipe with thick walls: its end is a face with a hole. */
void test_pipe_end()
{
  Lists p;
  const auto ring = [](double r, double z) { return std::array<V3, 4>{V3{-r, -r, z}, V3{r, -r, z}, V3{r, r, z}, V3{-r, r, z}}; };
  for (int i = 0; i < 4; i++) {
    const int n = (i + 1) % 4;
    p.quad(ring(4, 0)[i], ring(4, 0)[n], ring(4, 9)[n], ring(4, 9)[i]);
    p.quad(ring(2, 0)[n], ring(2, 0)[i], ring(2, 9)[i], ring(2, 9)[n]);
  }
  for (uint32_t way = 0; way < 16; way++) {
    Shuffled m(p, way);
    std::vector<std::vector<uint32_t>> loops = m.loops();
    UT_CHECK(loops.size() == 4);
    for (const double z : {0.0, 9.0}) {
      std::vector<std::vector<uint32_t>> end;
      for (const auto &l : loops) {
        if (m.k.pos(VertRef(l[0]))[2] == z) {
          end.push_back(l);
        }
      }
      UT_CHECK(end.size() == 2);
      for (int i = 0; i < 2; i++) {
        if (way >> i & 1) {
          std::reverse(end[i].begin(), end[i].end());
        }
      }
      if (way & 4) {
        std::swap(end[0], end[1]);
      }
      add_rows(m, end);
    }
    UT_CHECK(m.valid(m.ed) && regions(m) == 2 && m.loops().empty());
    /* every edge is run once each way */
    UT_CHECK(sides(m).size() == m.k.coedges.live_count());
  }
}

/* a window cut in a wall and in a sheet of one face is a loop, though the wall's own outline isn't; a pane closes it */
void test_window()
{
  Lists b;
  b.box({0, 0, 0}, {4, 4, 4});
  for (const bool sheet : {false, true}) {
    Shuffled m(sheet ? b.without({0, 1, 3, 4, 5}) : b, 0);
    FaceRef front;
    m.k.faces.for_each_live([&](uint32_t f) {
      bool on = true;
      m.k.for_each_coedge(m.k.first_loop(FaceRef(f)), [&](topo::CoedgeRef c) { on = on && m.k.pos(m.k.start_vert(c))[1] == 0; });
      front = on ? FaceRef(f) : front;
    });
    const PersistentId wall = m.k.face_id(front);
    std::vector<topo::Editor<double>::Point> window;
    for (const V3 &p : {V3{1, 0, 1}, V3{2, 0, 1}, V3{2, 0, 2}, V3{1, 0, 2}}) {
      window.push_back({p[0], p[1], p[2]});
    }
    ops::HoleResult hole;
    UT_CHECK(ops::cut_hole<double>(m.ed, front, {window.data(), window.size()}, "", hole) == EditCode::Ok);
    const std::vector<std::vector<uint32_t>> loops = m.loops();
    UT_CHECK(loops.size() == 1 && loops[0].size() == 4 && topo::open_edges(m.k).size() == (sheet ? 8u : 4u));
    if (loops.size() != 1) {
      continue;
    }
    UT_CHECK(m.k.pos(VertRef(loops[0][0]))[0] >= 1 && m.k.pos(VertRef(loops[0][0]))[0] <= 2);
    std::vector<std::vector<uint32_t>> both(loops);
    both.emplace_back();
    m.k.for_each_coedge(m.k.first_loop(front), [&](topo::CoedgeRef c) { both[1].push_back(m.k.start_vert(c).i); });
    const ops::AddFaceResult pane = add_rows(m, loops);
    UT_CHECK(!pane.turned && pane.face != wall && m.face(wall) && m.valid(m.ed) && m.loops().empty());
    UT_CHECK(regions(m) == (sheet ? 1u : 2u));
    /* the wall and the pane taken out, and the wall added with its window first: the window is a loop again */
    if (!sheet) {
      UT_CHECK(m.ed.kill_face(m.face(pane.face)) == EditCode::Ok && m.ed.kill_face(m.face(wall)) == EditCode::Ok);
      const FaceRef again = m.face(add_rows(m, both).face);
      UT_CHECK(topo::outer_loop_index(m.k, again) == 0 && m.valid(m.ed));
      const auto found = m.loops();
      UT_CHECK(found.size() == 1 && std::set<uint32_t>(found[0].begin(), found[0].end()) ==
                                        std::set<uint32_t>(loops[0].begin(), loops[0].end()));
    }
  }
}

/* a hole that isn't flat: refused as one face, closed by two */
void test_bent_hole()
{
  Lists b;
  b.box({0, 0, 0}, {4, 4, 4});
  Shuffled m(b.without({0, 2}), 0);
  const std::vector<std::vector<uint32_t>> loops = m.loops();
  UT_CHECK(loops.size() == 1 && loops[0].size() == 6);
  const PersistentId h0 = content_hash(m.k);
  const ops::AddFaceResult r = add_rows(m, loops, EditCode::NonPlanarFace);
  UT_CHECK(r.issue.kind == ElemKind::Vertex && std::string(r.issue.detail).find("several faces") != std::string::npos);
  UT_CHECK(content_hash(m.k) == h0 && m.j.undo_count() == 0);
  add(m, {b.faces[0]});
  add(m, {b.faces[2]});
  UT_CHECK(m.valid(m.ed) && regions(m) == 2 && m.loops().empty());
  /* a warped top, by triangles; the second one's missing side is there already */
  Lists w = b;
  w.points[w.faces[5][0]][2] = 5; /* one corner of the top is higher: the walls beside it stop being flat */
  const Face top = w.faces[5];
  Lists open{w.points, {w.faces[4]}};
  for (size_t f = 0; f < 4; f++) {
    const Face &q = w.faces[f];
    open.faces.push_back({q[0], q[1], q[2]});
    open.faces.push_back({q[0], q[2], q[3]});
  }
  Shuffled n(open, 0);
  add(n, {top}, EditCode::NonPlanarFace);
  add(n, {{top[0], top[1], top[2]}});
  UT_CHECK(n.loops().size() == 1 && n.loops()[0].size() == 3);
  add_rows(n, {n.loops()[0]});
  UT_CHECK(n.valid(n.ed) && regions(n) == 2 && n.loops().empty());
}

/* refused, naming @p kind @p id, with @p words in the detail; nothing changed */
void refused(Shuffled &m, const std::vector<Face> &loops, EditCode code, ElemKind kind, PersistentId id, const char *words,
             const char *seed = "")
{
  const PersistentId h0 = content_hash(m.k);
  const uint32_t steps = m.j.undo_count();
  const ops::AddFaceResult r = add(m, loops, code, seed);
  const char *detail = r.issue.detail ? r.issue.detail : "";
  const bool named = r.issue.kind == kind && (id == ident::kNoId ? r.issue.id != id : r.issue.id == id);
  if (!named || !strstr(detail, words)) {
    fprintf(stderr, "  -> %s: named %d, \"%s\"\n", topo::edit_code_name(code), int(named), detail);
  }
  UT_CHECK(named && strstr(detail, words));
  UT_CHECK(content_hash(m.k) == h0 && m.j.undo_count() == steps);
}

void test_refusals()
{
  Lists b;
  b.box({0, 0, 0}, {4, 4, 4});
  const uint32_t mid = b.add({6, 0, 4}), far = b.add({6, 9, 2});
  const uint32_t t0 = b.add({1, 1, 2}), t1 = b.add({3, 1, 2}), t2 = b.add({2, 3, 6});
  b.faces.push_back({mid, far, b.add({7, 9, 9})}); /* mid is on the line of the front's top edge */
  b.faces.push_back({t0, t1, t2});                 /* a loose triangle through the open top */
  const Face top = b.faces[5], left = b.faces[0];
  const uint32_t low = b.add({7, 0, 4}), high = b.add({8, 0, 4});
  Face hexagon, bow;
  for (const V3 &p : {V3{20, 0, 0}, V3{22, 0, 1}, V3{23, 2, 0}, V3{22, 4, 0}, V3{20, 4, 0}, V3{19, 2, 0}}) {
    hexagon.push_back(b.add(p));
  }
  for (const V3 &p : {V3{30, 0, 0}, V3{38, 0, 0}, V3{31, 6, 0}, V3{38, 8, 0}}) {
    bow.push_back(b.add(p));
  }
  Shuffled m(b.without({5}), 0);
  const auto v = [&](uint32_t n) { return m.k.vert_id(m.vert(n)); };
  refused(m, {{top[0], top[1]}}, EditCode::BadLoop, ElemKind::Vertex, v(top[0]), "3 corners");
  refused(m, {{top[0], top[1], top[2], top[1]}}, EditCode::BadLoop, ElemKind::Vertex, v(top[1]), "each corner once");
  UT_CHECK(m.valid(m.ed));
  refused(m, {{top[0], mid, top[1]}}, EditCode::DegenerateLoop, ElemKind::Vertex, v(top[0]), "on one line");
  refused(m, {{top[0], top[1], top[3], top[2]}}, EditCode::DegenerateLoop, ElemKind::Vertex, v(top[0]), "crosses itself");
  refused(m, {top, {mid, low, high}}, EditCode::DegenerateLoop, ElemKind::Vertex, v(mid), "on one line");
  /* the one corner that is off is named, though it is among the first three */
  refused(m, {{hexagon[0], hexagon[1], hexagon[2], hexagon[3], hexagon[4], hexagon[5]}}, EditCode::NonPlanarFace, ElemKind::Vertex,
          v(hexagon[1]), "several faces");
  /* only the new face is at fault: a corner is named */
  refused(m, {{bow[0], bow[1], bow[2], bow[3]}}, EditCode::Invalid, ElemKind::Vertex, v(bow[0]), "crosses or touches itself");
  refused(m, {{top[0], top[1], top[2], far}}, EditCode::NonPlanarFace, ElemKind::Vertex, v(far), "several faces");
  /* a face that exists, and one that covers part of it */
  FaceRef there;
  m.k.faces.for_each_live([&](uint32_t f) {
    ops_test::Corners c;
    m.k.for_each_loop(FaceRef(f), [&](topo::LoopRef l) {
      m.k.for_each_coedge(l, [&](topo::CoedgeRef x) { c.insert(m.number(m.k.start_vert(x).i)); });
    });
    there = c == ops_test::Corners(left.begin(), left.end()) ? FaceRef(f) : there;
  });
  refused(m, {left}, EditCode::RadialTie, ElemKind::Face, m.k.face_id(there), "lies there already");
  refused(m, {{left[0], left[1], left[2]}}, EditCode::RadialTie, ElemKind::Edge, ident::kNoId, "overlap");
  /* the top, through the loose triangle: the triangle is named, not the face that is gone */
  const ops::AddFaceResult crossing = add(m, {top}, EditCode::Invalid);
  UT_CHECK(crossing.issue.kind == ElemKind::Face && m.face(crossing.issue.id));
  uint32_t corners = 0;
  m.k.for_each_loop(m.face(crossing.issue.id), [&](topo::LoopRef l) { corners = m.k.loop_size(l); });
  UT_CHECK(corners == 3);

  /* the key of a face that has moved on: a floor between two storeys */
  Lists c;
  c.box({0, 0, 0}, {4, 4, 4});
  Shuffled n(c.without({5}), 0);
  const ops::AddFaceResult lid = add(n, {c.faces[5]});
  ops::ExtrudeResult up;
  const FaceRef f = n.face(lid.face);
  UT_CHECK(ops::extrude<double>(n.ed, {&f, 1}, {0, 0, 4}, ops::extrude_root("up", {&lid.face, 1}), up) == EditCode::Ok);
  refused(n, {c.faces[5]}, EditCode::DuplicateId, ElemKind::Face, lid.face, "another seed");
  add(n, {c.faces[5]}, EditCode::Ok, "floor");
  UT_CHECK(n.valid(n.ed) && regions(n) == 3);
}

/* rooms in a grid that share walls, with faces missing that share no edge: all of them back from the loops */
void test_rooms()
{
  std::mt19937 rng(11);
  uint32_t added = 0;
  for (int t = 0; t < 150; t++) {
    Lists l;
    std::set<ops_test::Corners> have;
    const int nx = 1 + int(rng() % 3), ny = 1 + int(rng() % 3), nz = 1 + int(rng() % 2);
    for (int i = 0; i < nx * ny * nz; i++) {
      const V3 lo{4.0 * (i % nx), 5.0 * (i / nx % ny), 3.0 * (i / nx / ny)};
      Lists b;
      b.box(lo, {lo[0] + 4, lo[1] + 5, lo[2] + 3});
      for (const Face &f : b.faces) {
        Face g;
        for (const uint32_t v : f) {
          g.push_back(l.add(b.points[v]));
        }
        if (have.insert(ops_test::Corners(g.begin(), g.end())).second) {
          l.faces.push_back(g);
        }
      }
    }
    std::map<std::pair<uint32_t, uint32_t>, int> uses;
    std::set<std::pair<uint32_t, uint32_t>> cut;
    const auto each = [](const Face &f, auto &&fn) {
      for (size_t i = 0; i < f.size(); i++) {
        fn(std::pair<uint32_t, uint32_t>(std::minmax(f[i], f[(i + 1) % f.size()])));
      }
    };
    for (const Face &f : l.faces) {
      each(f, [&](auto e) { uses[e]++; });
    }
    /* a missing face with two edges or more at other walls isn't always found: they aren't open */
    std::set<size_t> gone;
    for (int i = 0; i < 6; i++) {
      const size_t f = rng() % l.faces.size();
      int open = 0;
      bool clear = true;
      each(l.faces[f], [&](auto e) { open += uses[e] == 2, clear = clear && !cut.count(e); });
      if (clear && open >= 3) {
        each(l.faces[f], [&](auto e) { cut.insert(e); });
        gone.insert(f);
      }
    }
    const Shuffled whole(l, 0);
    Shuffled m(l.without(gone), uint32_t(t));
    const std::vector<std::vector<uint32_t>> loops = m.loops();
    if (loops.size() != gone.size()) {
      fprintf(stderr, "  rooms %d (%d x %d x %d): %zu loops for %zu holes\n", t, nx, ny, nz, loops.size(), gone.size());
    }
    UT_CHECK(loops.size() == gone.size());
    for (const auto &f : loops) {
      add_rows(m, {f});
      added++;
    }
    UT_CHECK(m.valid(m.ed) && regions(m) == regions(whole) && regions(m) == uint32_t(nx * ny * nz + 1));
    UT_CHECK(topo::open_edges(m.k).empty() && m.k.faces.live_count() == whole.k.faces.live_count());
  }
  printf("  %u faces added to rooms\n", added);
  UT_CHECK(added > 100);
}

} // namespace

int main()
{
  test_box();
  test_pipe_end();
  test_window();
  test_bent_hole();
  test_refusals();
  test_rooms();
  return ut_test_end();
}
