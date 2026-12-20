/* Whether regions are solid or empty, through edits and a rebuild (plan
 * 2026-12-19-region-occupancy, "Splits and merges"): every row of its table,
 * and the primitives that keep .f.region for it: flip_face, split_face,
 * imprint, connect_loops and what inverts them. */

#include <algorithm>
#include <vector>

#include "support/occupancy_fixture.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using geom::Lattice;
using ident::PersistentId;
using test::face_verts;
using test::Fixture;
using test::fresh_id;
using test::GridBuilder;
using test::I3;
using test::make_quad;
using test::O;
using test::pt;

namespace {

/* ---- a row of cells of size 4 along x, from 0 ---- */

template <geom::CoordType C> struct Row : Fixture<C> {
  using Fixture<C>::k;
  /* along y: faces are named by where they are, and a join keeps the face whose
   * name is smaller, so it decides which faces survive */
  static inline int64_t shift = 0;
  Editor<C> ed;
  PersistentId start;

  explicit Row(std::initializer_list<O> values) : ed(k, &this->j, nullptr, test::occupancy_options())
  {
    GridBuilder<C> g;
    for (int64_t i = 0; i < int64_t(values.size()); i++) {
      g.box({4 * i, shift, 0}, {4 * i + 4, shift + 4, 4});
    }
    test::build_grid(*this, g);
    int64_t x = 0;
    for (O v : values) {
      UT_CHECK(set_occupancy(k, inner(top(x)), v));
      x += 4;
    }
    start = content_hash(k);
  }
  static I3 corner(int64_t x, int i)
  {
    const int64_t y[4] = {0, 4, 4, 0}, z[4] = {0, 0, 4, 4};
    return {x, shift + y[i % 4], z[i % 4]};
  }
  VertRef vert(int64_t x, int i) const
  {
    return this->vert_at(corner(x, i));
  }
  FaceRef top(int64_t x) const
  {
    return this->face_with({corner(x, 2), corner(x, 3), corner(x + 4, 2), corner(x + 4, 3)});
  }
  FaceRef wall(int64_t x) const
  {
    return this->face_with({corner(x, 0), corner(x, 1), corner(x, 2), corner(x, 3)});
  }
  /* the region on a face's bounded side */
  RegionRef inner(FaceRef f) const
  {
    return k.region(f, k.region(f, 0).i == 0 ? 1 : 0);
  }
  O at(FaceRef f) const
  {
    return occupancy(k, inner(f));
  }
  /* four new side faces, looking outwards, from x = a to x = b, where the corners are; with @p
   * cap new corners and an end face at b */
  void tube(int64_t a, int64_t b, bool cap)
  {
    VertRef p[4], q[4];
    for (int i = 0; i < 4; i++) {
      p[i] = vert(a, i);
      if (cap) {
        EDIT_OK(ed, ed.make_vertex(pt<C>(corner(b, i)), fresh_id(), &q[i]));
      }
      else {
        q[i] = vert(b, i);
      }
    }
    for (int i = 0; i < 4; i++) {
      if (!this->edge_between(corner(a, i), corner(b, i))) {
        EDIT_OK(ed, ed.make_edge(p[i], q[i], fresh_id()));
      }
      if (cap) {
        EDIT_OK(ed, ed.make_edge(q[i], q[(i + 1) % 4], fresh_id()));
      }
    }
    for (int i = 0; i < 4; i++) {
      EDIT_OK(ed, make_quad(ed, {p[i], p[(i + 1) % 4], q[(i + 1) % 4], q[i]}));
    }
    if (cap) {
      EDIT_OK(ed, make_quad(ed, {q[0], q[1], q[2], q[3]}));
    }
  }
  void rebuild(uint32_t regions)
  {
    EDIT_OK(ed, ed.rebuild_regions());
    UT_CHECK(this->valid() && k.regions.live_count() == regions);
  }
  void undo_redo()
  {
    test::undo_redo_all(*this, ed, start);
  }
};

/* a solid cut in two, a room divided */
template <geom::CoordType C> void test_cut()
{
  for (O v : {O::Solid, O::Empty}) {
    Row<C> r{v};
    VertRef m[4];
    for (int i = 0; i < 4; i++) {
      EDIT_OK(r.ed, r.ed.split_edge(r.edge_between(r.corner(0, i), r.corner(4, i)), pt<C>(r.corner(2, i)), &m[i]));
    }
    for (int i = 0; i < 4; i++) {
      const VertRef a = m[i], b = m[(i + 1) % 4];
      FaceRef side;
      r.k.faces.for_each_live([&](uint32_t x) {
        const auto vs = face_verts(r.k, FaceRef(x));
        if (std::count(vs.begin(), vs.end(), a) && std::count(vs.begin(), vs.end(), b)) {
          side = FaceRef(x);
        }
      });
      FaceRef other;
      EDIT_OK(r.ed, r.ed.split_face(side, a, b, &other));
      UT_CHECK(r.k.region(side, 0) == r.k.region(other, 0) && r.k.region(side, 1) == r.k.region(other, 1));
    }
    EDIT_OK(r.ed, make_quad(r.ed, {m[0], m[1], m[2], m[3]}));
    r.rebuild(3);
    UT_CHECK(r.at(r.wall(0)) == v && r.at(r.wall(4)) == v);
    r.undo_redo();
  }
}

/* new faces: a solid extended, a block built onto it, every face replaced */
template <geom::CoordType C> void test_new_faces()
{
  {
    Row<C> r{O::Solid};
    EDIT_OK(r.ed, r.ed.kill_face(r.wall(4)));
    r.tube(4, 8, true);
    r.rebuild(2);
    UT_CHECK(r.at(r.wall(0)) == O::Solid);
    r.undo_redo();
  }
  {
    Row<C> r{O::Solid};
    r.tube(4, 8, true);
    r.rebuild(3);
    UT_CHECK(r.at(r.wall(0)) == O::Solid && r.at(r.wall(8)) == O::Unknown);
  }
  {
    Row<C> r{O::Solid};
    std::vector<uint32_t> fs;
    r.k.faces.for_each_live([&](uint32_t f) { fs.push_back(f); });
    for (uint32_t f : fs) {
      const auto vs = face_verts(r.k, FaceRef(f));
      EDIT_OK(r.ed, r.ed.kill_face(FaceRef(f)));
      EDIT_OK(r.ed, make_quad(r.ed, vs));
    }
    r.rebuild(2);
    UT_CHECK(r.at(r.wall(0)) == O::Unknown);
  }
}

/* the walls between three cells removed; then also the coplanar faces joined */
template <geom::CoordType C> void test_merge()
{
  struct Case {
    O outer, middle, want;
  };
  for (const Case &c : {Case{O::Solid, O::Solid, O::Solid},
                        Case{O::Solid, O::Empty, O::Unknown},
                        Case{O::Empty, O::Solid, O::Unknown},
                        Case{O::Solid, O::Unknown, O::Unknown},
                        Case{O::Empty, O::Empty, O::Empty}})
  {
    for (int mode = 0; mode < 4; mode++) { /* keep the faces; join_faces; the same and compact; unimprint */
      Row<C> r{c.outer, c.middle, c.outer};
      const FaceRef mid = r.top(4);
      UT_CHECK(r.at(mid) == c.middle);
      EDIT_OK(r.ed, r.ed.kill_face(r.wall(4)));
      EDIT_OK(r.ed, r.ed.kill_face(r.wall(8)));
      for (int64_t x : {4, 8}) {
        for (int i = 0; mode > 0 && i < 4; i++) {
          const EdgeRef e = r.edge_between(r.corner(x, i), r.corner(x, i + 1));
          EDIT_OK(r.ed, mode == 3 ? r.ed.unimprint(e) : r.ed.join_faces(e));
        }
        if (mode == 2) {
          EDIT_OK(r.ed, r.ed.compact());
        }
      }
      UT_CHECK(mode == 0 || r.k.faces.live_count() == 6);
      r.rebuild(2);
      UT_CHECK(r.at(r.wall(0)) == c.want);
      r.undo_redo();
    }
  }
}

/* As above, with the middle cell losing every side to the cells next to it. Only
 * the mark on the joined faces still says that it was there: a survivor that just
 * kept its own region would make the result Solid. */
template <geom::CoordType C> void test_middle_absorbed()
{
  uint32_t reached = 0;
  for (Row<C>::shift = 0; Row<C>::shift < 400; Row<C>::shift += 10) {
    Row<C> r{O::Solid, O::Empty, O::Solid};
    const RegionRef mid = r.inner(r.top(4));
    EDIT_OK(r.ed, r.ed.kill_face(r.wall(4)));
    EDIT_OK(r.ed, r.ed.kill_face(r.wall(8)));
    uint32_t absorbed = 0;
    for (int i = 0; i < 4; i++) {
      FaceRef middle;
      r.k.for_each_radial(r.edge_between(r.corner(4, i), r.corner(4, i + 1)), [&](CoedgeRef c) {
        const FaceRef f = r.k.face_of(c);
        middle = r.k.region(f, 0) == mid || r.k.region(f, 1) == mid ? f : middle;
      });
      UT_CHECK(bool(middle));
      const PersistentId name = r.k.face_id(middle);
      FaceRef survivor;
      EDIT_OK(r.ed, r.ed.join_faces(r.edge_between(r.corner(4, i), r.corner(4, i + 1))));
      EDIT_OK(r.ed, r.ed.join_faces(r.edge_between(r.corner(8, i), r.corner(8, i + 1)), &survivor));
      absorbed += !(r.k.face_id(survivor) == name);
    }
    reached += absorbed == 4;
    r.rebuild(2);
    UT_CHECK(r.at(r.wall(0)) == O::Unknown);
  }
  Row<C>::shift = 0;
  UT_CHECK(reached > 0);
}

/* a face made since the rebuild, joined with an old one: the old one's regions
 * stay, also if the new face survives */
template <geom::CoordType C> void test_new_joined()
{
  uint32_t reached = 0;
  for (int n = 0; n < 8; n++) {
    Row<C> r{O::Solid};
    EDIT_OK(r.ed, r.ed.kill_face(r.wall(4)));
    r.tube(4, 8, true);
    for (int i = 0; i < 4; i++) {
      const FaceRef made = r.face_with({r.corner(4, i), r.corner(4, i + 1), r.corner(8, i), r.corner(8, i + 1)});
      UT_CHECK(r.k.region(made, 0).i == NONE && r.k.region(made, 1).i == NONE);
      const PersistentId name = r.k.face_id(made);
      FaceRef survivor;
      EDIT_OK(r.ed, r.ed.join_faces(r.edge_between(r.corner(4, i), r.corner(4, i + 1)), &survivor));
      reached += r.k.face_id(survivor) == name;
      UT_CHECK(r.k.region(survivor, 0).i + r.k.region(survivor, 1).i == 1); /* outside and the solid */
    }
    r.rebuild(2);
    UT_CHECK(r.at(r.wall(0)) == O::Solid);
    r.undo_redo();
  }
  UT_CHECK(reached > 0);
}

/* a region with every side gone leaves no vote: the two stated limits */
template <geom::CoordType C> void test_no_vote()
{
  /* the room between two solids: its faces killed, its place closed again */
  Row<C> r{O::Solid, O::Empty, O::Solid};
  const RegionRef mid = r.inner(r.top(4));
  std::vector<uint32_t> fs;
  r.k.faces.for_each_live([&](uint32_t f) {
    if (r.k.region(FaceRef(f), 0) == mid || r.k.region(FaceRef(f), 1) == mid) {
      fs.push_back(f);
    }
  });
  UT_CHECK(fs.size() == 6);
  for (uint32_t f : fs) {
    EDIT_OK(r.ed, r.ed.kill_face(FaceRef(f)));
  }
  r.tube(4, 8, false);
  r.rebuild(2);
  UT_CHECK(r.at(r.wall(0)) == O::Solid);
}

/* a void in a solid, some or all of its faces killed */
template <geom::CoordType C> void test_void_removed()
{
  for (int n : {1, 5, 6}) {
    Fixture<C> f;
    GridBuilder<C> g;
    g.box({0, 0, 0}, {20, 20, 20});
    g.box({5, 5, 5}, {10, 10, 10});
    test::build_grid(f, g);
    const FaceRef bottom = f.face_with({{0, 0, 0}, {20, 20, 0}});
    const RegionRef solid = f.k.region(bottom, f.k.region(bottom, 0).i == 0 ? 1 : 0);
    UT_CHECK(set_occupancy(f.k, solid, O::Solid) && set_occupancy(f.k, RegionRef(3 - solid.i), O::Empty));
    const PersistentId h0 = content_hash(f.k);
    Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
    std::vector<uint32_t> fs;
    f.k.faces.for_each_live([&](uint32_t x) {
      if (f.k.region(FaceRef(x), 0).i != 0 && f.k.region(FaceRef(x), 1).i != 0) {
        fs.push_back(x);
      }
    });
    UT_CHECK(fs.size() == 6);
    for (int i = 0; i < n; i++) {
      EDIT_OK(ed, ed.kill_face(FaceRef(fs[size_t(i)])));
    }
    EDIT_OK(ed, ed.rebuild_regions());
    UT_CHECK(f.k.regions.live_count() == 2 && occupancy(f.k, RegionRef(1)) == (n == 6 ? O::Solid : O::Unknown));
    if (n == 5) { /* the last one after a rebuild: too late */
      EDIT_OK(ed, ed.kill_face(FaceRef(fs[5])));
      EDIT_OK(ed, ed.rebuild_regions());
      UT_CHECK(occupancy(f.k, RegionRef(1)) == O::Unknown);
    }
    test::undo_redo_all(f, ed, h0);
  }
}

/* a new closed shell inside a solid */
template <geom::CoordType C> void test_new_shell()
{
  Fixture<C> f;
  UT_CHECK(f.box({0, 0, 0}, {20, 20, 20}));
  UT_CHECK(set_occupancy(f.k, RegionRef(1), O::Solid));
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
  const I3 p[4] = {{5, 5, 5}, {8, 5, 5}, {5, 8, 5}, {5, 5, 8}};
  VertRef v[4];
  for (int i = 0; i < 4; i++) {
    EDIT_OK(ed, ed.make_vertex(pt<C>(p[i]), fresh_id(), &v[i]));
  }
  for (int i = 0; i < 4; i++) {
    for (int j = i + 1; j < 4; j++) {
      EDIT_OK(ed, ed.make_edge(v[i], v[j], fresh_id()));
    }
  }
  FaceRef q;
  EDIT_OK(ed, make_quad(ed, {v[0], v[2], v[1]}));
  EDIT_OK(ed, make_quad(ed, {v[0], v[1], v[3]}));
  EDIT_OK(ed, make_quad(ed, {v[0], v[3], v[2]}));
  EDIT_OK(ed, make_quad(ed, {v[1], v[2], v[3]}, &q));
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(f.valid() && f.k.regions.live_count() == 3);
  const FaceRef bottom = f.face_with({{0, 0, 0}, {20, 20, 0}});
  const RegionRef solid = f.k.region(bottom, f.k.region(bottom, 0).i == 0 ? 1 : 0);
  UT_CHECK(occupancy(f.k, solid) == O::Solid);
  UT_CHECK(occupancy(f.k, f.k.region(q, f.k.region(q, 0) == solid ? 1 : 0)) == O::Unknown);
}

/* a tetrahedron moved from inside a box, or from outside, into another box */
template <geom::CoordType C> void test_moved_shell()
{
  struct Case {
    bool outside;
    O from, own, to, want;
  };
  for (const Case &c : {Case{false, O::Solid, O::Empty, O::Unknown, O::Unknown},
                        Case{false, O::Empty, O::Solid, O::Solid, O::Unknown},
                        Case{false, O::Empty, O::Solid, O::Empty, O::Empty},
                        Case{true, O::Empty, O::Solid, O::Empty, O::Unknown}})
  {
    Fixture<C> f;
    GridBuilder<C> g;
    const int64_t y = c.outside ? 100 : 0;
    const I3 p[4] = {{8, y + 5, 5}, {5, y + 5, 5}, {5, y + 8, 5}, {5, y + 5, 8}};
    g.box({0, 0, 0}, {20, 20, 20});
    g.box({40, 0, 0}, {60, 20, 20});
    g.face({{p[1], p[2], p[0]}});
    g.face({{p[1], p[0], p[3]}});
    g.face({{p[1], p[3], p[2]}});
    g.face({{p[0], p[2], p[3]}});
    test::build_grid(f, g);
    auto inner = [&](FaceRef x) { return f.k.region(x, f.k.region(x, 0).i == 0 ? 1 : 0); };
    const FaceRef a = f.face_with({{0, 0, 0}, {20, 20, 0}}), b = f.face_with({{40, 0, 0}, {60, 20, 0}}),
                  t = f.face_with({p[0], p[2], p[3]});
    /* the side of t that is the tetrahedron's inside */
    const uint32_t in = f.k.region(t, 0) == (c.outside ? RegionRef(0) : inner(a)) ? 1 : 0;
    UT_CHECK(set_occupancy(f.k, inner(a), c.from) && set_occupancy(f.k, inner(b), c.to) &&
             set_occupancy(f.k, f.k.region(t, in), c.own));
    const PersistentId h0 = content_hash(f.k);
    Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options(ValidateMode::OnCommit));
    EDIT_OK(ed, ed.begin("move"));
    for (const I3 &q : p) {
      EDIT_OK(ed, ed.set_position(f.vert_at(q), pt<C>(I3{q[0] + 40, q[1] - y, q[2]})));
    }
    EDIT_OK(ed, ed.commit());
    EDIT_OK(ed, ed.rebuild_regions());
    UT_CHECK(f.valid());
    UT_CHECK(occupancy(f.k, inner(b)) == c.want);
    UT_CHECK(occupancy(f.k, f.k.region(t, in)) == c.own);
    UT_CHECK(occupancy(f.k, inner(a)) == c.from);
    test::undo_redo_all(f, ed, h0);
  }
}

