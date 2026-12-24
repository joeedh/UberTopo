/* FaceGrid (plan P3b W5, C7): records, queries, segments (clipped to the
 * grid's bounds), large faces by triangles, wires along their segment, and
 * same_as detecting a stale grid; levels of cells for large faces and long
 * wires (plan 2026-12-23-face-grid-levels). */

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <vector>

#include "support/edit_fixture.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_grid.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using test::Fixture;
using test::pt;

namespace {

/* one grid unit of pt<C>() in world (double) coordinates */
template <geom::CoordType C> double unit()
{
  return geom::CoordTraits<C>::to_double(pt<C>({1, 0, 0})[0]);
}

template <geom::CoordType C> void test_records_and_queries()
{
  const double u = unit<C>();
  Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {4, 4, 4}));
  FaceGrid g;
  g.build(fx.k);
  /* the smallest power of two >= the median face extent (4 units) */
  UT_CHECK(g.valid() && g.cell() >= 4 * u && g.cell() < 8 * u);
  uint32_t faces = 0;
  fx.k.faces.for_each_live([&](uint32_t f) {
    faces++;
    const FaceGrid::Rec *r = g.face_rec(f);
    UT_CHECK(r && r->cells.size() > 0 && r->tri_boxes.size() == 0);
  });
  UT_CHECK(faces == 6);
  /* a query around one corner meets the three faces there */
  const FaceGrid::Box b{{-0.5 * u, -0.5 * u, -0.5 * u}, {0.5 * u, 0.5 * u, 0.5 * u}};
  std::set<uint32_t> met;
  g.query(b, [&](const FaceGrid::Entry &x) {
    if (x.kind == FaceGrid::Kind::Face) {
      met.insert(x.elem);
    }
  });
  UT_CHECK(met.size() >= 3);
  /* same_as: a fresh build agrees */
  FaceGrid h;
  h.build_with_cell(fx.k, g.cell());
  UT_CHECK(g.same_as(h) && h.same_as(g));
  /* a different box with the same cell does not */
  {
    Fixture<C> other;
    UT_CHECK(other.box({0, 0, 0}, {4, 4, 6}));
    FaceGrid o;
    o.build_with_cell(other.k, g.cell());
    UT_CHECK(!g.same_as(o) && !o.same_as(g));
  }
  /* a wire moved without telling the grid makes it stale; updating the wire
   * brings it back in step */
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  VertRef a, c;
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({9, 9, 9}), ident::derive(ident::tag::TestOnly, 201u), &a), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({12, 9, 9}), ident::derive(ident::tag::TestOnly, 202u), &c), EditCode::Ok);
  EdgeRef w;
  EXPECT_EDIT(ed, ed.make_edge(a, c, ident::kNoId, &w), EditCode::Ok);
  g.update_wire(fx.k, w.i);
  h.build_with_cell(fx.k, g.cell());
  UT_CHECK(g.same_as(h));
  EXPECT_EDIT(ed, ed.set_position(c, pt<C>({30, 9, 9})), EditCode::Ok);
  FaceGrid moved;
  moved.build_with_cell(fx.k, g.cell());
  UT_CHECK(!g.same_as(moved) && !moved.same_as(g));
  g.update_wire(fx.k, w.i);
  UT_CHECK(g.same_as(moved));
}

