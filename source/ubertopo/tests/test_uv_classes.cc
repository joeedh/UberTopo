/* Chart frames (uv/param/frame.h) and triangle classes (uv/param/classes.h)
 * (plan 2026-12-02-uv-generation §4.6, W10a), in double, float and Lattice:
 *  - Kahan's Heron, the scale and the centre's rounding, including that the
 *    centre of a box translated by a multiple of its grid step moves by
 *    exactly that much;
 *  - N1: the paraboloid chart translated by 2^10, 2^20 and 2^24 has the same
 *    centred positions, scale and frames as N2's untranslated one (k = 0),
 *    bit for bit, and so does a translation by (3.25, -1.5, 0.75);
 *  - the classes on hand-made triangles, in their test order, and the
 *    policy table;
 *  - G1-G4: the named face's triangle falls in the class its parameter
 *    predicts, and every other triangle is Good, at every point, in every
 *    coordinate type the point applies to;
 *  - the chart build's 32-bit limit (TooLarge). */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "gen/uv_cases/registry.h"
#include "litestl/math/detmath.h"
#include "support/splitmix64.h"
#include "support/uv_chart_check.h"
#include "support/uv_probe.h"
#include "ubertopo/uv/param/classes.h"
#include "ubertopo/uv/param/frame.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double3;
using litestl::test::SplitMix64;
using test::UvTestMesh;
using test::uvcases::CaseOut;
using test::uvcases::CaseRun;
using test::uvcases::Coord;
using uv::ChartSet;
using uv::TriClass;
namespace uvcases = test::uvcases;
namespace detmath = litestl::math::detmath;

namespace {

template <geom::CoordType C> constexpr Coord coord_of()
{
  if constexpr (std::is_same_v<C, double>) {
    return Coord::Double;
  }
  else if constexpr (std::is_same_v<C, float>) {
    return Coord::Float;
  }
  else {
    return Coord::Lattice;
  }
}

bool generate(const char *id, uint32_t point, CaseOut &o)
{
  CaseRun run;
  run.def = uvcases::find_case(id);
  run.point = point;
  return run.def && uvcases::generate(run, o);
}

bool same_bits(const double3 &a, const double3 &b)
{
  return memcmp(&a, &b, sizeof(double3)) == 0;
}

/* ---- frames ---- */

void test_heron()
{
  UT_CHECK(uv::kahan_twice_area(3, 4, 5) == 12.0 && uv::kahan_twice_area(5, 3, 4) == 12.0);
  UT_CHECK(uv::kahan_twice_area(4, 5, 3) == 12.0);
  UT_CHECK(uv::kahan_twice_area(1, 2, 3) == 0.0); /* collinear */
  UT_CHECK(uv::kahan_twice_area(1, 1, 3) == 0.0); /* not a triangle */
  UT_CHECK(uv::kahan_twice_area(0, 0, 0) == 0.0);
  UT_CHECK(uv::kahan_twice_area(std::nan(""), 1, 1) == 0.0);
  /* a needle: Kahan's form keeps its area where the naive one cancels */
  const double s = 1e-9, a = std::sqrt(1.0 + s * s);
  const double area = uv::kahan_twice_area(a, 1.0, s);
  UT_CHECK(std::fabs(area - s) <= 1e-6 * s);
  const uv::TriShape sh = uv::tri_shape(double3(0, 0, 0), double3(0, 1, 0), double3(s, 1, 0));
  UT_CHECK(sh.l1 >= sh.l2 && sh.l2 >= sh.l3 && sh.l3 == s && std::fabs(sh.twice_area - s) <= 1e-6 * s);
}

void test_scale_and_centre()
{
  UT_CHECK(uv::scale_log2_for(1.0) == 0 && uv::scale_log2_for(0.75) == 0 && uv::scale_log2_for(1.5) == -1);
  UT_CHECK(uv::scale_log2_for(0.7) == 1 && uv::scale_log2_for(0.0) == 0 && uv::scale_log2_for(-1.0) == 0);
  /* E in [2^(e-1), 2^e): step 2^(e-4) */
  UT_CHECK(uv::centre_grid_log2(2.0) == -2 && uv::centre_grid_log2(3.0) == -2 && uv::centre_grid_log2(1.0) == -3);
  UT_CHECK(uv::centre_grid_log2(0.0) == 0);
  /* the midpoint rounded to the step, ties up */
  UT_CHECK(same_bits(uv::chart_centre(double3(0, 0, 0), double3(3, 3, 0)), double3(1.5, 1.5, 0)));
  UT_CHECK(same_bits(uv::chart_centre(double3(0, 0, 0), double3(2, 2, 2)), double3(1, 1, 1)));
  /* E = 1.9, step 1/8: the midpoint (1.05, -1.975, 5) rounds to eighths */
  const double3 c = uv::chart_centre(double3(0.1, -2.0, 5.0), double3(2.0, -1.95, 5.0));
  UT_CHECK(c[0] == 1.0 && c[1] == -2.0 && c[2] == 5.0);
  /* a tie (midpoint 1/8 between quarters) rounds up */
  UT_CHECK(uv::chart_centre(double3(0, 0, 0), double3(2, 0.25, 0))[1] == 0.25);
  UT_CHECK(uv::chart_centre(double3(-2, -0.25, 0), double3(0, 0, 0))[1] == 0.0);
  /* a single point is its own centre */
  UT_CHECK(same_bits(uv::chart_centre(double3(0.3, 0.7, 1e-300), double3(0.3, 0.7, 1e-300)),
                     double3(0.3, 0.7, 1e-300)));
  /* random boxes: translating by a multiple of the step moves the centre by
   * it, exactly, and the centred box ends don't change */
  SplitMix64 rng(17);
  int bad = 0;
  for (int i = 0; i < 20000; i++) {
    const double ext = std::ldexp(1.0 + double(rng.below(1000)) / 1000.0, int(rng.range(0, 40)) - 20);
    double3 lo, hi;
    for (int a = 0; a < 3; a++) {
      lo[a] = std::ldexp(double(int64_t(rng.below(1u << 30)) - (1 << 29)), -10) * ext;
      hi[a] = lo[a] + ext * double(rng.below(1001)) / 1000.0;
    }
    const int32_t g = uv::centre_grid_log2(std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]}));
    const double3 c0 = uv::chart_centre(lo, hi);
    const double t = std::ldexp(double(int64_t(rng.below(1u << 20)) - (1 << 19)), g + int(rng.below(30)));
    /* x + t, and whether it is exact (TwoSum's error is 0) */
    auto add = [&](double x, bool &exact) {
      const double s = x + t, bb = s - x;
      exact &= (x - (s - bb)) + (t - bb) == 0.0;
      return s;
    };
    double3 lt, ht;
    bool exact = true;
    for (int a = 0; a < 3; a++) {
      lt[a] = add(lo[a], exact);
      ht[a] = add(hi[a], exact);
    }
    if (!exact) {
      continue; /* the translation isn't representable for these ends */
    }
    const double3 c1 = uv::chart_centre(lt, ht);
    for (int a = 0; a < 3; a++) {
      bad += c1[a] != c0[a] + t || lt[a] - c1[a] != lo[a] - c0[a] || ht[a] - c1[a] != hi[a] - c0[a];
      /* within a step of the midpoint */
      bad += std::fabs(c0[a] - 0.5 * (lo[a] + hi[a])) > std::ldexp(1.0, g);
    }
  }
  UT_CHECK(bad == 0);
}