/* the outside: taken in, and let in */
template <geom::CoordType C> void test_outside()
{
  {
    /* two blocks with air between them, which becomes part of the first */
    Fixture<C> f;
    GridBuilder<C> g;
    g.box({0, 0, 0}, {4, 4, 4});
    g.box({8, 0, 0}, {12, 4, 4});
    test::build_grid(f, g);
    UT_CHECK(set_occupancy(f.k, RegionRef(1), O::Solid) && set_occupancy(f.k, RegionRef(2), O::Solid));
    Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
    auto corner = [](int64_t x, int i) { return Row<C>::corner(x, i); };
    auto wall = [&](int64_t x) { return f.face_with({corner(x, 0), corner(x, 1), corner(x, 2), corner(x, 3)}); };
    auto at = [&](int64_t x) {
      const FaceRef w = wall(x);
      return occupancy(f.k, f.k.region(w, f.k.region(w, 0).i == 0 ? 1 : 0));
    };
    const FaceRef gone = wall(4);
    for (int i = 0; i < 4; i++) {
      EDIT_OK(ed, ed.make_edge(f.vert_at(corner(4, i)), f.vert_at(corner(8, i)), fresh_id()));
    }
    for (int i = 0; i < 4; i++) {
      EDIT_OK(ed, make_quad(ed, {f.vert_at(corner(4, i)), f.vert_at(corner(8, i)), f.vert_at(corner(8, i + 1)),
                                 f.vert_at(corner(4, i + 1))}));
    }
    EDIT_OK(ed, ed.kill_face(gone));
    EDIT_OK(ed, ed.rebuild_regions());
    UT_CHECK(f.valid() && at(0) == O::Unknown && at(12) == O::Solid);
  }
  {
    /* a room opened, and closed again after a rebuild */
    Row<C> r{O::Empty};
    const FaceRef w = r.wall(4);
    const auto vs = face_verts(r.k, w);
    EDIT_OK(r.ed, r.ed.kill_face(w));
    r.rebuild(1);
    UT_CHECK((*occupancy_column(r.k))[0] == 0);
    UT_CHECK(occupancy(r.k, r.k.region(r.wall(0), 0)) == O::Empty);
    EDIT_OK(r.ed, make_quad(r.ed, vs));
    r.rebuild(2);
    UT_CHECK(r.at(r.wall(0)) == O::Unknown);
    r.undo_redo();
  }
}