template <geom::CoordType C> void test_large_faces_and_wires()
{
  const double u = unit<C>();
  /* an 8-unit box on a 1-unit grid: each face spans 81 cells, so it is
   * entered by its triangles */
  Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {8, 8, 8}));
  /* the triangles are the cache's, by index (plan 2026-12-02-uv-generation W1c) */
  TessCache<C> tc;
  tc.build(fx.k);
  FaceGrid g;
  g.build_with_cell(fx.k, tc, u);
  uint32_t large = 0;
  fx.k.faces.for_each_live([&](uint32_t f) {
    const FaceGrid::Rec *r = g.face_rec(f);
    UT_CHECK(r != nullptr);
    if (r && r->tri_boxes.size()) {
      large++;
      const TessFace<C> e = tc.face(f);
      UT_CHECK(e.tris.size() == 2 && r->tri_boxes.size() == 2);
      /* each triangle, with the box of its corners, is entered under its
       * index everywhere in that box */
      for (int t = 0; t < int(e.tris.size()) && t < r->tri_boxes.size(); t++) {
        FaceGrid::Box b{{INFINITY, INFINITY, INFINITY}, {-INFINITY, -INFINITY, -INFINITY}};
        for (const uint32_t c : e.tris[size_t(t)]) {
          const auto p = geom::to_double3<C>(e.pts[c]);
          std::set<uint32_t> at;
          g.query({{p[0], p[1], p[2]}, {p[0], p[1], p[2]}}, [&](const FaceGrid::Entry &x) {
            if (x.elem == f) {
              UT_CHECK(x.kind == FaceGrid::Kind::FaceTri && int(x.tri) < r->tri_boxes.size());
              at.insert(x.tri);
            }
          });
          UT_CHECK(at.count(uint32_t(t)));
          for (int i = 0; i < 3; i++) {
            b.lo[i] = std::min(b.lo[i], p[i]);
            b.hi[i] = std::max(b.hi[i], p[i]);
          }
        }
        for (int i = 0; i < 3; i++) {
          UT_CHECK(b.lo[i] == r->tri_boxes[t].lo[i] && b.hi[i] == r->tri_boxes[t].hi[i]);
        }
      }
    }
  });
  UT_CHECK(large == 6);
  /* a diagonal wire is entered along its segment, not its box */
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  VertRef a, b;
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({20, 20, 20}), ident::derive(ident::tag::TestOnly, 101u), &a), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({36, 36, 36}), ident::derive(ident::tag::TestOnly, 102u), &b), EditCode::Ok);
  EdgeRef e;
  EXPECT_EDIT(ed, ed.make_edge(a, b, ident::kNoId, &e), EditCode::Ok);
  g.update_wire(fx.k, e.i);
  const FaceGrid::Rec *w = g.wire_rec(e.i);
  UT_CHECK(w && w->cells.size() > 16 && w->cells.size() < 1000); /* its box would be ~19^3 cells */
  FaceGrid fresh;
  fresh.build_with_cell(fx.k, u);
  UT_CHECK(g.same_as(fresh));
  EXPECT_EDIT(ed, ed.kill_edge(e), EditCode::Ok);
  g.update_wire(fx.k, e.i);
  UT_CHECK(g.wire_rec(e.i) == nullptr);
}

/* does segment (p, q), given by integers, meet the box [lo, hi]? Exactly:
 * the parameters are compared as fractions */
bool meets(const int64_t p[3], const int64_t q[3], const int64_t lo[3], const int64_t hi[3])
{
  /* the interval [n0/d0, n1/d1], denominators positive */
  int64_t n0 = 0, d0 = 1, n1 = 1, d1 = 1;
  for (int i = 0; i < 3; i++) {
    const int64_t d = q[i] - p[i];
    if (d == 0) {
      if (p[i] < lo[i] || p[i] > hi[i]) {
        return false;
      }
      continue;
    }
    const int64_t s = d > 0 ? 1 : -1;
    const int64_t a = s * ((d > 0 ? lo[i] : hi[i]) - p[i]), b = s * ((d > 0 ? hi[i] : lo[i]) - p[i]);
    if (a * d0 > n0 * (s * d)) {
      n0 = a;
      d0 = s * d;
    }
    if (b * d1 < n1 * (s * d)) {
      n1 = b;
      d1 = s * d;
    }
  }
  return n0 * d1 <= n1 * d0;
}

/* segments through five boxes: every face whose box a segment meets is
 * reported, wherever the segment starts and ends, and the walk is as long as
 * the grid, not as the segment */
