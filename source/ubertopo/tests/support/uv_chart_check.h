#pragma once

/* Helpers shared by the chart tests (test_uv_chart_set.cc,
 * test_uv_chart_islands.cc): grid meshes, a build wrapper, lookups and
 * check_chart_set, which checks every invariant of a ChartSet that doesn't
 * depend on the case. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string_view>

#include "litestl/util/vector.h"
#include "ubertopo/topo/tess_cache.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "uv_mesh.h"
#include "../ut_test.h"

namespace ubertopo::test::uvc {

namespace util = litestl::util;
using litestl::math::double3;
using litestl::math::float2;
using uv::ChartSet;
using uv::ChartView;

/* an nx by ny grid of unit quads in z = 0; position (x, y) has index
 * y * (nx + 1) + x and cell (i, j) is polygon j * nx + i, counter-clockwise
 * from above, unless @p skip says to leave it out */
struct Grid {
  uint32_t nx = 0, ny = 0;
  uint32_t v(uint32_t x, uint32_t y) const
  {
    return y * (nx + 1) + x;
  }
};

template <typename Skip> Grid grid(UvTestMesh &m, uint32_t nx, uint32_t ny, Skip &&skip)
{
  Grid g{nx, ny};
  for (uint32_t y = 0; y <= ny; y++) {
    for (uint32_t x = 0; x <= nx; x++) {
      m.vertex(double(x), double(y), 0.0);
    }
  }
  for (uint32_t j = 0; j < ny; j++) {
    for (uint32_t i = 0; i < nx; i++) {
      if (!skip(i, j)) {
        m.polygon({{g.v(i, j), g.v(i + 1, j), g.v(i + 1, j + 1), g.v(i, j + 1)}});
      }
    }
  }
  return g;
}
inline Grid grid(UvTestMesh &m, uint32_t nx, uint32_t ny)
{
  return grid(m, nx, ny, [](uint32_t, uint32_t) { return false; });
}

/* a layout named "main" with the given seams (pairs of position indices) */
inline UvTestLayout &seams(UvTestMesh &m, std::initializer_list<std::array<uint32_t, 2>> s)
{
  UvTestLayout &l = m.layout("main");
  for (const auto &p : s) {
    l.seams.append(p);
  }
  return l;
}

/* a built case: the complex, its rows and a current cache */
template <geom::CoordType C> struct Case {
  topo::Complex<C> k;
  UvBuildReport rep;
  topo::TessCache<C> tc;
  bool ok = false;

  explicit Case(const UvTestMesh &m, const geom::TileFrame &frame = {})
  {
    ok = build_complex(m, k, rep, frame);
    if (!ok) {
      fprintf(stderr, "build_complex failed: %d issues, builder ok %d\n", int(rep.issues.size()),
              int(rep.build.ok()));
      return;
    }
    tc.build(k);
  }
  uv::ChartBuildCode charts(ChartSet &cs, const uv::ChartOptions &opt = {}, std::span<const uint32_t> faces = {},
                            std::string_view layout = "main") const
  {
    return uv::build_chart_set(k, layout, opt, cs, faces, &tc);
  }
  uint32_t vert(uint32_t pos) const
  {
    return rep.vert_of[int(pos)];
  }
  uint32_t face(uint32_t poly) const
  {
    return rep.face_of[int(poly)];
  }
};

/* UV vertices of chart @p c whose source is vertex row @p v */
inline uint32_t uv_at(const ChartSet &cs, uint32_t c, uint32_t v)
{
  const ChartView ch = cs.chart(c);
  uint32_t n = 0;
  for (uint32_t u = ch.uv_begin; u < ch.uv_end; u++) {
    n += cs.uv_vert[int(u)] == v;
  }
  return n;
}

inline uint64_t ukey(uint32_t a, uint32_t b)
{
  return a < b ? (uint64_t(a) << 32) | b : (uint64_t(b) << 32) | a;
}
inline uint64_t dkey(uint32_t a, uint32_t b)
{
  return (uint64_t(a) << 32) | b;
}

inline bool near(double a, double b, double tol = 1e-9)
{
  return std::fabs(a - b) <= tol * (1.0 + std::fabs(a) + std::fabs(b));
}

/* Every case-independent invariant (§4.4a). Returns the number of failures
 * and prints the first few. */