/* a pillar on a room's floor, its foot imprinted: Empty, as the floor votes */
template <geom::CoordType C> void test_pillar()
{
  Fixture<C> f;
  UT_CHECK(f.box({0, 0, 0}, {20, 20, 20}));
  UT_CHECK(set_occupancy(f.k, RegionRef(1), O::Empty));
  const PersistentId h0 = content_hash(f.k);
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
  const FaceRef floor = f.face_with({{0, 0, 0}, {20, 20, 0}}), roof = f.face_with({{0, 0, 20}, {20, 20, 20}});
  const int64_t q[4][2] = {{5, 5}, {10, 5}, {10, 10}, {5, 10}};
  VertRef b[4], t[4];
  EdgeRef e[4];
  for (int i = 0; i < 4; i++) {
    EDIT_OK(ed, ed.make_vertex(pt<C>(I3{q[i][0], q[i][1], 0}), fresh_id(), &b[i]));
    EDIT_OK(ed, ed.embed_vertex(b[i], EmbedTarget::face(floor)));
    EDIT_OK(ed, ed.make_vertex(pt<C>(I3{q[i][0], q[i][1], 12}), fresh_id(), &t[i]));
  }
  for (int i = 0; i < 4; i++) {
    EDIT_OK(ed, ed.make_edge(b[i], b[(i + 1) % 4], fresh_id(), &e[i], EmbedTarget::face(floor)));
  }
  FaceRef foot;
  EDIT_OK(ed, ed.imprint(floor, std::span<const EdgeRef>(e, 4), &foot));
  UT_CHECK(f.k.region(floor, 0) == f.k.region(foot, 0) && f.k.region(floor, 1) == f.k.region(foot, 1));
  for (int i = 0; i < 4; i++) {
    EDIT_OK(ed, ed.make_edge(b[i], t[i], fresh_id()));
    EDIT_OK(ed, ed.make_edge(t[i], t[(i + 1) % 4], fresh_id()));
  }
  for (int i = 0; i < 4; i++) {
    EDIT_OK(ed, make_quad(ed, {b[i], b[(i + 1) % 4], t[(i + 1) % 4], t[i]}));
  }
  EDIT_OK(ed, make_quad(ed, {t[0], t[1], t[2], t[3]}));
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(f.valid() && f.k.regions.live_count() == 3);
  auto at = [&](FaceRef x) { return occupancy(f.k, f.k.region(x, f.k.region(x, 0).i == 0 ? 1 : 0)); };
  UT_CHECK(at(foot) == O::Empty && at(roof) == O::Empty);
  test::undo_redo_all(f, ed, h0);
}

