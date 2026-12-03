/* ChartSet from seams (plan 2026-12-02-uv-generation §4.4, §4.4a, W3a), one
 * test per step of §4.4a, for double, float and Lattice:
 *  - a disk: numbering, signs, positions centred and scaled, the world
 *    centre through a tile frame, the boundary loop;
 *  - seams that split a grid into charts;
 *  - slits (T9): a seam ending inside the chart, a one-edge seam with both
 *    ends inside, and a slit from the boundary;
 *  - bow-tie vertices (T4): two fans of one chart touching at a vertex, and
 *    two charts touching at one;
 *  - random fronts (T7): a grid with fronts flipped at random charts as if
 *    consistent;
 *  - operator and judge triangle sets over the same UV vertices, wound
 *    against T(f) on reversed faces;
 *  - chi, b and g for each class: disk, disk with holes (a ring of quads and
 *    a face with a hole), closed (a cube), handles (a torus, and one with a
 *    face missing), a torus cut open by seams, and a Moebius strip;
 *  - pins gathered per UV vertex.
 * Islands, excluded faces, the scope and thread counts are in
 * test_uv_chart_islands.cc. */

#include <cmath>
#include <numbers>

#include "support/splitmix64.h"
#include "support/uv_chart_check.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::test::uvc;
using litestl::test::SplitMix64;
using test::UvTestLayout;
using test::UvTestMesh;
using uv::ChartClass;
using uv::ChartInfo;

namespace {

template <geom::CoordType C> bool expect(const ChartInfo &info, ChartClass cls, int32_t chi, uint32_t b, int32_t g)
{
  const bool ok = info.cls == cls && info.chi == chi && info.b == b && info.g == g && info.irregular == 0;
  if (!ok) {
    fprintf(stderr, "chart: %s chi %d b %u g %d irregular %u; want %s chi %d b %u g %d\n",
            uv::chart_class_name(info.cls), info.chi, info.b, info.g, info.irregular, uv::chart_class_name(cls), chi,
            b, g);
  }
  return ok;
}

/* ---- a disk ---- */

template <geom::CoordType C> void test_disk()
{
  UvTestMesh m;
  const Grid g = grid(m, 3, 3);
  m.layout("main");
  geom::TileFrame frame;
  frame.origin = double3(1024.0, -2048.0, 512.0);
  Case<C> kc(m, frame);
  UT_CHECK(kc.ok);
  ChartSet cs;
  UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok);
  UT_CHECK(checked(kc, cs));
  UT_CHECK(cs.chart_count() == 1 && cs.faces.size() == 9 && cs.uv_count() == 16 && cs.corner_count() == 36);
  UT_CHECK(cs.judge.size() == 18 && cs.op.size() == 18);
  UT_CHECK(expect<C>(cs.info[0], ChartClass::Disk, 1, 1, 0));
  UT_CHECK(cs.info[0].orientable && cs.info[0].conflicts == 0);
  UT_CHECK(cs.excluded.size() == 0 && cs.forced_seams.size() == 0 && cs.uv_issues.size() == 0);
  for (int s = 0; s < 9; s++) {
    UT_CHECK(cs.face_sign[s] == 1);
  }
  /* the loop has the 12 grid boundary vertices */
  UT_CHECK(cs.loop_count() == 1 && cs.loop(0).size() == 12);
  /* the centre is the grid's middle in world coordinates, though the
   * complex stores positions relative to the frame's origin; unit and
   * diagonal edges have a mean in [0.75, 1.5), so no scaling */
  const ChartInfo &info = cs.info[0];
  UT_CHECK(info.centre[0] == 1.5 && info.centre[1] == 1.5 && info.centre[2] == 0.0);
  UT_CHECK(info.scale_log2 == 0);
  for (uint32_t u = 0; u < cs.uv_count(); u++) {
    const double3 &p = cs.uv_pos[int(u)];
    UT_CHECK(p[0] >= -1.5 && p[0] <= 1.5 && p[1] >= -1.5 && p[1] <= 1.5 && p[2] == 0.0);
  }
  /* each grid vertex is one UV vertex */
  for (uint32_t y = 0; y <= 3; y++) {
    for (uint32_t x = 0; x <= 3; x++) {
      UT_CHECK(uv_at(cs, 0, kc.vert(g.v(x, y))) == 1);
    }
  }
  /* a scaled copy: the scale is a power of two and positions match */
  UvTestMesh big;
  grid(big, 3, 3);
  for (int i = 0; i < big.positions.size(); i++) {
    big.positions[i] = double3(big.positions[i][0] * 64.0, big.positions[i][1] * 64.0, 0.0);
  }
  big.layout("main");
  Case<C> kb(big);
  ChartSet cb;
  UT_CHECK(kb.charts(cb) == uv::ChartBuildCode::Ok && checked(kb, cb));
  UT_CHECK(cb.info[0].scale_log2 == -6 && cb.uv_count() == cs.uv_count());
  for (uint32_t u = 0; u < cs.uv_count(); u++) {
    UT_CHECK(cb.uv_pos[int(u)][0] == cs.uv_pos[int(u)][0] && cb.uv_pos[int(u)][1] == cs.uv_pos[int(u)][1]);
  }
  /* no such layout */
  UT_CHECK(kc.charts(cs, {}, {}, "nope") == uv::ChartBuildCode::NoLayout && cs.chart_count() == 0);
}