template <geom::CoordType C> void test_segments()
{
  const double u = unit<C>();
  Fixture<C> fx;
  test::GridBuilder<C> boxes;
  for (int64_t i = 0; i < 4; i++) {
    boxes.box({6 * i, 0, 0}, {6 * i + 4, 4, 4});
  }
  boxes.box({4, 12, 12}, {8, 16, 16});
  BuildReport br;
  UT_CHECK(boxes.b.build(fx.k, br));
  FaceGrid g;
  const double none[3] = {0, 0, 0}, one[3] = {1, 1, 1};
  UT_CHECK(g.query_segment(none, one, [](const FaceGrid::Entry &) { UT_CHECK(false); }) == 0);
  g.build(fx.k);
  const double cells = 22 * u / g.cell();
  struct Face {
    uint32_t f;
    int64_t lo[3], hi[3];
  };
  std::vector<Face> faces;
  fx.k.faces.for_each_live([&](uint32_t f) {
    Face x{f, {INT64_MAX, INT64_MAX, INT64_MAX}, {INT64_MIN, INT64_MIN, INT64_MIN}};
    fx.k.for_each_coedge(fx.k.first_loop(FaceRef(f)), [&](CoedgeRef c) {
      const auto p = geom::to_double3<C>(fx.k.pos(VertRef(fx.k.coedges.template get<".c.v">()[c.i])));
      for (int i = 0; i < 3; i++) {
        const int64_t v = std::llround(p[i] / u);
        x.lo[i] = std::min(x.lo[i], v);
        x.hi[i] = std::max(x.hi[i], v);
      }
    });
    faces.push_back(x);
  });
  UT_CHECK(faces.size() == 30);
  litestl::test::SplitMix64 r(17);
  const int n = 20000;
  int missed = 0, hits = 0, far_hits = 0, long_walks = 0;
  for (int t = 0; t < n; t++) {
    int64_t p[3], q[3];
    const int64_t reach[3] = {1, 1 << 10, 1 << 20};
    const int64_t rp = reach[r.below(3)], rq = reach[r.below(3)];
    for (int i = 0; i < 3; i++) {
      p[i] = int64_t(r.below(30)) - 3;
      q[i] = int64_t(r.below(30)) - 3;
      const int64_t d = q[i] - p[i]; /* along the line, as far as the reach */
      p[i] -= d * (rp - 1);
      q[i] += d * (rq - 1);
    }
    if (r.below(4) == 0) { /* parallel to an axis */
      const int i = int(r.below(3));
      q[(i + 1) % 3] = p[(i + 1) % 3] = int64_t(r.below(6)) - 1;
      q[(i + 2) % 3] = p[(i + 2) % 3] = int64_t(r.below(6)) - 1;
    }
    double pd[3], qd[3];
    for (int i = 0; i < 3; i++) {
      pd[i] = double(p[i]) * u;
      qd[i] = double(q[i]) * u;
    }
    std::set<uint32_t> met;
    const uint64_t pieces = g.query_segment(pd, qd, [&](const FaceGrid::Entry &x) { met.insert(x.elem); });
    long_walks += double(pieces) > cells + 2;
    for (const Face &x : faces) {
      if (meets(p, q, x.lo, x.hi)) {
        hits++;
        far_hits += rp > 1 || rq > 1;
        missed += !met.count(x.f);
      }
    }
  }
  UT_CHECK(missed == 0 && long_walks == 0);
  UT_CHECK(hits > n / 4 && far_hits > n / 8);
  /* exactly through a vertex or an edge. One end is so far away, and the other at such
   * a fraction, that q - p is rounded, on each axis differently and by more
   * than the padding of the entries. In two of the grids the faces at 4
   * and 12 are just inside one cell, by less than that. */
  FaceGrid below, above;
  below.build_with_cell(fx.k, 4 * u * (1 + std::ldexp(1.0, -16)));
  above.build_with_cell(fx.k, 4 * u * (1 - std::ldexp(1.0, -16)));
  const FaceGrid *grids[3] = {&g, &below, &above};
  int grazing = 0;
  missed = long_walks = 0;
  for (int t = 0; t < 3 * n; t++) {
    const Face &x = faces[r.below(faces.size())];
    const int64_t a = (int64_t(1) << 45) + int64_t(r.below(uint64_t(1) << 45));
    const double b = std::ldexp(double(1 + r.below(1 << 22)), -20);
    int64_t v[3];
    double pd[3], qd[3];
    for (int i = 0; i < 3; i++) {
      v[i] = r.below(2) ? x.lo[i] : x.hi[i];
      int64_t d = int64_t(r.below(15)) - 7;
      if (t % 2) { /* past an edge parallel to z */
        const int64_t edges[2][3] = {{4, 4, 2}, {4, 12, 14}};
        v[i] = edges[t % 3 == 2][i];
        d = i == 0 ? 1 + int64_t(r.below(7)) : i == 1 ? -1 - int64_t(r.below(7)) : d;
      }
      pd[i] = double(v[i] - d * a) * u;
      qd[i] = (double(v[i]) + double(d) * b) * u;
    }
    if (r.below(2)) {
      std::swap(pd, qd);
    }
    std::set<uint32_t> met;
    const FaceGrid &h = *grids[t % 3];
    const uint64_t pieces = h.query_segment(pd, qd, [&](const FaceGrid::Entry &y) { met.insert(y.elem); });
    long_walks += double(pieces) > cells + 2;
    for (const Face &y : faces) {
      bool at = true;
      for (int i = 0; i < 3; i++) {
        at = at && y.lo[i] <= v[i] && v[i] <= y.hi[i];
      }
      grazing += at;
      missed += at && !met.count(y.f);
    }
  }
  UT_CHECK(missed == 0 && long_walks == 0 && grazing >= 3 * n);
  /* a far segment beside the grid isn't walked at all */
  const double a[3] = {-1e6 * u, 40 * u, 2 * u}, b[3] = {1e6 * u, 40 * u, 2 * u};
  UT_CHECK(g.query_segment(a, b, [](const FaceGrid::Entry &) {}) == 0);
}