/* N1: chart sets of the translated paraboloid against N2 k = 0's */
template <geom::CoordType C> bool same_frames(const ChartSet &a, const ChartSet &b)
{
  if (a.chart_count() != 1 || b.chart_count() != 1 || a.uv_count() != b.uv_count() ||
      a.info[0].scale_log2 != b.info[0].scale_log2 || a.judge.size() != b.judge.size())
  {
    return false;
  }
  return memcmp(a.uv_pos.data(), b.uv_pos.data(), a.uv_count() * sizeof(double3)) == 0 &&
         memcmp(a.judge.frame.data(), b.judge.frame.data(), a.judge.size() * sizeof(uv::TriFrame)) == 0 &&
         memcmp(a.judge.verts.data(), b.judge.verts.data(), a.judge.size() * sizeof(a.judge.verts[0])) == 0;
}

template <geom::CoordType C> void test_n1()
{
  const Coord cc = coord_of<C>();
  CaseOut base;
  UT_CHECK(generate("N2", 3, base));
  test::uvc::Case<C> kb(base.mesh, base.frame(cc));
  UT_CHECK(kb.ok);
  ChartSet cb;
  UT_CHECK(kb.charts(cb) == uv::ChartBuildCode::Ok);
  int compared = 0;
  for (uint32_t pt = 0; pt < uint32_t(uvcases::find_case("N1")->sweep.size()); pt++) {
    CaseOut o;
    UT_CHECK(generate("N1", pt, o));
    if (!(o.coords & uvcases::coord_bit(cc))) {
      continue;
    }
    test::uvc::Case<C> kc(o.mesh, o.frame(cc));
    UT_CHECK(kc.ok);
    ChartSet cs;
    UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok);
    UT_CHECK(same_frames<C>(cs, cb));
    /* the world centre moved by the translation */
    const double t = std::ldexp(1.0, int(uvcases::find_case("N1")->sweep[pt].v[0]));
    for (int a = 0; a < 3; a++) {
      UT_CHECK(cs.info[0].centre[a] == cb.info[0].centre[a] + t);
    }
    compared++;
  }
  /* a float holds k = 10 only; the generator narrows k > 10 to double and
   * Lattice */
  UT_CHECK(compared == (cc == Coord::Float ? 1 : 3));
  /* a translation inside the tile, by multiples of the step (1/4) */
  const UvTestMesh moved = test::uvprobe::translated(base.mesh, double3(3.25, -1.5, 0.75));
  test::uvc::Case<C> km(moved, base.frame(cc));
  UT_CHECK(km.ok);
  ChartSet cm;
  UT_CHECK(km.charts(cm) == uv::ChartBuildCode::Ok);
  UT_CHECK(same_frames<C>(cm, cb));
  printf("%s N1: %d translated points bit-identical to N2 k=0, plus (3.25, -1.5, 0.75)\n", uvcases::coord_name(cc),
         compared);
}

