/* Pins and anchors (uv/param/pins.h, plan 2026-12-03-uv-phase3 W10b):
 *  - compare_sq_dist is exact where double rounding ties;
 *  - fit_similarity tells a rotation from a reflection;
 *  - find_anchors agrees with a brute-force search (exact compare, ties by
 *    persistent ID then UV vertex) on charts with many exact ties, and
 *    picks the same persistent IDs after an axis permutation, a translation
 *    and a power-of-two scale;
 *  - the pin plan and LSCM's result on S5 and P1 to P8, in double, float and
 *    Lattice: the mode, the kept, dropped and soft pins, the reflection
 *    test, hard and translated pins met bit for bit in the stored float2,
 *    mirrored only on P4, and every chart accepted;
 *  - the principal-axes option turns a rotated strip's long side onto u;
 *  - count_flips counts a UV triangle of zero area as flipped, in either
 *    orientation (W19, mutant M02). */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>

#include "gen/uv_cases/registry.h"
#include "support/uv_chart_check.h"
#include "support/uv_expect_eval.h"
#include "support/uv_probe.h"
#include "ubertopo/topo/schema.h"
#include "ubertopo/uv/layout.h"
#include "ubertopo/uv/param/accept.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/lscm.h"
#include "ubertopo/uv/param/pins.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double2;
using litestl::math::double3;
using litestl::math::float2;
using test::uvcases::CaseRun;
using test::uvcases::Coord;
using uv::ChartSet;
using uv::PinMode;
using uv::PinPlan;
namespace uvcases = test::uvcases;
namespace expect = test::uvcases::expect;
namespace ue = test::uvexpect;
namespace util = litestl::util;