/* ---- levels ---- */

/* 400 small faces, two slopes of 1,000 times their side around them, and, if
 * asked, a small upright face through the lower slope */
template <geom::CoordType C> bool slopes(Complex<C> &k, bool crossing)
{
  const int64_t s = 10, L = 1000 * s, R = 100 * s;
  test::GridBuilder<C> g;
  g.face({{{0, 0, 0}, {L, 0, R}, {L, L, R}, {0, L, 0}}});
  g.face({{{0, 0, 5 * R}, {L, 0, 6 * R}, {L, L, 6 * R}, {0, L, 5 * R}}});
  for (int64_t i = 0; i < 400; i++) {
    const int64_t x = 2 * s * (i % 20), y = 2 * s * (i / 20), z = 3 * R;
    g.face({{{x, y, z}, {x + s, y, z}, {x + s, y + s, z}, {x, y + s, z}}});
  }
  if (crossing) {
    const int64_t m = L / 2, z = R / 2;
    g.face({{{m, m, z - s}, {m, m + s, z - s}, {m, m + s, z + s}, {m, m, z + s}}});
  }
  BuildReport br;
  return g.b.build(k, br);
}

/* A grid of one cell size needs about 2.8e8 cells for these slopes, 28 GB:
 * don't run this on one. */
template <geom::CoordType C> void test_slopes()
{
  for (const bool crossing : {false, true}) {
    Complex<C> k;
    UT_CHECK(slopes<C>(k, crossing));
    FaceGrid g;
    g.build(k);
    std::vector<uint32_t> large, small_;
    k.faces.for_each_live([&](uint32_t f) {
      const FaceGrid::Rec *r = g.face_rec(f);
      const int tris = r->tri_boxes.size();
      UT_CHECK(r->cells.size() > 0 && r->cells.size() <= int(FaceGrid::kLargeCells) * std::max(1, tris));
      (tris ? large : small_).push_back(f);
    });
    UT_CHECK(large.size() == 2 && small_.size() == size_t(400 + crossing));
    /* through the editor: an edit is refused if and only if the unfiltered
     * check finds a fault on the face edited */
    std::set<uint32_t> faulty;
    for (const ValidationIssue &x : validate(k, ValidateLevel::Global).issues) {
      UT_CHECK(x.code == ValidateCode::FaceIntersection);
      faulty.insert(x.index);
      faulty.insert(x.other_face);
    }
    UT_CHECK(faulty.size() == (crossing ? 2u : 0u));
    Journal<C> j;
    EditorOptions o{ValidateMode::Local};
    Editor<C> ed(k, &j, nullptr, o);
    std::vector<uint32_t> edited = {small_[0], small_[1], small_[399], small_.back(), large[0], large[1]};
    std::set<uint32_t> done;
    for (const uint32_t f : edited) {
      if (!done.insert(f).second) {
        continue;
      }
      VertRef v[4];
      int i = 0;
      k.for_each_coedge(k.first_loop(FaceRef(f)), [&](CoedgeRef x) { v[i++ & 3] = k.start_vert(x); });
      UT_CHECK(ed.split_face(FaceRef(f), v[0], v[2]) == (faulty.count(f) ? EditCode::Invalid : EditCode::Ok));
    }
  }
}