/* ---- classes ---- */

void test_classify()
{
  const uv::ClassThresholds th;
  const double3 o(0, 0, 0);
  UT_CHECK(uv::classify(o, double3(1, 0, 0), double3(0.5, 0.8, 0)) == TriClass::Good);
  /* a needle: one small angle, opposite a short edge */
  UT_CHECK(uv::classify(o, double3(0, 1, 0), double3(0.01, 1, 0)) == TriClass::Needle);
  /* a cap: two small angles, one near pi */
  UT_CHECK(uv::classify(o, double3(1, 0, 0), double3(0.5, 0.005, 0)) == TriClass::Cap);
  /* near-degenerate: a height of at most 2^-20 of the longest edge, tested
   * first */
  UT_CHECK(uv::classify(o, double3(1, 0, 0), double3(0.5, 0x1p-21, 0)) == TriClass::NearDegenerate);
  UT_CHECK(uv::classify(o, double3(1, 0, 0), double3(0.5, 0x1p-19, 0)) == TriClass::Cap);
  UT_CHECK(uv::classify(o, double3(0, 1, 0), double3(0x1p-21, 1, 0)) == TriClass::NearDegenerate);
  UT_CHECK(uv::classify(o, double3(1, 0, 0), double3(2, 0, 0)) == TriClass::NearDegenerate);
  UT_CHECK(uv::classify(o, o, o) == TriClass::NearDegenerate);
  /* the thresholds are the table's */
  UT_CHECK(th.near_degenerate == uv::defaults::kNearDegenerate && th.thin_sin == uv::defaults::kThinSin);
  /* at the thin threshold exactly (sine 2^-6, by products): thin */
  uv::TriShape s;
  s.l1 = 1.0;
  s.l2 = 1.0;
  s.l3 = 0.5;
  s.twice_area = 0x1p-6;
  UT_CHECK(uv::classify(s) == TriClass::Needle);
  s.twice_area = 0x1p-6 * 1.0000001;
  UT_CHECK(uv::classify(s) == TriClass::Good);
  /* a varied table changes the answer */
  uv::ClassThresholds loose;
  loose.thin_sin = 0x1p-12;
  UT_CHECK(uv::classify(o, double3(0, 1, 0), double3(0.01, 1, 0), loose) == TriClass::Good);

  /* the policy */
  for (const uv::RecipeKind r : {uv::RecipeKind::Linear, uv::RecipeKind::AbfAngles, uv::RecipeKind::Nonlinear}) {
    const uv::Policy p = uv::default_policy(r);
    UT_CHECK(p.of(TriClass::Good).weight == 1.0 && p.of(TriClass::Good).stand_in == uv::StandIn::None);
    UT_CHECK(p.of(TriClass::Needle).weight == uv::defaults::kThinWeight);
    UT_CHECK(p.of(TriClass::Cap).weight == uv::defaults::kThinWeight);
    const uv::ClassPolicy &nd = p.of(TriClass::NearDegenerate);
    UT_CHECK(nd.weight == 0.0 && nd.stand_in_weight == uv::defaults::kSpringWeight);
    UT_CHECK(nd.stand_in == (r == uv::RecipeKind::Linear      ? uv::StandIn::OwnTerm :
                             r == uv::RecipeKind::AbfAngles   ? uv::StandIn::AngleTerms :
                                                                uv::StandIn::EdgeSprings));
    for (int c = 0; c < uv::kTriClassCount; c++) {
      UT_CHECK(p.cls[size_t(c)].guard_row);
    }
    UT_CHECK(p.abf_min_angle == uv::defaults::kAbfMinAngle);
  }
  UT_CHECK(uv::default_flip_options().flips_per_edge == uv::defaults::kFlipsPerEdge);
}