namespace {

CaseRun run_of(const char *id, uint32_t point)
{
  CaseRun r;
  r.def = uvcases::find_case(id);
  r.point = point;
  return r;
}

/* ---- compare_sq_dist and fit_similarity ---- */

void test_compare_exact()
{
  const double3 o(0, 0, 0);
  const double tiny = std::ldexp(1.0, -27);
  /* |(1, 2^-27, 0)|^2 = 1 + 2^-54 rounds to 1 in double */
  UT_CHECK(1.0 + tiny * tiny == 1.0);
  UT_CHECK(uv::compare_sq_dist(o, double3(1, tiny, 0), o, double3(1, 0, 0)) == 1);
  UT_CHECK(uv::compare_sq_dist(o, double3(1, 0, 0), o, double3(1, tiny, 0)) == -1);
  UT_CHECK(uv::compare_sq_dist(o, double3(3, 4, 0), o, double3(0, 0, 5)) == 0);
  UT_CHECK(uv::compare_sq_dist(double3(1, 2, 3), double3(4, 6, 3), double3(-2, 0, 0), double3(-2, -3, 4)) == 0);
}

void test_fit_similarity()
{
  const double2 z[] = {double2(0, 0), double2(1, 0), double2(0, 1), double2(0.25, 0.5)};
  double2 rot[4], ref[4];
  const double c = 0.6, s = 0.8, k = 1.5;
  for (int i = 0; i < 4; i++) {
    rot[i] = double2(k * (c * z[i][0] - s * z[i][1]) + 2.0, k * (s * z[i][0] + c * z[i][1]) - 1.0);
    ref[i] = double2(k * (c * z[i][0] + s * z[i][1]) + 2.0, k * (s * z[i][0] - c * z[i][1]) - 1.0);
  }
  const uv::SimilarityFit a = uv::fit_similarity(z, rot);
  UT_CHECK(!a.reflect_better && a.keep < 1e-12 && a.reflect > 0.1);
  const uv::SimilarityFit b = uv::fit_similarity(z, ref);
  UT_CHECK(b.reflect_better && b.reflect < 1e-12 && b.keep > 0.1);
  /* collinear: either fits exactly, so no reflection is demanded */
  const double2 line[] = {double2(0, 0), double2(1, 0), double2(2, 0)};
  const double2 line2[] = {double2(0, 1), double2(0, 2), double2(0, 3)};
  UT_CHECK(!uv::fit_similarity(line, line2).reflect_better);
}

/* ---- anchors ---- */

struct PairKey {
  ident::PersistentId lo, hi;
  uint32_t ulo, uhi;
};

PairKey key_of(const ChartSet &cs, uint32_t a, uint32_t b)
{
  const ident::PersistentId &ia = cs.uv_id[int(a)], &ib = cs.uv_id[int(b)];
  PairKey k;
  k.lo = ia < ib ? ia : ib;
  k.hi = ia < ib ? ib : ia;
  k.ulo = a < b ? a : b;
  k.uhi = a < b ? b : a;
  return k;
}

bool key_less(const PairKey &x, const PairKey &y)
{
  if (x.lo != y.lo) {
    return x.lo < y.lo;
  }
  if (x.hi != y.hi) {
    return x.hi < y.hi;
  }
  return x.ulo != y.ulo ? x.ulo < y.ulo : x.uhi < y.uhi;
}

/* the anchors by brute force over the chart's boundary UV vertices */
bool brute_anchors(const ChartSet &cs, uint32_t c, uint32_t &a, uint32_t &b)
{
  const uv::ChartView v = cs.chart(c);
  util::Vector<uint32_t> bnd;
  for (uint32_t l = v.loop_begin; l < v.loop_end; l++) {
    for (const uint32_t u : cs.loop(l)) {
      bool seen = false;
      for (const uint32_t w : bnd) {
        seen |= w == u;
      }
      if (!seen) {
        bnd.append(u);
      }
    }
  }
  bool have = false;
  for (int i = 0; i < bnd.size(); i++) {
    for (int j = i + 1; j < bnd.size(); j++) {
      const uint32_t p = bnd[i], q = bnd[j];
      if (!have) {
        a = p;
        b = q;
        have = true;
        continue;
      }
      const int cmp = uv::compare_sq_dist(cs.uv_pos[int(p)], cs.uv_pos[int(q)], cs.uv_pos[int(a)], cs.uv_pos[int(b)]);
      if (cmp > 0 || (cmp == 0 && key_less(key_of(cs, p, q), key_of(cs, a, b)))) {
        a = p;
        b = q;
      }
    }
  }
  if (have && cs.uv_id[int(b)] < cs.uv_id[int(a)]) {
    std::swap(a, b);
  }
  return have && uv::compare_sq_dist(cs.uv_pos[int(a)], cs.uv_pos[int(b)], cs.uv_pos[int(a)], cs.uv_pos[int(a)]) > 0;
}

/* find_anchors against brute force on every chart of a few tie-heavy cases */
void test_anchors_brute()
{
  const struct {
    const char *id;
    uint32_t point;
  } cases[] = {{"G1", 0}, {"F5", 3}, {"D1", 1}, {"N3", 0}, {"C1", 0}, {"T4", 1}, {"G5", 0}, {"F6", 1}};
  uint32_t charts = 0;
  for (const auto &cc : cases) {
    uvcases::CaseOut o;
    const CaseRun r = run_of(cc.id, cc.point);
    UT_CHECK(r.def && uvcases::generate(r, o));
    if (!r.def) {
      continue;
    }
    test::uvc::Case<double> kc(o.mesh);
    ChartSet cs;
    UT_CHECK(kc.ok && kc.charts(cs) == uv::ChartBuildCode::Ok);
    for (uint32_t c = 0; c < cs.chart_count(); c++) {
      const uv::ChartClass k = cs.info[int(c)].cls;
      if (k != uv::ChartClass::Disk && k != uv::ChartClass::DiskWithHoles) {
        continue;
      }
      uint32_t a = 0, b = 0, ba = 0, bb = 0;
      const bool f = uv::find_anchors(cs, c, a, b);
      const bool g = brute_anchors(cs, c, ba, bb);
      UT_CHECK(f == g);
      if (f != g || a != ba || b != bb) {
        printf("anchors differ on %s p%u chart %u: (%u, %u) vs brute (%u, %u)\n", cc.id, cc.point, c, a, b, ba, bb);
        UT_CHECK(a == ba && b == bb);
      }
      charts++;
    }
  }
  printf("anchors: %u charts agree with brute force\n", charts);
}

/* a 4 x 3 grid of unit quads: both diagonals tie exactly */
test::UvTestMesh rect_mesh()
{
  test::UvTestMesh m;
  for (uint32_t j = 0; j <= 3; j++) {
    for (uint32_t i = 0; i <= 4; i++) {
      m.vertex(double(i), double(j), 0.0);
    }
  }
  for (uint32_t j = 0; j < 3; j++) {
    for (uint32_t i = 0; i < 4; i++) {
      const uint32_t a = j * 5 + i;
      m.polygon({{a, a + 1, a + 6, a + 5}});
    }
  }
  m.layout("main");
  return m;
}

bool anchor_ids(const test::UvTestMesh &m, ident::PersistentId &ia, ident::PersistentId &ib)
{
  test::uvc::Case<double> kc(m);
  ChartSet cs;
  if (!kc.ok || kc.charts(cs) != uv::ChartBuildCode::Ok || cs.chart_count() != 1) {
    return false;
  }
  uint32_t a, b;
  if (!uv::find_anchors(cs, 0, a, b)) {
    return false;
  }
  ia = cs.uv_id[int(a)];
  ib = cs.uv_id[int(b)];
  return true;
}

void test_anchors_invariant()
{
  namespace pr = test::uvprobe;
  const test::UvTestMesh m = rect_mesh();
  ident::PersistentId a0, b0;
  UT_CHECK(anchor_ids(m, a0, b0));
  const test::UvTestMesh variants[] = {
      pr::permuted_axes(m, {1, 2, 0}, {1, -1, 1}),
      pr::permuted_axes(m, {2, 0, 1}, {-1, 1, -1}),
      pr::translated(m, double3(8.0, -16.0, 4.0)),
      pr::scaled_pow2(m, 5),
      pr::scaled_pow2(m, -7),
  };
  for (const test::UvTestMesh &v : variants) {
    ident::PersistentId a, b;
    UT_CHECK(anchor_ids(v, a, b));
    UT_CHECK(a == a0 && b == b0);
  }
}

/* ---- the pin plan and LSCM on S5 and P1 to P8 ---- */

struct Want {
  const char *id;
  uint32_t point;
  uint32_t chart;
  PinMode mode;
  int hard, soft, dropped, unused; /* the plan's lists: Translate keeps its pin in `one` */
  bool reflect_test, mirrored;
  bool coincide; /* PinsCoincide reported */
};

const Want kWant[] = {
    {"S5", 0, 0, PinMode::Pinned, 2, 0, 0, 0, false, false, false},
    {"S5", 1, 0, PinMode::Pinned, 3, 0, 0, 0, true, false, false},
    {"S5", 2, 0, PinMode::Pinned, 5, 0, 0, 0, true, false, false},
    {"P1", 0, 0, PinMode::Anchors, 0, 0, 0, 0, false, false, false},
    {"P1", 1, 0, PinMode::Translate, 0, 0, 0, 0, false, false, false},
    {"P1", 2, 0, PinMode::Translate, 0, 0, 1, 0, false, false, true},
    {"P2", 0, 0, PinMode::Pinned, 3, 0, 0, 0, false, false, false},
    {"P2", 1, 0, PinMode::Pinned, 5, 0, 0, 0, false, false, false},
    {"P3", 0, 0, PinMode::Pinned, 2, 0, 0, 0, false, false, false},
    {"P3", 1, 0, PinMode::Pinned, 2, 0, 0, 0, false, false, false},
    {"P4", 0, 0, PinMode::Pinned, 3, 0, 0, 0, true, true, false},
    {"P5", 0, 0, PinMode::Translate, 0, 0, 0, 0, false, false, false},
    {"P5", 1, 0, PinMode::Pinned, 4, 0, 0, 0, true, false, false},
    {"P6", 0, 0, PinMode::Translate, 0, 0, 0, 0, false, false, false},
    {"P6", 1, 0, PinMode::Translate, 0, 0, 0, 0, false, false, false},
    {"P7", 0, 0, PinMode::Translate, 0, 0, 0, 0, false, false, false},
    {"P8", 0, 0, PinMode::Anchors, 0, 0, 0, 0, false, false, false},
    {"P8", 0, 1, PinMode::Pinned, 2, 0, 0, 0, false, false, false},
};

void test_pin_plans()
{
  const uv::LscmMethod lscm;
  const Coord coords[] = {Coord::Double, Coord::Float, Coord::Lattice};
  uint32_t runs = 0;
  for (const Want &w : kWant) {
    for (const Coord coord : coords) {
      ue::EvalResult r;
      ue::CaseKeep keep;
      if (!ue::run_case(run_of(w.id, w.point), coord, lscm, expect::kLscm, r, nullptr, &keep)) {
        continue;
      }
      runs++;
      const ChartSet &cs = keep.cs;
      const char *cn = uvcases::coord_name(coord);
      UT_CHECK(w.chart < cs.chart_count());
      if (w.chart >= cs.chart_count()) {
        continue;
      }
      PinPlan p;
      uv::plan_pins(cs, w.chart, p);
      const uv::ChartReport &rep = keep.mo.report[int(w.chart)];
      const bool ok = p.mode == w.mode && (p.mode == PinMode::Translate) == (p.one != topo::NONE) &&
                      p.hard.size() == w.hard && p.soft.size() == w.soft &&
                      p.dropped.size() == w.dropped && p.unused.size() == w.unused &&
                      p.reflect_test == w.reflect_test && bool(rep.mirrored) == w.mirrored &&
                      bool(rep.codes & uv::param_code_bit(uv::ParamCode::PinsCoincide)) == w.coincide &&
                      !(rep.codes & uv::param_code_bit(uv::ParamCode::PinsUnmet)) && rep.accept == uv::AcceptCode::Ok;
      if (!ok) {
        printf("%s p%u [%s] chart %u: mode %s hard %zu soft %zu dropped %zu unused %zu reflect_test %d mirrored %d "
               "codes %x accept %s\n",
               w.id, w.point, cn, w.chart, uv::pin_mode_name(p.mode), p.hard.size(), p.soft.size(),
               p.dropped.size(), p.unused.size(), int(p.reflect_test), int(rep.mirrored), unsigned(rep.codes),
               uv::accept_code_name(rep.accept));
      }
      UT_CHECK(ok);
      /* the pins the chart is fixed or moved onto land on their targets bit for bit */
      util::Vector<uint32_t> met;
      if (p.mode == PinMode::Pinned) {
        for (const uint32_t h : p.hard) {
          met.append(h);
        }
      }
      if (p.mode == PinMode::Translate) {
        met.append(p.one);
      }
      for (const uint32_t u : met) {
        const double2 &t = cs.uv_pin_target[int(u)];
        const float2 &got = keep.mo.uv[int(u)];
        if (!(got[0] == float(t[0]) && got[1] == float(t[1]))) {
          printf("%s p%u [%s]: pin %u at (%.9g, %.9g), target (%.9g, %.9g)\n", w.id, w.point, cn, u, got[0], got[1],
                 t[0], t[1]);
          UT_CHECK(false);
        }
      }
      /* P1's dropped pin is the one with the larger persistent ID */
      if (p.dropped.size() && p.one != topo::NONE) {
        UT_CHECK(cs.uv_id[int(p.one)] < cs.uv_id[int(p.dropped[0])]);
      }
    }
  }
  printf("pin plans: %u runs\n", runs);
}

/* ---- principal axes ---- */

void test_principal_axes()
{
  /* a 1 x 8 strip of unit quads, turned 30 degrees about z */
  test::UvTestMesh m;
  const double c = std::sqrt(3.0) / 2.0, s = 0.5;
  for (uint32_t j = 0; j <= 1; j++) {
    for (uint32_t i = 0; i <= 8; i++) {
      m.vertex(c * i - s * j, s * i + c * j, 0.0);
    }
  }
  for (uint32_t i = 0; i < 8; i++) {
    m.polygon({{i, i + 1, i + 10, i + 9}});
  }
  m.layout("main");
  test::uvc::Case<double> kc(m);
  ChartSet cs;
  uv::ChartOptions co;
  co.mode = uv::ChartMode::Seams;
  UT_CHECK(kc.ok && kc.charts(cs, co) == uv::ChartBuildCode::Ok && cs.chart_count() == 1);
  if (cs.chart_count() != 1) {
    return;
  }
  util::Vector<uv::TriClass> cls;
  uv::classify_tris(cs, cs.op, cls);
  for (const bool axes : {false, true}) {
    uv::LscmOptions opt;
    opt.principal_axes = axes;
    util::Vector<double2> uvs;
    uv::ChartReport rep;
    const char *reason = nullptr;
    UT_CHECK(uv::lscm_chart(cs, 0, std::span<const uv::TriClass>(cls.data(), cls.size()), opt, uvs, rep, reason));
    double mx = 0, my = 0;
    for (const double2 &p : uvs) {
      mx += p[0];
      my += p[1];
    }
    mx /= uvs.size();
    my /= uvs.size();
    double sxx = 0, sxy = 0, syy = 0;
    for (const double2 &p : uvs) {
      sxx += (p[0] - mx) * (p[0] - mx);
      sxy += (p[0] - mx) * (p[1] - my);
      syy += (p[1] - my) * (p[1] - my);
    }
    const double rel = std::fabs(sxy) / (sxx + syy);
    printf("principal axes %d: sxx %.6g syy %.6g sxy/trace %.3g\n", int(axes), sxx, syy, rel);
    if (axes) {
      UT_CHECK(sxx > syy && rel < 1e-12);
    }
    else {
      UT_CHECK(rel > 1e-3); /* the anchors' diagonal is on u, so the strip is tilted */
    }
  }
}

/* ---- count_flips: a triangle of zero area in UV is flipped ---- */

void test_zero_area_flips()
{
  /* a 2 x 1 strip of unit quads, laid out by LSCM, then collapsed onto u */
  test::UvTestMesh m;
  for (uint32_t j = 0; j <= 1; j++) {
    for (uint32_t i = 0; i <= 2; i++) {
      m.vertex(double(i), double(j), 0.0);
    }
  }
  m.polygon({{0, 1, 4, 3}});
  m.polygon({{1, 2, 5, 4}});
  m.layout("main");
  test::uvc::Case<double> kc(m);
  ChartSet cs;
  uv::ChartOptions co;
  co.mode = uv::ChartMode::Seams;
  UT_CHECK(kc.ok && kc.charts(cs, co) == uv::ChartBuildCode::Ok && cs.chart_count() == 1);
  if (cs.chart_count() != 1) {
    return;
  }
  util::Vector<uv::TriClass> op_cls, judge_cls;
  uv::classify_tris(cs, cs.op, op_cls);
  uv::classify_tris(cs, cs.judge, judge_cls);
  util::Vector<double2> uvs;
  uv::ChartReport rep;
  const char *reason = nullptr;
  UT_CHECK(uv::lscm_chart(cs, 0, std::span<const uv::TriClass>(op_cls.data(), op_cls.size()), uv::LscmOptions(), uvs,
                          rep, reason));
  util::Vector<float2> uv;
  for (const double2 &p : uvs) {
    uv.append(float2(float(p[0]), float(p[1])));
  }
  const std::span<const uv::TriClass> js(judge_cls.data(), judge_cls.size());
  const uint32_t n = cs.chart(0).judge_end - cs.chart(0).judge_begin;
  uint32_t fp = 0, fn = 0, dp = 0, dn = 0;
  uv::count_flips(cs, 0, std::span<const float2>(uv.data(), uv.size()), js, 1, fp, dp);
  uv::count_flips(cs, 0, std::span<const float2>(uv.data(), uv.size()), js, -1, fn, dn);
  UT_CHECK(n == 4 && dp == 0 && dn == 0 && std::min(fp, fn) == 0 && std::max(fp, fn) == n);
  for (float2 &p : uv) {
    p[1] = 0.0f;
  }
  uv::count_flips(cs, 0, std::span<const float2>(uv.data(), uv.size()), js, 1, fp, dp);
  uv::count_flips(cs, 0, std::span<const float2>(uv.data(), uv.size()), js, -1, fn, dn);
  printf("zero area: %u judge triangles, flipped %u (positive) %u (negative)\n", n, fp, fn);
  UT_CHECK(fp == n && fn == n && dp == 0 && dn == 0);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_compare_exact();
  test_fit_similarity();
  test_anchors_brute();
  test_anchors_invariant();
  test_pin_plans();
  test_principal_axes();
  test_zero_area_flips();
  return ut_test_end();
}