/* boxes of sides 1 to 4096, thin ones too, and wires, in the same rows
 * whatever the seed */
template <geom::CoordType C> bool mixed(Complex<C> &k, uint64_t seed, int64_t offset)
{
  litestl::test::SplitMix64 r(seed);
  Builder<C> b;
  const auto len = [&] { return int64_t(1) << r.below(13); };
  for (int64_t i = 0; i < 40; i++) {
    int64_t lo[3], hi[3];
    for (int a = 0; a < 3; a++) {
      lo[a] = offset + int64_t(r.below(6000)) * 2 - 6000;
      hi[a] = lo[a] + len();
    }
    uint32_t key[8]; /* IDs from the numbers alone, as they decide the rows */
    for (int c = 0; c < 8; c++) {
      key[c] = b.vertex(ident::derive(ident::tag::TestOnly, uint64_t(1000 + 8 * i + c)),
                        pt<C>({c & 1 ? hi[0] : lo[0], c & 2 ? hi[1] : lo[1], c & 4 ? hi[2] : lo[2]}));
    }
    const int quads[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (int q = 0; q < 6; q++) {
      b.face(ident::derive(ident::tag::TestOnly, uint64_t(5000 + 6 * i + q)),
               {{key[quads[q][0]], key[quads[q][1]], key[quads[q][2]], key[quads[q][3]]}});
    }
    if (i % 4 == 0) {
      uint32_t w[2];
      for (int e = 0; e < 2; e++) {
        w[e] = b.vertex(ident::derive(ident::tag::TestOnly, uint64_t(9000 + 2 * i + e)),
                          pt<C>({lo[0] + e * len(), lo[1] + e * len(), lo[2] + e * len()}));
      }
      b.wire(ident::derive(ident::tag::TestOnly, uint64_t(9500 + i)), w[0], w[1]);
    }
  }
  BuildReport br;
  return b.build(k, br);
}

double extent(const FaceGrid::Box &b)
{
  return std::max({b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]});
}

FaceGrid::Box grown(FaceGrid::Box b, double by)
{
  for (int i = 0; i < 3; i++) {
    b.lo[i] -= by;
    b.hi[i] += by;
  }
  return b;
}

/* queries over boxes of mixed sizes: every entry whose box meets the query's is
 * reported, and none further away than its own size or a cell; and a grid
 * updated row by row, its faces and wires changing level, equals a fresh one */