/* ---- seams ---- */

template <geom::CoordType C> void test_seams()
{
  UvTestMesh m;
  const Grid g = grid(m, 4, 2);
  /* a seam down x = 2 splits the grid in two */
  seams(m, {{g.v(2, 0), g.v(2, 1)}, {g.v(2, 1), g.v(2, 2)}});
  Case<C> kc(m);
  UT_CHECK(kc.ok);
  ChartSet cs;
  UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
  UT_CHECK(cs.chart_count() == 2 && cs.uv_count() == 18);
  for (uint32_t c = 0; c < 2; c++) {
    UT_CHECK(expect<C>(cs.info[int(c)], ChartClass::Disk, 1, 1, 0));
    UT_CHECK(cs.chart(c).face_count() == 4 && cs.chart(c).uv_count() == 9);
  }
  /* the left half is one chart, the right half the other */
  const uint32_t left = cs.chart_of_face[int(kc.face(0))];
  UT_CHECK(cs.chart_of_face[int(kc.face(1))] == left && cs.chart_of_face[int(kc.face(5))] == left);
  UT_CHECK(cs.chart_of_face[int(kc.face(2))] == 1 - left && cs.chart_of_face[int(kc.face(7))] == 1 - left);
  /* the seam's vertices are in both charts once each */
  for (uint32_t y = 0; y <= 2; y++) {
    UT_CHECK(uv_at(cs, 0, kc.vert(g.v(2, y))) == 1 && uv_at(cs, 1, kc.vert(g.v(2, y))) == 1);
    UT_CHECK(uv_at(cs, left, kc.vert(g.v(0, y))) == 1 && uv_at(cs, 1 - left, kc.vert(g.v(0, y))) == 0);
  }
  /* a seam that closes no region changes nothing but the UV vertices */
  UvTestMesh m2;
  const Grid g2 = grid(m2, 4, 2);
  seams(m2, {{g2.v(2, 0), g2.v(2, 1)}});
  Case<C> k2(m2);
  ChartSet c2;
  UT_CHECK(k2.charts(c2) == uv::ChartBuildCode::Ok && checked(k2, c2));
  UT_CHECK(c2.chart_count() == 1 && c2.uv_count() == 16);
  UT_CHECK(uv_at(c2, 0, k2.vert(g2.v(2, 0))) == 2 && uv_at(c2, 0, k2.vert(g2.v(2, 1))) == 1);
  UT_CHECK(expect<C>(c2.info[0], ChartClass::Disk, 1, 1, 0));
}

/* ---- slits (T9) ---- */