/* two solids put together so that they share A's wall: B's own wall is dropped,
 * so the only side of B there was outside */
template <geom::CoordType C> void test_attached()
{
  Fixture<C> f;
  GridBuilder<C> g;
  for (int64_t x0 : {0, 8}) { /* triangles: a move keeps them planar */
    const int64_t x1 = x0 + 4;
    const I3 c[8] = {{x0, 0, 0}, {x1, 0, 0}, {x1, 4, 0}, {x0, 4, 0}, {x0, 0, 4}, {x1, 0, 4}, {x1, 4, 4}, {x0, 4, 4}};
    const int q[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    for (const auto &s : q) {
      g.face({{c[s[0]], c[s[1]], c[s[2]]}});
      g.face({{c[s[0]], c[s[2]], c[s[3]]}});
    }
  }
  test::build_grid(f, g);
  UT_CHECK(set_occupancy(f.k, RegionRef(1), O::Solid) && set_occupancy(f.k, RegionRef(2), O::Solid));
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options(ValidateMode::OnCommit));
  auto vert = [&](int64_t x, int i) { return f.vert_at(Row<C>::corner(x, i)); };
  std::vector<uint32_t> gone;
  FaceRef end_a, end_b;
  f.k.faces.for_each_live([&](uint32_t x) {
    auto on = [&](int64_t plane) {
      int n = 0;
      for (VertRef v : face_verts(f.k, FaceRef(x))) {
        for (int i = 0; i < 4; i++) {
          n += v == vert(plane, i);
        }
      }
      return n == 3;
    };
    if (on(8)) {
      gone.push_back(x);
    }
    end_a = on(0) ? FaceRef(x) : end_a;
    end_b = on(12) ? FaceRef(x) : end_b;
  });
  UT_CHECK(gone.size() == 2);
  EDIT_OK(ed, ed.begin("attach"));
  for (uint32_t x : gone) {
    EDIT_OK(ed, ed.kill_face(FaceRef(x)));
  }
  EdgeRef diagonal;
  f.k.edges.for_each_live([&](uint32_t e) {
    if (!f.k.edge_coedge(EdgeRef(e))) {
      diagonal = EdgeRef(e);
    }
  });
  EDIT_OK(ed, ed.kill_edge(diagonal));
  std::vector<std::pair<VertRef, VertRef>> pairs;
  for (int i = 0; i < 4; i++) {
    pairs.push_back({vert(4, i), vert(8, i)});
  }
  for (const auto &p : pairs) {
    EDIT_OK(ed, ed.set_position(p.second, f.k.pos(p.first)));
  }
  EDIT_OK(ed, ed.weld(pairs));
  EDIT_OK(ed, ed.commit());
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(f.valid() && f.k.regions.live_count() == 3);
  auto at = [&](FaceRef x) { return occupancy(f.k, f.k.region(x, f.k.region(x, 0).i == 0 ? 1 : 0)); };
  UT_CHECK(at(end_a) == O::Solid && at(end_b) == O::Unknown);
}