template <geom::CoordType C> void test_mixed_sizes(int64_t offset)
{
  const double u = unit<C>();
  Complex<C> k, other;
  UT_CHECK(mixed<C>(k, 3, offset) && mixed<C>(other, 4, offset));
  TessCache<C> tc, other_tc;
  tc.build(k);
  other_tc.build(other);
  for (const double cell : {0.0, 8 * u, 3.1 * u, 700.3 * u}) { /* 0: build()'s own */
    FaceGrid g;
    if (cell > 0) {
      g.build_with_cell(k, tc, cell);
    }
    else {
      g.build(k, tc);
    }
    struct Item {
      std::array<uint32_t, 3> key;
      FaceGrid::Box box;
    };
    std::vector<Item> items;
    std::set<std::array<uint32_t, 3>> levels_seen;
    k.faces.for_each_live([&](uint32_t f) {
      const FaceGrid::Rec *r = g.face_rec(f);
      for (int t = 0; t < r->tri_boxes.size(); t++) {
        items.push_back({{uint32_t(FaceGrid::Kind::FaceTri), f, uint32_t(t)}, r->tri_boxes[t]});
      }
      if (!r->tri_boxes.size()) {
        items.push_back({{uint32_t(FaceGrid::Kind::Face), f, NONE}, r->box});
      }
      for (const auto &c : r->cells) {
        levels_seen.insert({c.level, 0, 0});
      }
    });
    UT_CHECK(cell == 0 || cell > 100 * u || levels_seen.size() >= 4);
    litestl::test::SplitMix64 r(29);
    int missed = 0, far = 0, hits = 0;
    for (int t = 0; t < 1500; t++) {
      FaceGrid::Box b;
      double p[3], q[3];
      const double size = double(int64_t(1) << r.below(15)); /* to past the whole model */
      for (int i = 0; i < 3; i++) {
        b.lo[i] = (double(offset) + double(int64_t(r.below(16000)) - 7000)) * u;
        b.hi[i] = b.lo[i] + double(r.below(3)) * 0.5 * size * u;
        p[i] = b.lo[i];
        q[i] = b.hi[i];
      }
      std::set<std::array<uint32_t, 3>> met, along;
      g.query(b, [&](const FaceGrid::Entry &x) { met.insert({uint32_t(x.kind), x.elem, x.tri}); });
      g.query_segment(p, q, [&](const FaceGrid::Entry &x) { along.insert({uint32_t(x.kind), x.elem, x.tri}); });
      for (const Item &x : items) {
        const bool in = b.overlaps(x.box);
        hits += in;
        missed += in && !met.count(x.key);
        far += met.count(x.key) && !b.overlaps(grown(x.box, 1.001 * std::max(g.cell(), extent(x.box))));
        /* points of the segment, in place of an exact test */
        bool on = false;
        for (int n = 0; n <= 16 && !on; n++) {
          FaceGrid::Box at;
          for (int i = 0; i < 3; i++) {
            at.lo[i] = at.hi[i] = p[i] + (q[i] - p[i]) * (n / 16.0);
          }
          on = at.overlaps(x.box);
        }
        missed += on && !along.count(x.key);
      }
    }
    UT_CHECK(missed == 0 && far == 0 && hits > 1000);
    /* the same rows with the other complex's geometry */
    FaceGrid fresh;
    fresh.build_with_cell(other, other_tc, g.cell());
    UT_CHECK(!g.same_as(fresh));
    k.faces.for_each_live([&](uint32_t f) { g.update_face(other, other_tc, f); });
    int wires = 0;
    k.edges.for_each_live([&](uint32_t e) {
      if (g.wire_rec(e)) {
        wires++;
        g.update_wire(other, e);
      }
    });
    UT_CHECK(wires == 10 && g.same_as(fresh) && fresh.same_as(g));
  }
}

/* a long wire crosses a face at its far end; an edit beside its start isn't
 * refused for that, one of the face crossed is */
template <geom::CoordType C> void test_far_fault()
{
  Fixture<C> fx;
  test::GridBuilder<C> boxes;
  boxes.box({0, 0, 0}, {4, 4, 4});
  boxes.box({3900, 10, 10}, {3904, 14, 14});
  BuildReport br;
  RegionReport rr;
  UT_CHECK(boxes.b.build(fx.k, br) && build_regions(fx.k, rr));
  Editor<C> ed(fx.k, &fx.j);
  ed.options().validate = ValidateMode::None;
  VertRef a, b;
  EdgeRef w;
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({0, 12, 12}), ident::derive(ident::tag::TestOnly, 301u), &a), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_vertex(pt<C>({4000, 12, 12}), ident::derive(ident::tag::TestOnly, 302u), &b), EditCode::Ok);
  EXPECT_EDIT(ed, ed.make_edge(a, b, ident::kNoId, &w), EditCode::Ok);
  FaceGrid g;
  g.build(fx.k);
  /* the wire is reported around the near box, so the check has to leave it out */
  const double u = unit<C>();
  bool reported = false;
  g.query({{0, 0, 0}, {4 * u, 4 * u, 4 * u}}, [&](const FaceGrid::Entry &x) { reported = reported || x.kind == FaceGrid::Kind::Wire; });
  UT_CHECK(reported);
  ed.options().validate = ValidateMode::Local;
  uint32_t near_face = NONE, crossed = NONE;
  fx.k.faces.for_each_live([&](uint32_t f) {
    const FaceGrid::Box &x = g.face_rec(f)->box;
    if (x.hi[0] <= 4 * u) {
      near_face = f;
    }
    else if (x.lo[0] == x.hi[0]) {
      crossed = f;
    }
  });
  const auto split = [&](uint32_t f) {
    VertRef v[4];
    int i = 0;
    fx.k.for_each_coedge(fx.k.first_loop(FaceRef(f)), [&](CoedgeRef x) { v[i++ & 3] = fx.k.start_vert(x); });
    return ed.split_face(FaceRef(f), v[0], v[2]);
  };
  UT_CHECK(split(near_face) == EditCode::Ok);
  UT_CHECK(split(crossed) == EditCode::Invalid);
}

