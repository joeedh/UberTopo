/* ops/bands (plan 2026-12-27-mesh-bands, stage 2), where the cuts go: boxes, faces with holes, holes that a cut only
 * touches, random prisms in any direction, rooms that share walls, a sheet that was cut, closed and cut again, and edges
 * and faces that are off by a rounding step. No coredcc.
 * Usage: test_ops_bands [--long] (200 random prisms instead of 30) */

#include "ubertopo/ops/add_face.h"

#include "support/bands_fixture.h"

#include <cstdlib>
#include <set>

using namespace ubertopo;
using ident::PersistentId;
using namespace ops_test;
using topo::EditCode;
using topo::FaceRef;
using topo::Grp;
using topo::VertRef;

namespace {

struct Solid : Made {
  topo::Editor<double> ed;
  Solid(const ops::MeshArrays &a) : Made(a, "solid"), ed(k, &j)
  {
    UT_CHECK(ok);
  }
};

void test_box()
{
  Lists l;
  l.box({1, 2, 3}, {5, 5, 10});
  for (uint32_t seed = 0; seed < 4; seed++) {
    for (int axis = 0; axis < 3; axis++) {
      for (const double s : {1.0, -2.5}) {
        V3 along{0, 0, 0};
        along[axis] = s;
        Shuffled m(l, seed);
        ops::CutBandsResult r;
        UT_CHECK(cuts_well(m, m.ed, bands(along, 7), "box", &r));
        UT_CHECK(r.cuts == 6 && r.pieces.face_ids.size() == 28 && r.vert_ids.size() == 24);
        UT_CHECK(m.live(Grp::Faces) == 30 && m.live(Grp::Verts) == 32 && marked(m.k) == 0);
        const double lo = l.points[0][axis], hi = std::max(l.points[1][axis], l.points[6][axis]);
        UT_CHECK(r.reach[0] == (s > 0 ? lo : -hi) && r.reach[1] == (s > 0 ? hi : -lo));
      }
    }
  }
  /* a part of the length; its ends are cuts too, except where the box ends anyway */
  const auto count = [&](std::optional<double> from, std::optional<double> to, uint32_t n) {
    Shuffled m(l, 1);
    ops::BandCuts c = bands({0, 0, 1}, n);
    c.from = from, c.to = to;
    ops::CutBandsResult r;
    UT_CHECK(cuts_well(m, m.ed, c, "a part", &r));
    return r.cuts;
  };
  UT_CHECK(count(5, 7, 4) == 5 && count({}, 7, 4) == 4 && count(5, {}, 4) == 4 && count(3, 10, 4) == 3);
  UT_CHECK(count(5, 7, 1) == 2 && count(3.0001, 9.9999, 2) == 1 && count(2.9999, 10.0001, 2) == 1);
  /* places, in any order, and exactly where they were asked for */
  Shuffled m(l, 2);
  ops::CutBandsResult r;
  UT_CHECK(cuts_well(m, m.ed, places({0, 0, 1}, {9.1, 3.3, 4}), "places", &r) && r.cuts == 3);
  std::set<double> z;
  m.k.verts.for_each_live([&](uint32_t v) { z.insert(m.k.pos(VertRef(v))[2]); });
  UT_CHECK((z == std::set<double>{3, 3.3, 4, 9.1, 10}));
  /* some faces only: the cut stops at their edges, whose other faces get corners */
  Shuffled some(l, 3);
  UT_CHECK(cut(some.ed, {some.face_on(0, 1), some.face_on(1, 2)}, bands({0, 0, 1}, 3), r) == EditCode::Ok);
  UT_CHECK(r.pieces.face_ids.size() == 6 && some.valid(some.ed) && some.live(Grp::Faces) == 10);
}

/* the ways through one face with holes, along y; the top and the bottom are cut alike */
void test_table()
{
  struct Case {
    const char *name;
    std::vector<Outline> holes;
    std::vector<double> at;
    uint32_t tops; /* pieces of the top */
  };
  const Case cases[] = {
      {"beside the hole", {square(5, 5, 1)}, {2}, 2},
      {"through a hole", {square(5, 5, 1)}, {5}, 2},
      {"along a hole's side", {square(5, 5, 1)}, {4}, 2},
      {"along both sides", {square(5, 5, 1)}, {4, 6}, 4},
      {"through a row", {square(2, 5, 1), square(5, 5, 1), square(8, 5, 1)}, {5}, 2},
      {"along a row", {square(2, 5, 1), square(5, 5, 1), square(8, 5, 1)}, {4, 6}, 6},
      {"through two corners", {diamond(5, 5, 1)}, {5}, 2},
      {"touching from below", {diamond(5, 5, 1)}, {4}, 3},
      {"touching from above", {diamond(5, 5, 1)}, {6}, 3},
      {"touching twice", {diamond(5, 5, 1)}, {4, 6}, 4},
      {"touching a row", {diamond(2, 5, 1), diamond(5, 5, 1), diamond(8, 5, 1)}, {4}, 0},
      {"touching some, through some", {diamond(2, 5, 1), square(5, 4.5, 1), diamond(8, 5, 1)}, {4}, 0},
      {"touching holes above and below", {diamond(2, 6, 1), diamond(5, 4, 1), diamond(8, 6, 1)}, {5}, 0},
      {"touching between other cuts", {diamond(5, 5, 1)}, {3.99, 4, 4.01}, 0},
      {"a comb", {{{1, 2}, {9, 2}, {9, 8}, {7, 8}, {7, 4}, {5, 8}, {3, 4}, {3, 8}, {1, 8}}}, {4, 6, 8}, 0},
      {"a comb's tooth", {{{1, 2}, {9, 2}, {9, 8}, {7, 3}, {5, 6}, {3, 3}, {1, 8}}}, {3, 6}, 0},
  };
  for (const Case &c : cases) {
    std::set<uint32_t> tops;
    for (const double down : {1.0, -1.0}) {
      Solid m(tunnels(square(5, 5, 5), c.holes, 2));
      const PersistentId top = m.k.face_id(m.face_on(2, 2));
      std::vector<double> at = c.at;
      for (double &p : at) {
        p *= down;
      }
      ops::CutBandsResult r;
      UT_CHECK(cuts_well(m, m.ed, places({0, down, 0}, at), c.name, &r));
      UT_CHECK(r.cuts == c.at.size() && m.face_on(1, 0) && marked(m.k) == 0);
      const uint32_t n = uint32_t(std::count(r.pieces.source_ids.begin(), r.pieces.source_ids.end(), top));
      if (c.tops && n != c.tops) {
        fprintf(stderr, "  %s: %u pieces, not %u\n", c.name, n, c.tops);
        UT_CHECK(false);
      }
      tops.insert(n);
    }
  }
}

/* any outline and holes, in any direction; the places are often at a hole's corner */
void test_random(int count)
{
  std::mt19937 rng(17);
  uint32_t faces = 0;
  for (int it = 0; it < count; it++) {
    Outline outer;
    const int sides = 3 + int(rng() % 20);
    for (int i = 0; i < sides; i++) {
      const double r = between(rng, 6, 14), a = 2 * kPi * i / sides;
      outer.push_back({r * std::cos(a), r * std::sin(a)});
    }
    std::vector<Outline> holes;
    const auto inside = [&](double x, double y, double r) {
      bool in = std::hypot(x, y) < 6;
      for (size_t i = 0; i < outer.size(); i++) { /* on the left of every side, further from it than r */
        const auto &a = outer[i], &b = outer[(i + 1) % outer.size()];
        const double u = b.first - a.first, v = b.second - a.second;
        in = in && (u * (y - a.second) - v * (x - a.first)) / std::hypot(u, v) > 1.05 * r;
      }
      return in;
    };
    const int n = 1 + int(rng() % 5);
    for (int j = 0; j < n && sides > 4; j++) {
      for (int i = 0; i < n; i++) {
        const double w = 8.0 / n, x = -4 + w * (i + 0.5), y = -4 + w * (j + 0.5), r = w * between(rng, 0.1, 0.45);
        if (inside(x, y, r)) {
          Outline h = regular(3 + int(rng() % 5), r);
          const double turn = rng() % 2 ? between(rng, 0, 6) : kPi / 2;
          for (auto &[a, b] : h) {
            const double u = a, v = b;
            a = x + u * std::cos(turn) - v * std::sin(turn);
            b = y + u * std::sin(turn) + v * std::cos(turn);
          }
          if (it % 3 == 0) { /* one corner turned in */
            h.push_back({x + 0.3 * h[0].first - 0.3 * x, y + 0.3 * h[0].second - 0.3 * y});
            const auto last = h[h.size() - 2];
            const double c = (h.back().first - last.first) * (h[0].second - last.second) -
                             (h.back().second - last.second) * (h[0].first - last.first);
            if (!(c < -1e-9)) {
              h.pop_back();
            }
          }
          holes.push_back(h);
        }
      }
    }
    const Turn turn = it % 2 ? random_turn(rng, it % 4 == 1 ? 10 : 1000) : Turn();
    const V3 flat[] = {{0, 1, 0}, {1, 0, 0}, {1, 2, 0}, {between(rng, -1, 1), between(rng, -1, 1), 0},
                       {between(rng, -1, 1), between(rng, -1, 1), between(rng, 0.1, 1)}};
    Turn still = turn;
    still.shift = {0, 0, 0};
    const V3 along = still(flat[rng() % 5]);
    Solid m(tunnels(outer, holes, between(rng, 1, 4), turn));
    ops::BandCuts c = bands(along, 2 + rng() % 12);
    if (it % 4 < 2 && !holes.empty()) { /* through corners */
      const double len = std::sqrt(along[0] * along[0] + along[1] * along[1] + along[2] * along[2]);
      std::set<double> at;
      for (size_t i = 0; i < 6; i++) {
        const Outline &h = holes[rng() % holes.size()];
        const auto &[x, y] = h[rng() % h.size()];
        const V3 p = turn({x, y, 0});
        const double d = (p[0] * along[0] + p[1] * along[1] + p[2] * along[2]) / len;
        const auto near = at.lower_bound(d - 0.01);
        if (near == at.end() || *near > d + 0.01) {
          at.insert(d);
        }
      }
      c = places(along, {at.begin(), at.end()});
    }
    ops::CutBandsResult r;
    const std::string name = "random " + std::to_string(it);
    UT_CHECK(cuts_well(m, m.ed, c, name.c_str(), &r));
    faces += uint32_t(r.pieces.face_ids.size());
  }
  printf("  %d random prisms: %u pieces\n", count, faces);
}

/* 20 x 20 holes, which a hundred cuts go through or touch at one corner each */
void test_many_holes()
{
  std::vector<Outline> squares, diamonds;
  std::vector<double> touching;
  for (int j = 0; j < 20; j++) {
    for (int i = 0; i < 20; i++) {
      squares.push_back(square(i + 0.5, j + 0.5, 0.3));
      diamonds.push_back(diamond(i + 0.5, j + 0.5, 0.25));
    }
    touching.push_back(j + 0.25);
    touching.push_back(j + 0.75);
  }
  const auto once = [](const std::vector<Outline> &holes, const ops::BandCuts &c, uint32_t cuts) {
    Solid m(tunnels(square(10, 10, 10), holes, 1));
    const PersistentId h0 = content_hash(m.k);
    ops::CutBandsResult r;
    UT_CHECK(cut(m.ed, every_face(m.k), c, r) == EditCode::Ok && r.cuts == cuts && m.valid(m.ed));
    while (m.j.undo_count() && m.ed.undo() == EditCode::Ok) {
    }
    UT_CHECK(content_hash(m.k) == h0);
  };
  once(squares, bands({1, 0, 0}, 101), 100);
  once(diamonds, places({0, 1, 0}, touching), 40);
  once(diamonds, places({0, 1, 0}, {0.1, 19.9}), 2); /* 400 holes between two cuts */
}

/* boxes that share walls, floors and edges, so many faces meet at an edge */
void test_rooms()
{
  Lists l;
  std::set<Corners> seen;
  for (int i = 0; i < 8; i++) {
    const double x = i & 1, y = i >> 1 & 1, z = i >> 2 & 1;
    l.box({3 * x, 3 * y, 3 * z}, {3 * x + 3, 3 * y + 3, 3 * z + 3});
  }
  std::vector<Face> faces;
  for (const Face &f : l.faces) {
    if (seen.insert(Corners(f.begin(), f.end())).second) {
      faces.push_back(f);
    }
  }
  l.faces = faces;
  UT_CHECK(l.faces.size() == 36);
  std::mt19937 rng(3);
  for (uint32_t it = 0; it < 24; it++) {
    const Turn t = it < 4 ? Turn() : random_turn(rng, it % 2 ? 1000 : 1);
    Turn still = t;
    still.shift = {0, 0, 0};
    const V3 along = still(it % 3 == 0 ? V3{0, 0, 1} : it % 3 == 1 ? V3{1, 1, 1} : V3{1, 0.3, 0});
    Shuffled m(t(l), it);
    UT_CHECK(cuts_well(m, m.ed, bands(along, 2 + it % 7), "rooms"));
  }
}

/* An open box is cut and closed again: the new face takes the pieces of the edges, and cuts of the same edge at the
 * same place would have the same keys. */
void test_closed_again()
{
  Lists l;
  l.box({0, 0, 0}, {8, 4, 4});
  for (uint32_t seed = 1; seed < 4; seed++) {
    Shuffled m(l.without({5}), seed); /* no top */
    ops::CutBandsResult r;
    UT_CHECK(cut(m.ed, every_face(m.k), places({1, 0, 0}, {2, 6}), r) == EditCode::Ok && r.pieces.face_ids.size() == 9);
    const std::vector<std::vector<uint32_t>> loops = m.loops();
    UT_CHECK(loops.size() == 1 && loops[0].size() == 8);
    std::vector<VertRef> vs;
    for (const uint32_t v : loops[0]) {
      vs.push_back(VertRef(v));
    }
    const uint32_t size = 8;
    ops::AddFaceResult added;
    UT_CHECK(ops::add_face<double>(m.ed, {vs.data(), vs.size()}, {&size, 1}, "top", added) == EditCode::Ok);
    UT_CHECK(m.valid(m.ed));
    /* the same places: only the new face is cut, between the corners there are */
    UT_CHECK(cut(m.ed, every_face(m.k), places({1, 0, 0}, {2, 6}), r) == EditCode::Ok);
    UT_CHECK(r.pieces.face_ids.size() == 3 && r.vert_ids.size() == 0 && r.cuts == 2);
    UT_CHECK(r.pieces.source_ids[0] == added.face);
    /* others, twice */
    UT_CHECK(cuts_well(m, m.ed, bands({1, 0, 0}, 8), "eight bands"));
    UT_CHECK(cuts_well(m, m.ed, bands({1, 0, 0}, 12), "eight bands and twelve"));
    UT_CHECK(cuts_well(m, m.ed, bands({0, 1, 1}, 5), "and across"));
  }
}

/* Edges that lean by one rounding step. A new corner between their ends often has the same x as one of them. */
void test_leaning()
{
  for (const double x : {4 - 0x1p-51, 4.0, 4 + 0x1p-50}) {
    Lists l;
    l.quad({4, 0, 0}, {8, 0, 0}, {8, 4, 0}, {x, 4, 0});
    for (uint32_t seed = 0; seed < 4; seed++) {
      Shuffled m(l, seed);
      ops::CutBandsResult r;
      UT_CHECK(cuts_well(m, m.ed, places({0, 1, 0}, {1, 3}), "a leaning side", &r));
      UT_CHECK(r.cuts == 2 && r.pieces.face_ids.size() == 3 && r.vert_ids.size() == 4);
      UT_CHECK(cuts_well(m, m.ed, bands({1, 0, 0}, 4), "a leaning side, across"));
    }
  }
  /* A plate with a round hole: the first cuts go through corners of the hole that are not exactly above each other, and
   * make edges that lean. Then the plate is bent. */
  for (const int sides : {8, 12, 16, 32}) {
    for (const uint32_t across : {5u, 8u}) {
      Outline hole = regular(sides, 1.5);
      for (auto &[x, y] : hole) {
        x += 4, y += 4;
      }
      Solid m(tunnels({{0, 0}, {8, 0}, {8, 8}, {0, 8}}, {hole}, 1));
      UT_CHECK(cuts_well(m, m.ed, bands({1, 0, 0}, 4), "a round hole"));
      UT_CHECK(cuts_well(m, m.ed, bands({0, 1, 0}, across), "a round hole, the other way"));
      ops::TriangulateResult split;
      const auto bend = [](const V3 &p) {
        const double a = p[0] / 20, c = std::cos(a), s = std::sin(a);
        return V3{p[0], c * p[1] - s * p[2], s * p[1] + c * p[2]};
      };
      UT_CHECK(split_and_move(m, m.ed, bend, split) == EditCode::Ok);
      UT_CHECK(split.face_ids.size() > 0 && m.valid(m.ed) && marked(m.k) == 0);
    }
  }
}

/* A plate square to x. Its corners' x is off by a rounding step here and there. A diagonal between the two holes goes
 * through a corner, and has to be left out whatever the x of that corner is. */
void test_rough_face()
{
  ops::MeshArrays a = tunnels({{0, 0}, {8, 0}, {8, 8}, {0, 8}}, {square(5, 5, 1), diamond(4, 2, 1)}, 1);
  const std::string_view steps = "+---+000--0-"; /* of the corners on top */
  for (size_t i = 0; i < a.vertex_count(); i++) {
    double *p = &a.positions[int(3 * i)];
    const char s = steps[i / 2];
    const double top = s == '0' ? 4.0 : std::nextafter(4.0, s == '+' ? 5.0 : 0.0);
    const double y = p[0], z = p[1];
    p[0] = i % 2 ? top : 3, p[1] = y, p[2] = z;
  }
  Solid m(a);
  UT_CHECK(cuts_well(m, m.ed, places({0, 1, 0}, {5}), "a rough face"));
  UT_CHECK(cuts_well(m, m.ed, places({0, 0, 1}, {2, 5}), "a rough face, across"));
}

} // namespace

int main(int argc, char **argv)
{
  if (argc == 3 && std::string_view(argv[1]) == "--random") {
    test_random(atoi(argv[2]));
    return ut_test_end();
  }
  const bool heavy = argc > 1 && std::string_view(argv[1]) == "--long";
  test_box();
  test_table();
  test_random(heavy ? 200 : 30);
  test_many_holes();
  test_rooms();
  test_closed_again();
  test_leaning();
  test_rough_face();
  return ut_test_end();
}