/* connect_loops and disconnect_loops, with flips; a rebuild with nothing new */
template <geom::CoordType C> void test_loops_and_flips()
{
  Fixture<C> f;
  GridBuilder<C> g;
  g.face({{{0, 0, 0}, {20, 0, 0}, {20, 0, 20}, {0, 0, 20}}, {{5, 0, 5}, {5, 0, 10}, {10, 0, 10}, {10, 0, 5}}});
  g.face({{{5, 0, 5}, {10, 0, 5}, {10, 0, 10}, {5, 0, 10}}});
  g.face({{{0, 0, 0}, {0, 20, 0}, {20, 20, 0}, {20, 0, 0}}});
  g.face({{{0, 0, 20}, {20, 0, 20}, {20, 20, 20}, {0, 20, 20}}});
  g.face({{{0, 20, 0}, {0, 20, 20}, {20, 20, 20}, {20, 20, 0}}});
  g.face({{{0, 0, 0}, {0, 0, 20}, {0, 20, 20}, {0, 20, 0}}});
  g.face({{{20, 0, 0}, {20, 20, 0}, {20, 20, 20}, {20, 0, 20}}});
  test::build_grid(f, g);
  UT_CHECK(set_occupancy(f.k, RegionRef(1), O::Solid));
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options(ValidateMode::OnCommit));
  const FaceRef w = f.face_with({{0, 0, 0}, {20, 0, 20}, {5, 0, 5}});
  const PersistentId h0 = content_hash(f.k);
  const std::vector<VertRef> path = {f.vert_at({0, 0, 0}), f.vert_at({5, 0, 5}), f.vert_at({10, 0, 10}),
                                     f.vert_at({20, 0, 20})};
  FaceRef other;
  EdgeRef chord;
  EDIT_OK(ed, ed.connect_loops(w, path, &other, &chord));
  UT_CHECK(f.k.region(w, 0) == f.k.region(other, 0) && f.k.region(w, 1) == f.k.region(other, 1));
  EDIT_OK(ed, ed.flip_face(w));
  UT_CHECK(f.k.region(w, 0) == f.k.region(other, 1) && f.k.region(w, 1) == f.k.region(other, 0));
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(occupancy(f.k, RegionRef(1)) == O::Solid);
  EDIT_OK(ed, ed.flip_face(w));
  EDIT_OK(ed, ed.disconnect_loops(chord));
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(f.valid() && occupancy(f.k, RegionRef(1)) == O::Solid);
  EDIT_OK(ed, ed.rebuild_regions());
  UT_CHECK(occupancy(f.k, RegionRef(1)) == O::Solid);
  test::undo_redo_all(f, ed, h0);

  /* a flip between a solid and a room: each keeps its own */
  Row<C> r{O::Solid, O::Empty};
  EDIT_OK(r.ed, r.ed.flip_face(r.wall(4)));
  r.rebuild(3);
  UT_CHECK(r.at(r.wall(0)) == O::Solid && r.at(r.wall(8)) == O::Empty);
}