/* coordinates past what a cell of level 0 can be numbered with. At most 2^200,
 * about 1.6e60: past it the builder refuses a position (BadCoordinate) */
void test_far_coordinates()
{
  for (const double x : {-1e30, 1e30, 1e60}) {
    Builder<double> b;
    uint32_t v[4];
    const double ps[4][2] = {{0, 0}, {x, 0}, {x, 1}, {0, 1}};
    for (uint32_t i = 0; i < 4; i++) {
      v[i] = b.vertex(ident::derive(ident::tag::TestOnly, 400u + i), {ps[i][0], ps[i][1], 0});
    }
    b.face(ident::derive(ident::tag::TestOnly, 410u), {{v[0], v[1], v[2], v[3]}});
    Complex<double> k;
    BuildReport br;
    UT_CHECK(b.build(k, br));
    FaceGrid g;
    g.build_with_cell(k, 1.0);
    UT_CHECK(g.face_rec(0) && g.face_rec(0)->cells.size() > 0);
    int met = 0;
    g.query({{x / 2, 0, 0}, {x / 2, 1, 0}}, [&](const FaceGrid::Entry &) { met++; });
    UT_CHECK(met > 0);
    met = 0;
    const double p[3] = {x / 2, 0.5, -1}, q[3] = {x / 2, 0.5, 1}, far[3] = {2 * x, 0.5, 0}, near_[3] = {-x, 0.5, 0};
    g.query_segment(p, q, [&](const FaceGrid::Entry &) { met++; });
    UT_CHECK(met > 0);
    met = 0;
    g.query_segment(near_, far, [&](const FaceGrid::Entry &) { met++; });
    UT_CHECK(met > 0);
    /* a query that isn't finite ends */
    g.query({{-INFINITY, -INFINITY, -INFINITY}, {INFINITY, INFINITY, INFINITY}}, [&](const FaceGrid::Entry &) { met++; });
  }
  /* a wire: far off, and not finite, which is left out. The builder refuses the
   * second, but a loaded file can hold it, so it is written into the column */
  for (const double x : {1e30, double(INFINITY)}) {
    Builder<double> b;
    const uint32_t p = b.vertex(ident::derive(ident::tag::TestOnly, 420u), {0, 0, 0});
    const uint32_t q = b.vertex(ident::derive(ident::tag::TestOnly, 421u), {1e30, 0, 0});
    b.wire(ident::derive(ident::tag::TestOnly, 422u), p, q);
    Complex<double> k;
    BuildReport br;
    UT_CHECK(b.build(k, br));
    const uint32_t end = k.pos(VertRef(0))[0] == 0 ? 1 : 0;
    k.verts.get<"pos">().set(end, {x, 0, 0});
    FaceGrid g;
    g.build_with_cell(k, 1.0);
    UT_CHECK((g.wire_rec(0) != nullptr) == bool(std::isfinite(x)));
  }
}

} // namespace

int main()
{
  topo::register_column_types();
  test_records_and_queries<double>();
  test_records_and_queries<geom::Lattice>();
  test_large_faces_and_wires<double>();
  test_large_faces_and_wires<geom::Lattice>();
  test_segments<double>();
  test_segments<float>();
  test_segments<geom::Lattice>();
  test_slopes<double>();
  test_slopes<geom::Lattice>();
  test_mixed_sizes<double>(0);
  test_mixed_sizes<double>(-1000000);
  test_mixed_sizes<geom::Lattice>(0);
  test_far_fault<double>();
  test_far_fault<geom::Lattice>();
  test_far_coordinates();
  return ut_test_end();
}