template <geom::CoordType C>
uint32_t check_chart_set(const topo::Complex<C> &k, const topo::TessCache<C> &tc, const ChartSet &cs)
{
  uint32_t bad = 0;
  auto fail = [&](const char *what, uint32_t a = 0, uint32_t b = 0) {
    if (bad++ < 8) {
      fprintf(stderr, "check_chart_set: %s (%u, %u)\n", what, a, b);
    }
  };
  const uint32_t nch = cs.chart_count();
  if (cs.face_off.size() != nch + 1 || cs.uv_off.size() != nch + 1 || cs.loop_range_off.size() != nch + 1 ||
      cs.judge.chart_off.size() != nch + 1 || cs.op.chart_off.size() != nch + 1)
  {
    fail("per-chart offsets");
    return bad;
  }
  if (cs.face_off[int(nch)] != cs.faces.size() || cs.uv_off[int(nch)] != cs.uv_count() ||
      cs.face_corner_off[int(cs.faces.size())] != cs.corner_count() ||
      cs.judge.chart_off[int(nch)] != cs.judge.size() || cs.loop_range_off[int(nch)] != cs.loop_count() ||
      cs.uv_coedge_off[int(cs.uv_count())] != cs.corner_count())
  {
    fail("totals");
    return bad;
  }
  /* W3a: the operator set is T(f), but stored apart from the judge set */
  if (cs.op.verts.data() == cs.judge.verts.data() && cs.judge.size() != 0) {
    fail("operator and judge sets share storage");
  }
  for (uint32_t t = 0; t < cs.judge.size(); t++) {
    if (cs.op.verts[int(t)] != cs.judge.verts[int(t)] || cs.op.face[int(t)] != cs.judge.face[int(t)] ||
        memcmp(&cs.op.frame[int(t)], &cs.judge.frame[int(t)], sizeof(uv::TriFrame)) != 0)
    {
      fail("operator triangle differs from judge", t);
    }
  }
  util::Vector<uint64_t> keys, dkeys;
  for (uint32_t c = 0; c < nch; c++) {
    const ChartView ch = cs.chart(c);
    const uv::ChartInfo &info = cs.info[int(c)];
    if (ch.face_end <= ch.face_begin || ch.uv_end <= ch.uv_begin) {
      fail("empty chart", c);
      continue;
    }
    /* chart ids by smallest face row; faces in row order */
    if (c > 0 && cs.faces[int(ch.face_begin)] <= cs.faces[int(cs.face_off[int(c) - 1])]) {
      fail("chart order", c);
    }
    uint32_t judge_n = 0;
    for (uint32_t s = ch.face_begin; s < ch.face_end; s++) {
      const uint32_t f = cs.faces[int(s)];
      if (s > ch.face_begin && f <= cs.faces[int(s) - 1]) {
        fail("face order", c, s);
      }
      if (cs.chart_of_face[int(f)] != c || cs.slot_of_face[int(f)] != s) {
        fail("face row maps", f);
      }
      if (cs.face_sign[int(s)] != 1 && cs.face_sign[int(s)] != -1) {
        fail("sign", f);
      }
      if (tc.status(f) != topo::TessFaceStatus::Ok) {
        fail("face in scope isn't Ok", f);
      }
      /* triangles of face f: T(f), mapped, wound by the sign */
      const auto tris = tc.triangles(f);
      if (cs.face_tri_off[int(s) + 1] - cs.face_tri_off[int(s)] != tris.size()) {
        fail("face triangle count", f);
        continue;
      }
      for (uint32_t j = 0; j < uint32_t(tris.size()); j++) {
        const uint32_t t = cs.face_tri_off[int(s)] + j, base = cs.face_corner_off[int(s)];
        const uint32_t a = cs.corner_uv[int(base + tris[j][0])], b = cs.corner_uv[int(base + tris[j][1])],
                       d = cs.corner_uv[int(base + tris[j][2])];
        const std::array<uint32_t, 3> want = cs.face_sign[int(s)] > 0 ? std::array<uint32_t, 3>{a, b, d} :
                                                                         std::array<uint32_t, 3>{a, d, b};
        if (cs.judge.verts[int(t)] != want || cs.judge.face[int(t)] != f) {
          fail("triangle mapping", f, j);
        }
        judge_n++;
      }
    }
    if (judge_n != ch.judge_end - ch.judge_begin) {
      fail("chart triangle count", c);
    }
    /* corners: the UV vertex starts at the coedge's vertex, numbered in
     * order of first appearance */
    uint32_t seen = ch.uv_begin;
    for (uint32_t i = ch.corner_begin; i < ch.corner_end; i++) {
      const uint32_t u = cs.corner_uv[int(i)];
      if (u < ch.uv_begin || u > seen) {
        fail("first-appearance numbering", c, i);
      }
      if (u == seen) {
        seen++;
      }
      if (cs.uv_vert[int(u)] != k.start_vert(topo::CoedgeRef(cs.corner_coedge[int(i)])).i) {
        fail("UV vertex source", c, i);
      }
    }
    if (seen != ch.uv_end) {
      fail("UV vertices unused", c);
    }
    for (uint32_t u = ch.uv_begin; u < ch.uv_end; u++) {
      for (const uint32_t co : cs.coedges_of_uv(u)) {
        if (k.start_vert(topo::CoedgeRef(co)).i != cs.uv_vert[int(u)]) {
          fail("uv coedges", u, co);
        }
      }
      if (cs.coedges_of_uv(u).empty()) {
        fail("UV vertex with no coedge", u);
      }
    }
    /* triangles: in range; frames isometric; edges counted */
    keys.clear();
    dkeys.clear();
    double len = 0.0;
    for (uint32_t t = ch.judge_begin; t < ch.judge_end; t++) {
      const auto &v = cs.judge.verts[int(t)];
      for (int j = 0; j < 3; j++) {
        if (v[j] < ch.uv_begin || v[j] >= ch.uv_end) {
          fail("triangle vertex out of chart", c, t);
        }
        keys.append(ukey(v[j], v[(j + 1) % 3]));
        dkeys.append(dkey(v[j], v[(j + 1) % 3]));
      }
      const uv::TriFrame &fr = cs.judge.frame[int(t)];
      const double3 &p0 = cs.uv_pos[int(v[0])], &p1 = cs.uv_pos[int(v[1])], &p2 = cs.uv_pos[int(v[2])];
      auto d = [](const double3 &a, const double3 &b) {
        return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
      };
      if (!near(fr.x1, d(p0, p1)) || !near(std::sqrt(fr.x2 * fr.x2 + fr.y2 * fr.y2), d(p0, p2)) ||
          !near(std::sqrt((fr.x1 - fr.x2) * (fr.x1 - fr.x2) + fr.y2 * fr.y2), d(p1, p2)) || fr.y2 < 0.0)
      {
        fail("frame not isometric", c, t);
      }
    }
    keys.sort();
    uint32_t E = 0, boundary = 0;
    for (int i = 0; i < keys.size();) {
      int j = i + 1;
      while (j < keys.size() && keys[j] == keys[i]) {
        j++;
      }
      E++;
      boundary += j - i == 1;
      len += [&] {
        const double3 &a = cs.uv_pos[int(keys[i] >> 32)], &b = cs.uv_pos[int(uint32_t(keys[i]))];
        return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
      }();
      i = j;
    }
    /* an orientable chart's triangles agree: no directed edge twice */
    if (info.orientable) {
      dkeys.sort();
      for (int i = 1; i < dkeys.size(); i++) {
        if (dkeys[i] == dkeys[i - 1]) {
          fail("triangles of an orientable chart disagree", c);
          break;
        }
      }
    }
    const int32_t chi = int32_t(ch.uv_count()) - int32_t(E) + int32_t(judge_n);
    if (chi != info.chi || info.b != ch.loop_end - ch.loop_begin) {
      fail("chi or b", c);
    }
    if (E != 0) {
      const double mean = len / double(E);
      if (!(mean >= 0.75 * (1 - 1e-12) && mean < 1.5 * (1 + 1e-12))) {
        fail("mean edge length not normalised", c);
      }
    }
    /* loops: consecutive vertices are boundary edges, each used once */
    uint32_t loop_edges = 0;
    for (uint32_t l = ch.loop_begin; l < ch.loop_end; l++) {
      const auto lp = cs.loop(l);
      for (uint32_t i = 0; i < uint32_t(lp.size()); i++) {
        const uint32_t a = lp[i], b = lp[(i + 1) % lp.size()];
        const uint64_t key = ukey(a, b);
        int n = 0;
        for (const uint64_t x : keys) {
          n += x == key;
        }
        if (n != 1) {
          fail("loop edge is not a boundary edge", c, l);
        }
        /* on an orientable chart the loop runs with its triangle */
        if (info.orientable && info.irregular == 0) {
          bool with = false;
          for (const uint64_t x : dkeys) {
            with = with || x == dkey(a, b);
          }
          if (!with) {
            fail("loop runs against its triangles", c, l);
          }
        }
        loop_edges++;
      }
    }
    if (info.irregular == 0 && loop_edges != boundary) {
      fail("boundary edges not all in loops", c);
    }
    /* the class follows chi, b and the orientability */
    const int32_t twice = 2 - info.chi - int32_t(info.b);
    const uv::ChartClass want = !info.orientable    ? uv::ChartClass::NonOrientable :
                                twice > 0           ? uv::ChartClass::Handles :
                                info.b == 0         ? uv::ChartClass::Closed :
                                info.b == 1         ? uv::ChartClass::Disk :
                                                      uv::ChartClass::DiskWithHoles;
    if (info.cls != want || info.orientable != (info.conflicts == 0)) {
      fail("class", c);
    }
  }
  return bad;
}

template <geom::CoordType C> bool checked(const Case<C> &kc, const ChartSet &cs)
{
  return check_chart_set(kc.k, kc.tc, cs) == 0;
}

} // namespace ubertopo::test::uvc
