/* topo/query/open_edges.h (plan 2026-12-24-open-edges-add-face): which edges are open, and the loops they form. Each mesh
 * is tried with its vertices and faces in many orders, since the walk starts at the first row, and with some faces turned
 * round. No coredcc. LITESTL_TEST_SCALE_DIV (sanitizer builds) leaves out the time limit of the long strips. */

#include "support/face_lists.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>

using namespace ubertopo;
using ops_test::Corners;
using ops_test::Face;
using ops_test::Lists;
using ops_test::Shuffled;
using ops_test::V3;

namespace {

constexpr uint32_t kOrders = 100;

/* Set in sanitizer builds, which run 2 to 10 times slower: their times say nothing about the walk. */
bool sanitized()
{
  const char *e = getenv("LITESTL_TEST_SCALE_DIV");
  return e && atoi(e) > 1;
}

/* every order of @p l has @p open open edges and the loops @p want */
void expect(const char *what, const Lists &l, size_t open, const std::multiset<Corners> &want, bool flip = true)
{
  uint32_t wrong = 0;
  for (uint32_t i = 0; i < kOrders; i++) {
    const Shuffled m(l, i, flip && i % 2);
    const std::multiset<Corners> got = m.loop_corners();
    const bool ok = topo::open_edges(m.k).size() == open && got == want;
    if (!ok && wrong++ == 0) {
      fprintf(stderr, "  %s, order %u: %zu open edges, not %zu; loops:", what, i, topo::open_edges(m.k).size(), open);
      for (const Corners &c : got) {
        fprintf(stderr, " [");
        for (const uint32_t v : c) {
          fprintf(stderr, " %u", v);
        }
        fprintf(stderr, " ]");
      }
      fprintf(stderr, "\n");
    }
  }
  if (wrong) {
    fprintf(stderr, "  %s: %u of %u orders wrong\n", what, wrong, kOrders);
  }
  UT_CHECK(wrong == 0);
}

Corners of(const Face &f)
{
  return Corners(f.begin(), f.end());
}

void test_box()
{
  Lists b;
  b.box({0, 0, 0}, {4, 4, 4});
  expect("a closed box", b, 0, {});
  for (size_t f = 0; f < 6; f++) {
    expect("a box without a face", b.without({f}), 4, {of(b.faces[f])});
  }
  /* what is left of two opposite faces is a tube; of two neighbours, one hole round a corner */
  expect("a tube", b.without({0, 1}), 8, {of(b.faces[0]), of(b.faces[1])});
  Corners six = of(b.faces[0]);
  six.insert(b.faces[2].begin(), b.faces[2].end());
  expect("two neighbours missing", b.without({0, 2}), 6, {six});
}

void test_no_loops()
{
  Lists one;
  one.quad({0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0});
  expect("one face", one, 4, {});
  Lists tray;
  tray.box({0, 0, 0}, {4, 4, 4});
  expect("top and bottom alone", tray.without({0, 1, 2, 3}), 8, {});
  Lists room;
  room.box({0, 0, 0}, {4, 4, 4});
  room.box({4, 0, 0}, {8, 4, 4});
  room.faces.erase(room.faces.begin() + 6); /* the wall between them, once */
  expect("two rooms", room, 0, {});
  /* a wall that stands on the edge between two floors */
  Lists wall;
  wall.quad({0, 0, 0}, {4, 0, 0}, {4, 4, 0}, {0, 4, 0});
  wall.quad({4, 0, 0}, {8, 0, 0}, {8, 4, 0}, {4, 4, 0});
  wall.quad({4, 0, 0}, {4, 4, 0}, {4, 4, 4}, {4, 0, 4});
  for (uint32_t i = 0; i < kOrders; i++) {
    /* the outside of two of the three faces: which two is chance */
    const Shuffled m(wall, i, i % 2);
    const std::multiset<Corners> got = m.loop_corners();
    UT_CHECK(topo::open_edges(m.k).size() == 9 && got.size() == 1 && got.begin()->size() == 6);
  }
}

/* holes that touch in a corner, in a sheet of 5 x 5 cells */
void test_sheet()
{
  Lists s;
  std::set<size_t> gone;
  std::multiset<Corners> want;
  Corners outside;
  for (int y = 0; y < 5; y++) {
    for (int x = 0; x < 5; x++) {
      s.quad({double(x), double(y), 0}, {double(x + 1), double(y), 0}, {double(x + 1), double(y + 1), 0},
             {double(x), double(y + 1), 0});
      if ((x == 2 && (y == 1 || y == 3)) || (y == 2 && (x == 1 || x == 3))) {
        gone.insert(s.faces.size() - 1);
        want.insert(of(s.faces.back()));
      }
    }
  }
  for (uint32_t i = 0; i < s.points.size(); i++) {
    const V3 &p = s.points[i];
    if (p[0] == 0 || p[0] == 5 || p[1] == 0 || p[1] == 5) {
      outside.insert(i);
    }
  }
  expect("a sheet", s, 20, {outside});
  want.insert(outside);
  expect("four holes round a cell", s.without(gone), 36, want);
}

/* strips one cell wide: pieces of the outside between two cells' edge aren't holes, flat or not */
void test_strips()
{
  const auto strip = [](int cells, auto &&height) {
    Lists l;
    for (int x = 0; x < cells; x++) {
      const double a = height(x), b = height(x + 1);
      l.quad({double(x), 0, a}, {double(x + 1), 0, b}, {double(x + 1), 1, b}, {double(x), 1, a});
    }
    return l;
  };
  const auto all = [](const Lists &l) {
    Corners c;
    for (uint32_t i = 0; i < l.points.size(); i++) {
      c.insert(i);
    }
    return c;
  };
  const Lists folded = strip(5, [](int x) { return x < 3 ? 0.0 : x - 3 + 1.0; });
  expect("a folded strip", folded, 12, {all(folded)});
  /* long ones must not take a walk along the outside for each cell */
  const auto timed = [&](const char *what, const Lists &l) {
    const Shuffled m(l, 1);
    const auto t0 = std::chrono::steady_clock::now();
    const size_t loops = m.loops().size();
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    printf("  a %s strip of %zu cells: %.1f ms\n", what, l.faces.size(), ms);
    UT_CHECK(loops == 1);
    UT_CHECK(sanitized() || ms < 500);
  };
  timed("wavy", strip(3000, [](int x) { return double(x * 7919 % 13); }));
  timed("folded", strip(3000, [](int x) { return x < 1500 ? 0.0 : x - 1500.0; }));
}

/* every other face of an octahedron: each hole touches the three others */
void test_octahedron()
{
  Lists o;
  const auto p = [](int a, int s) {
    V3 v{0, 0, 0};
    v[a] = s ? 1 : -1;
    return v;
  };
  std::set<size_t> gone;
  std::multiset<Corners> want;
  for (int i = 0; i < 8; i++) {
    const int x = i & 1, y = (i >> 1) & 1, z = (i >> 2) & 1;
    const bool odd = (x + y + z) % 2;
    const uint32_t a = o.add(p(0, x)), b = o.add(p(1, y)), c = o.add(p(2, z));
    o.faces.push_back(odd ? Face{a, b, c} : Face{a, c, b});
    if (odd) {
      gone.insert(o.faces.size() - 1);
      want.insert(Corners{a, b, c});
    }
  }
  expect("an octahedron", o, 0, {});
  expect("half an octahedron", o.without(gone), 12, want, false); /* no edge shows how its faces are wound */
}

/* rooms in a row that share walls: each front, and each two of them, missing */
void test_rooms()
{
  constexpr int kRooms = 5;
  Lists l;
  std::vector<size_t> front;
  for (int r = 0; r < kRooms; r++) {
    Lists b;
    b.box({4.0 * r, 0, 0}, {4.0 * r + 4, 4, 3});
    for (size_t f = r ? 1 : 0; f < 6; f++) { /* the wall between two rooms once */
      std::array<V3, 4> q;
      for (int i = 0; i < 4; i++) {
        q[i] = b.points[b.faces[f][i]];
      }
      l.quad(q[0], q[1], q[2], q[3]);
      if (f == 2) {
        front.push_back(l.faces.size() - 1);
      }
    }
  }
  expect("rooms", l, 0, {});
  for (int a = 0; a < kRooms; a++) {
    const auto shared = [&](int r) { return (r > 0) + (r < kRooms - 1); }; /* fronts' edges at walls between rooms */
    expect("a front missing", l.without({front[a]}), size_t(4 - shared(a)), {of(l.faces[front[a]])});
    for (int b = a + 1; b < kRooms; b++) {
      const size_t open = size_t(8 - shared(a) - shared(b)) + (b == a + 1 ? 1 : 0);
      expect("two fronts missing", l.without({front[a], front[b]}), open, {of(l.faces[front[a]]), of(l.faces[front[b]])});
    }
  }
}

/* every front of a row of rooms missing: the edges between the fronts are open too */
void test_open_row()
{
  for (const int rooms : {2, 3, 5, 8}) {
    Lists l;
    std::multiset<Corners> want;
    for (int r = 0; r < rooms; r++) {
      Lists b;
      b.box({4.0 * r, 0, 0}, {4.0 * r + 4, 4, 3});
      for (size_t f = r ? 1 : 0; f < 6; f++) {
        Face q;
        for (const uint32_t v : b.faces[f]) {
          q.push_back(l.add(b.points[v]));
        }
        if (f == 2) {
          want.insert(of(q));
        }
        else {
          l.faces.push_back(q);
        }
      }
    }
    expect("all fronts missing", l, size_t(3 * rooms + 1), want);
  }
}

/* a wire in place of the edge between two missing faces closes both holes */
void test_wire()
{
  Lists b;
  b.box({0, 0, 0}, {4, 4, 4});
  Shuffled m(b, 0);
  for (const size_t gone : {0, 2}) {
    topo::FaceRef f;
    m.k.faces.for_each_live([&](uint32_t x) {
      Corners c;
      m.k.for_each_coedge(m.k.first_loop(topo::FaceRef(x)), [&](topo::CoedgeRef e) { c.insert(m.number(m.k.start_vert(e).i)); });
      f = c == of(b.faces[gone]) ? topo::FaceRef(x) : f;
    });
    UT_CHECK(m.ed.kill_face(f) == topo::EditCode::Ok);
  }
  UT_CHECK(m.k.edges.live_count() == 12 && topo::open_edges(m.k).size() == 6);
  UT_CHECK((m.loop_corners() == std::multiset<Corners>{of(b.faces[0]), of(b.faces[2])}));
}

/* solids of random cubes, with faces missing that share no edge */
void test_random()
{
  std::mt19937 rng(7);
  uint32_t holes = 0, wrong = 0;
  for (int t = 0; t < 400; t++) {
    bool full[5][5][5] = {};
    for (int i = 0; i < 27; i++) {
      full[1 + i % 3][1 + i / 3 % 3][1 + i / 9] = rng() % 100 < 60;
    }
    Lists l;
    for (int i = 0; i < 27; i++) {
      const int c[3] = {1 + i % 3, 1 + i / 3 % 3, 1 + i / 9};
      if (!full[c[0]][c[1]][c[2]]) {
        continue;
      }
      Lists b;
      b.box({double(c[0]), double(c[1]), double(c[2])}, {double(c[0] + 1), double(c[1] + 1), double(c[2] + 1)});
      for (int f = 0; f < 6; f++) {
        int n[3] = {c[0], c[1], c[2]};
        n[f / 2] += f % 2 ? 1 : -1;
        if (!full[n[0]][n[1]][n[2]]) {
          l.quad(b.points[b.faces[f][0]], b.points[b.faces[f][1]], b.points[b.faces[f][2]], b.points[b.faces[f][3]]);
        }
      }
    }
    if (l.faces.empty()) {
      continue;
    }
    /* how many faces use each edge */
    std::map<std::pair<uint32_t, uint32_t>, int> uses;
    const auto sides = [&](const Face &f, auto &&fn) {
      bool all = true;
      for (size_t i = 0; i < f.size(); i++) {
        all = fn(std::minmax(f[i], f[(i + 1) % f.size()])) && all;
      }
      return all;
    };
    using E = std::pair<const uint32_t &, const uint32_t &>;
    for (const Face &f : l.faces) {
      sides(f, [&](E e) { return ++uses[e] > 0; });
    }
    std::set<size_t> gone;
    std::multiset<Corners> want;
    for (int i = 0; i < 12; i++) {
      const size_t f = rng() % l.faces.size();
      if (!gone.count(f) && sides(l.faces[f], [&](E e) { return uses[e] == 2; })) {
        sides(l.faces[f], [&](E e) { return --uses[e] > 0; });
        gone.insert(f);
        want.insert(of(l.faces[f]));
      }
    }
    const Lists left = l.without(gone);
    /* a face whose neighbours are all missing has no loop of its own: such a mesh isn't what this test is about */
    bool alone = false;
    for (const Face &f : left.faces) {
      alone = alone || sides(f, [&](E e) { return uses[e] == 1; });
    }
    if (alone) {
      continue;
    }
    const Shuffled m(left, uint32_t(t), t % 2);
    holes += uint32_t(gone.size());
    if (m.loop_corners() != want) {
      wrong++;
      fprintf(stderr, "  random %d: %zu loops for %zu holes\n", t, m.loops().size(), gone.size());
    }
  }
  printf("  %u holes in random solids\n", holes);
  UT_CHECK(holes > 1000 && wrong == 0);
}

} // namespace

int main()
{
  test_box();
  test_no_loops();
  test_sheet();
  test_strips();
  test_octahedron();
  test_rooms();
  test_open_row();
  test_wire();
  test_random();
  return ut_test_end();
}
