/* FaceGrid (plan P3b W5, C7): records, queries, segments (clipped to the
 * grid's bounds), large faces by triangles, wires along their segment, and
 * same_as detecting a stale grid. */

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
  return ut_test_end();
}