template <geom::CoordType C> void test_slits()
{
  /* a seam from (1, 2) through (2, 2) to (3, 2), both ends inside: (2, 2)
   * gets two UV vertices, the ends one each, and the slit is a hole */
  {
    UvTestMesh m;
    const Grid g = grid(m, 4, 4);
    seams(m, {{g.v(1, 2), g.v(2, 2)}, {g.v(2, 2), g.v(3, 2)}});
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1 && cs.uv_count() == 26);
    UT_CHECK(uv_at(cs, 0, kc.vert(g.v(2, 2))) == 2);
    UT_CHECK(uv_at(cs, 0, kc.vert(g.v(1, 2))) == 1 && uv_at(cs, 0, kc.vert(g.v(3, 2))) == 1);
    UT_CHECK(expect<C>(cs.info[0], ChartClass::DiskWithHoles, 0, 2, 0));
    /* the slit's loop: four edges around it */
    const uv::ChartView ch = cs.chart(0);
    uint32_t sizes[2] = {uint32_t(cs.loop(ch.loop_begin).size()), uint32_t(cs.loop(ch.loop_begin + 1).size())};
    UT_CHECK((sizes[0] == 16 && sizes[1] == 4) || (sizes[0] == 4 && sizes[1] == 16));
  }
  /* a one-edge seam with both ends inside: its two sides map to one pair of
   * UV vertices, so it is no boundary (§4.4a step 6) */
  {
    UvTestMesh m;
    const Grid g = grid(m, 4, 4);
    seams(m, {{g.v(1, 2), g.v(2, 2)}});
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.uv_count() == 25);
    UT_CHECK(expect<C>(cs.info[0], ChartClass::Disk, 1, 1, 0));
  }
  /* a slit from the boundary: (0, 2) and (1, 2) split, the tip (2, 2) not */
  {
    UvTestMesh m;
    const Grid g = grid(m, 4, 4);
    seams(m, {{g.v(0, 2), g.v(1, 2)}, {g.v(1, 2), g.v(2, 2)}});
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.uv_count() == 27);
    UT_CHECK(uv_at(cs, 0, kc.vert(g.v(0, 2))) == 2 && uv_at(cs, 0, kc.vert(g.v(1, 2))) == 2 &&
             uv_at(cs, 0, kc.vert(g.v(2, 2))) == 1);
    UT_CHECK(expect<C>(cs.info[0], ChartClass::Disk, 1, 1, 0));
    UT_CHECK(cs.loop(0).size() == 16 + 4);
  }
}

/* ---- bow-tie vertices (T4) ---- */

template <geom::CoordType C> void test_bowtie()
{
  /* cells (1, 1) and (2, 2) missing: (2, 2) has two fans, joined through
   * the rest of the grid, so one chart with two UV vertices there */
  {
    UvTestMesh m;
    const Grid g = grid(m, 4, 4, [](uint32_t i, uint32_t j) { return (i == 1 && j == 1) || (i == 2 && j == 2); });
    m.layout("main");
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1 && cs.uv_count() == 26);
    UT_CHECK(uv_at(cs, 0, kc.vert(g.v(2, 2))) == 2);
    /* the two holes are one loop through both UV vertices at (2, 2) */
    UT_CHECK(expect<C>(cs.info[0], ChartClass::DiskWithHoles, 0, 2, 0));
  }
  /* two triangles touching at one vertex: two charts */
  {
    UvTestMesh m;
    const uint32_t o = m.vertex(0, 0, 0), a = m.vertex(1, 0, 0), b = m.vertex(0, 1, 0);
    const uint32_t c = m.vertex(-1, 0, 0), d = m.vertex(0, -1, 0);
    m.polygon({{o, a, b}});
    m.polygon({{o, c, d}});
    m.layout("main");
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 2 && cs.uv_count() == 6);
    UT_CHECK(uv_at(cs, 0, kc.vert(o)) == 1 && uv_at(cs, 1, kc.vert(o)) == 1);
    UT_CHECK(expect<C>(cs.info[0], ChartClass::Disk, 1, 1, 0) && expect<C>(cs.info[1], ChartClass::Disk, 1, 1, 0));
  }
}

/* ---- random fronts (T7) ---- */