/* without the column the editor doesn't write .f.region */
template <geom::CoordType C> void test_unstated()
{
  Fixture<C> f;
  UT_CHECK(f.box());
  Editor<C> ed(f.k, &f.j, nullptr, test::occupancy_options());
  const FaceRef w = f.face_with({{0, 0, 0}, {4, 4, 0}});
  const U32x2 r = f.k.faces.template get<".f.region">()[w.i];
  EDIT_OK(ed, ed.flip_face(w));
  UT_CHECK(f.k.faces.template get<".f.region">()[w.i] == r);
  EDIT_OK(ed, ed.flip_face(w));
  FaceRef other;
  EDIT_OK(ed, ed.split_face(w, f.vert_at({0, 0, 0}), f.vert_at({4, 4, 0}), &other));
  UT_CHECK(f.k.region(other, 0).i == NONE && f.k.region(other, 1).i == NONE);
}

template <geom::CoordType C> void all()
{
  test_cut<C>();
  test_new_faces<C>();
  test_merge<C>();
  test_middle_absorbed<C>();
  test_new_joined<C>();
  test_no_vote<C>();
  test_void_removed<C>();
  test_new_shell<C>();
  test_moved_shell<C>();
  test_outside<C>();
  test_pillar<C>();
  test_attached<C>();
  test_loops_and_flips<C>();
  test_unstated<C>();
}

} // namespace

int main()
{
  all<double>();
  all<float>();
  all<Lattice>();
  return ut_test_end();
}