/* the class G1-G4's named triangle has at parameter @p v, from the shape's
 * closed form (not from the mesh) */
TriClass predicted(const char *id, double v)
{
  uv::TriShape s;
  if (std::string_view(id) == "G1") {
    /* base 1, apex at a quarter of it, height h */
    s.l1 = 1.0;
    s.l2 = std::sqrt(0.5625 + v * v);
    s.l3 = std::sqrt(0.0625 + v * v);
    s.twice_area = v;
  }
  else if (std::string_view(id) == "G3") {
    /* edges 1, s and sqrt(1 + s^2); height s over the unit edge */
    s.l1 = std::sqrt(1.0 + v * v);
    s.l2 = 1.0;
    s.l3 = v;
    s.twice_area = v;
  }
  else { /* G4: base 1, apex angle pi - eps, h = tan(eps / 2) / 2 */
    double sn, cs;
    detmath::sincos(0.5 * v, &sn, &cs);
    const double h = 0.5 * (sn / cs);
    s.l1 = 1.0;
    s.l2 = s.l3 = std::sqrt(0.25 + h * h);
    s.twice_area = h;
  }
  return uv::classify(s);
}

template <geom::CoordType C> void test_g_cases()
{
  const Coord cc = coord_of<C>();
  struct G {
    const char *id;
    int32_t poly; /* the named face; -1: none */
  };
  for (const G g : {G{"G1", 2}, G{"G2", -1}, G{"G3", 1}, G{"G4", 2}}) {
    const uvcases::CaseDef *def = uvcases::find_case(g.id);
    printf("%s %s:", uvcases::coord_name(cc), g.id);
    for (uint32_t pt = 0; pt < uint32_t(def->sweep.size()); pt++) {
      CaseOut o;
      UT_CHECK(generate(g.id, pt, o));
      if (!(o.coords & uvcases::coord_bit(cc))) {
        continue;
      }
      test::uvc::Case<C> kc(o.mesh, o.frame(cc));
      UT_CHECK(kc.ok);
      ChartSet cs;
      UT_CHECK(kc.charts(cs) == uv::ChartBuildCode::Ok && cs.chart_count() == 1);
      litestl::util::Vector<TriClass> cls;
      uv::classify_tris(cs, cs.judge, cls);
      const uint32_t named = g.poly >= 0 ? kc.face(uint32_t(g.poly)) : topo::NONE;
      const TriClass want = g.poly >= 0 ? predicted(g.id, def->sweep[pt].v[0]) : TriClass::Good;
      uint32_t seen = 0;
      for (uint32_t t = 0; t < cs.judge.size(); t++) {
        const bool is_named = cs.judge.face[int(t)] == named;
        const TriClass expect = is_named ? want : TriClass::Good;
        seen += is_named;
        if (cls[int(t)] != expect) {
          fprintf(stderr, "%s %s point %u: triangle %u of face %u is %s, predicted %s\n", uvcases::coord_name(cc),
                  g.id, pt, t, cs.judge.face[int(t)], uv::tri_class_name(cls[int(t)]), uv::tri_class_name(expect));
        }
        UT_CHECK(cls[int(t)] == expect);
      }
      UT_CHECK(seen == (g.poly >= 0 ? 1u : 0u));
      printf(" %g %s", def->sweep[pt].v[0], uv::tri_class_name(want));
    }
    printf("\n");
  }
}

/* ---- the 32-bit limit ---- */

template <geom::CoordType C> void test_limit()
{
  UvTestMesh m;
  test::uvc::grid(m, 4, 4);
  m.layout("main");
  test::uvc::Case<C> kc(m);
  UT_CHECK(kc.ok);
  ChartSet cs;
  uv::ChartOptions opt;
  UT_CHECK(kc.charts(cs, opt) == uv::ChartBuildCode::Ok && cs.corner_count() == 64);
  opt.max_corners = 64; /* 64 corners, 32 triangles: at the limit */
  UT_CHECK(kc.charts(cs, opt) == uv::ChartBuildCode::Ok);
  opt.max_corners = 63;
  UT_CHECK(kc.charts(cs, opt) == uv::ChartBuildCode::TooLarge && cs.chart_count() == 0 && cs.uv_count() == 0);
  UT_CHECK(uv::ChartOptions().max_corners == 0xFFFFFFFFull);
}

template <geom::CoordType C> void run()
{
  test_n1<C>();
  test_g_cases<C>();
  test_limit<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  test_heron();
  test_scale_and_centre();
  test_classify();
  run<double>();
  run<float>();
  run<geom::Lattice>();
  return ut_test_end();
}