template <geom::CoordType C> void test_fronts()
{
  for (uint64_t seed = 1; seed <= 4; seed++) {
    SplitMix64 rng(seed);
    UvTestMesh m;
    const uint32_t n = 5;
    Grid g{n, n};
    for (uint32_t y = 0; y <= n; y++) {
      for (uint32_t x = 0; x <= n; x++) {
        m.vertex(double(x), double(y), 0.0);
      }
    }
    util::Vector<int8_t> dir;
    for (uint32_t j = 0; j < n; j++) {
      for (uint32_t i = 0; i < n; i++) {
        if (rng.coin()) {
          m.polygon({{g.v(i, j), g.v(i, j + 1), g.v(i + 1, j + 1), g.v(i + 1, j)}});
          dir.append(-1);
        }
        else {
          m.polygon({{g.v(i, j), g.v(i + 1, j), g.v(i + 1, j + 1), g.v(i, j + 1)}});
          dir.append(1);
        }
      }
    }
    m.layout("main");
    Case<C> kc(m);
    UT_CHECK(kc.ok);
    if (!kc.ok) {
      continue;
    }
    ChartSet cs;
    UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1 && cs.uv_count() == 36);
    UT_CHECK(expect<C>(cs.info[0], ChartClass::Disk, 1, 1, 0));
    UT_CHECK(cs.info[0].orientable && cs.info[0].conflicts == 0);
    /* sign times front direction is the same on every face, and the face
     * with the smallest persistent ID keeps its front */
    int8_t prod = 0;
    uint32_t anchor = topo::NONE;
    for (uint32_t p = 0; p < n * n; p++) {
      const uint32_t f = kc.face(p);
      const int8_t s = cs.face_sign[int(cs.slot_of_face[int(f)])];
      const int8_t x = int8_t(s * dir[int(p)]);
      UT_CHECK(prod == 0 || x == prod);
      prod = x;
      if (anchor == topo::NONE || kc.k.face_id(topo::FaceRef(f)) < kc.k.face_id(topo::FaceRef(anchor))) {
        anchor = f;
      }
    }
    UT_CHECK(cs.face_sign[int(cs.slot_of_face[int(anchor)])] == 1);
  }
}

/* ---- operator and judge triangles ---- */

template <geom::CoordType C> void test_tri_sets()
{
  /* a quad, a reversed quad beside it, and a triangle wound like the second */
  UvTestMesh m;
  const Grid g = grid(m, 2, 1, [](uint32_t i, uint32_t) { return i == 1; });
  m.polygon({{g.v(1, 0), g.v(1, 1), g.v(2, 1), g.v(2, 0)}});
  const uint32_t t = m.vertex(3, 0.5, 0);
  m.polygon({{g.v(2, 0), g.v(2, 1), t}});
  m.layout("main");
  Case<C> kc(m);
  ChartSet cs;
  UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
  UT_CHECK(cs.chart_count() == 1 && cs.judge.size() == 5 && cs.op.size() == 5);
  /* distinct storage, the same UV vertices */
  UT_CHECK(cs.op.verts.data() != cs.judge.verts.data() && cs.op.frame.data() != cs.judge.frame.data());
  /* one face is reversed relative to the others: its triangles are wound
   * against T(f) (check_chart_set compares every triangle with T(f)) */
  const int8_t s0 = cs.face_sign[int(cs.slot_of_face[int(kc.face(0))])];
  const int8_t s1 = cs.face_sign[int(cs.slot_of_face[int(kc.face(1))])];
  const int8_t s2 = cs.face_sign[int(cs.slot_of_face[int(kc.face(2))])];
  UT_CHECK(s0 == -s1 && s1 == s2);
  /* the shared edge's UV vertices are shared by both sets' triangles */
  const uint32_t a = kc.vert(g.v(1, 0)), b = kc.vert(g.v(1, 1));
  UT_CHECK(uv_at(cs, 0, a) == 1 && uv_at(cs, 0, b) == 1);
}

/* ---- chi, b and g of each class ---- */

/* a torus of nu by nv quads; seams on the loop u = 0 and/or v = 0; @p skip
 * leaves out one face */
UvTestMesh torus(uint32_t nu, uint32_t nv, bool seam_u, bool seam_v, bool skip)
{
  UvTestMesh m;
  const double R = 4.0, r = 1.0, pi2 = 2.0 * std::numbers::pi;
  for (uint32_t j = 0; j < nv; j++) {
    for (uint32_t i = 0; i < nu; i++) {
      const double u = pi2 * i / nu, v = pi2 * j / nv;
      m.vertex((R + r * std::cos(v)) * std::cos(u), (R + r * std::cos(v)) * std::sin(u), r * std::sin(v));
    }
  }
  auto id = [&](uint32_t i, uint32_t j) { return (j % nv) * nu + (i % nu); };
  for (uint32_t j = 0; j < nv; j++) {
    for (uint32_t i = 0; i < nu; i++) {
      if (skip && i == 1 && j == 1) {
        continue;
      }
      m.polygon({{id(i, j), id(i + 1, j), id(i + 1, j + 1), id(i, j + 1)}});
    }
  }
  UvTestLayout &l = m.layout("main");
  for (uint32_t j = 0; seam_u && j < nv; j++) {
    l.seams.append({id(0, j), id(0, j + 1)});
  }
  for (uint32_t i = 0; seam_v && i < nu; i++) {
    l.seams.append({id(i, 0), id(i + 1, 0)});
  }
  return m;
}

template <geom::CoordType C> void test_classes()
{
  auto one = [](const UvTestMesh &m, ChartClass cls, int32_t chi, uint32_t b, int32_t g) {
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1);
    if (cs.chart_count() == 1) {
      UT_CHECK(expect<C>(cs.info[0], cls, chi, b, g));
    }
  };
  /* disk with a hole: a ring of eight quads, and one face with a hole */
  {
    UvTestMesh m;
    grid(m, 3, 3, [](uint32_t i, uint32_t j) { return i == 1 && j == 1; });
    m.layout("main");
    one(m, ChartClass::DiskWithHoles, 0, 2, 0);
  }
  {
    UvTestMesh m;
    const uint32_t a = m.vertex(0, 0, 0), b = m.vertex(4, 0, 0), c = m.vertex(4, 4, 0), d = m.vertex(0, 4, 0);
    const uint32_t e = m.vertex(1, 1, 0), f = m.vertex(1, 3, 0), g = m.vertex(3, 3, 0), h = m.vertex(3, 1, 0);
    m.polygon({{a, b, c, d}, {e, f, g, h}});
    m.layout("main");
    one(m, ChartClass::DiskWithHoles, 0, 2, 0);
  }
  /* closed: a cube */
  {
    UvTestMesh m;
    for (uint32_t i = 0; i < 8; i++) {
      m.vertex(double(i & 1), double((i >> 1) & 1), double(i >> 2));
    }
    m.polygon({{0, 2, 3, 1}});
    m.polygon({{4, 5, 7, 6}});
    m.polygon({{0, 1, 5, 4}});
    m.polygon({{2, 6, 7, 3}});
    m.polygon({{0, 4, 6, 2}});
    m.polygon({{1, 3, 7, 5}});
    m.layout("main");
    one(m, ChartClass::Closed, 2, 0, 0);
  }
  /* handles: a torus; with a face missing; cut open by seams (T2) */
  one(torus(8, 6, false, false, false), ChartClass::Handles, 0, 0, 1);
  one(torus(8, 6, false, false, true), ChartClass::Handles, -1, 1, 1);
  one(torus(8, 6, true, false, false), ChartClass::DiskWithHoles, 0, 2, 0);
  one(torus(8, 6, true, true, false), ChartClass::Disk, 1, 1, 0);
  /* non-orientable: a Moebius strip of triangles, one crosscap */
  {
    UvTestMesh m;
    const uint32_t n = 9;
    const double R = 3.0, w = 0.5, pi2 = 2.0 * std::numbers::pi;
    for (uint32_t i = 0; i < n; i++) {
      const double t = pi2 * i / n, h = t / 2;
      const double3 c(R * std::cos(t), R * std::sin(t), 0.0);
      const double3 d(std::cos(h) * std::cos(t), std::cos(h) * std::sin(t), std::sin(h));
      m.vertex(c[0] + w * d[0], c[1] + w * d[1], c[2] + w * d[2]);
      m.vertex(c[0] - w * d[0], c[1] - w * d[1], c[2] - w * d[2]);
    }
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t a = 2 * i, b = 2 * i + 1;
      /* the half twist: the last rung meets the first upside down */
      const uint32_t c = i + 1 < n ? 2 * (i + 1) : 1, d = i + 1 < n ? 2 * (i + 1) + 1 : 0;
      m.polygon({{a, b, d}});
      m.polygon({{a, d, c}});
    }
    m.layout("main");
    Case<C> kc(m);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
    UT_CHECK(cs.chart_count() == 1);
    if (cs.chart_count() == 1) {
      UT_CHECK(expect<C>(cs.info[0], ChartClass::NonOrientable, 0, 1, 1));
      UT_CHECK(!cs.info[0].orientable && cs.info[0].conflicts > 0);
    }
  }
}

/* ---- pins ---- */

template <geom::CoordType C> void test_pins()
{
  /* three quads, the third split off by a seam. Pins in chart 0: (0, 0) and
   * (1, 0) once each (hard); (1, 1) on both its faces with different
   * targets (soft, at their mean); (0, 1) with an unset target (ignored) */
  UvTestMesh m;
  const Grid g = grid(m, 3, 1);
  UvTestLayout &l = seams(m, {{g.v(2, 0), g.v(2, 1)}});
  l.pin.resize(m.corner_count());
  for (uint32_t c = 0; c < m.corner_count(); c++) {
    const double3 &p = m.positions[int(m.corner_vert[int(c)])];
    l.uv[int(c)] = float2(float(p[0]), float(p[1]));
  }
  /* corners: polygon p, corner i: (p, 0, i); quad corners run (i, 0),
   * (i + 1, 0), (i + 1, 1), (i, 1) */
  l.pin[int(m.corner(0, 0, 0))] = 1;                                   /* (0, 0) */
  l.pin[int(m.corner(0, 0, 2))] = 1;                                   /* (1, 1) on face 0 */
  l.pin[int(m.corner(1, 0, 3))] = 1;                                   /* (1, 1) on face 1 */
  l.uv[int(m.corner(1, 0, 3))] = float2(5.0f, 5.0f);                   /* ... at another target */
  l.pin[int(m.corner(1, 0, 0))] = 1;                                   /* (1, 0) on face 1 */
  l.pin[int(m.corner(0, 0, 3))] = 1;                                   /* (0, 1) on face 0 */
  l.uv[int(m.corner(0, 0, 3))] = uv::unset_uv();                       /* ... unset: ignored */
  Case<C> kc(m);
  ChartSet cs;
  UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok && checked(kc, cs));
  UT_CHECK(cs.chart_count() == 2);
  const ChartInfo &i0 = cs.info[0];
  UT_CHECK(i0.pins_hard == 2 && i0.pins_soft == 1 && i0.pins_ignored == 1);
  UT_CHECK(cs.info[1].pins_hard == 0 && cs.info[1].pins_soft == 0);
  const uv::ChartView ch = cs.chart(0);
  for (uint32_t u = ch.uv_begin; u < ch.uv_end; u++) {
    const uint32_t v = cs.uv_vert[int(u)];
    if (v == kc.vert(g.v(1, 1))) {
      UT_CHECK(cs.uv_pin[int(u)] == uv::PinTarget::Kind::Soft);
      UT_CHECK(cs.uv_pin_target[int(u)][0] == 3.0 && cs.uv_pin_target[int(u)][1] == 3.0);
    }
    else if (v == kc.vert(g.v(0, 0))) {
      UT_CHECK(cs.uv_pin[int(u)] == uv::PinTarget::Kind::Hard && cs.uv_pin_target[int(u)][0] == 0.0);
    }
    else if (v == kc.vert(g.v(1, 0))) {
      UT_CHECK(cs.uv_pin[int(u)] == uv::PinTarget::Kind::Hard && cs.uv_pin_target[int(u)][0] == 1.0);
    }
    else {
      UT_CHECK(cs.uv_pin[int(u)] == uv::PinTarget::Kind::None);
    }
  }
}

template <geom::CoordType C> void run()
{
  test_disk<C>();
  test_seams<C>();
  test_slits<C>();
  test_bowtie<C>();
  test_fronts<C>();
  test_tri_sets<C>();
  test_classes<C>();
  test_pins<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  return ut_test_end();
}
