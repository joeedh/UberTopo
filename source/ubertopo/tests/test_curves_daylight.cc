/* Daylighting (plan P4c W4, §4, §7):
 *  - planar terrain, where the daylight distance has a closed form: the
 *    root at every station, and the fit, on both sides (fill and cut);
 *  - a terrain steeper than the slope (NoRoot), one the slope grazes
 *    (Tangent), and a ray that leaves the grid (OffGrid);
 *  - a cut/fill switch found, d pinned to 0 there exactly, g jumping, and
 *    the build accepting the carrier (no provable jump in b_o or Z_o); two
 *    switches closer than 2 steps refused (ShortRun);
 *  - on a curved road over smooth terrain, every daylight edge's certified
 *    .e.tol (a power of two, at most tol) holds against dense samples on
 *    both the heightfield and the slope, and an .e.tol of 0 fails on the
 *    slope side (D6);
 *  - the work counters of two fixed cases, pinned. */

#include <cmath>
#include <cstdio>
#include <vector>

#include "ubertopo/curves/cesaro.h"
#include "ubertopo/curves/daylight.h"
#include "ubertopo/curves/heightfield.h"
#include "ubertopo/gen/road/daylight_build.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::curves;

namespace {

/* a store with a straight or circular reference from (x0, y0) heading east */
struct World {
  attr::PoolStore st;
  attr::PoolRef ref, ground;
  util::UniquePtr<Curve2> ref_eval;
  Heightfield hf;
  World()
  {
    register_pools(st);
  }
  void road(double x0, double y0, double kappa, double length)
  {
    Cesaro2 c;
    UT_CHECK(Cesaro2::arc(x0, y0, 0, kappa, length, c) == nullptr);
    ref = st.intern<Cesaro2Pool>(pool_id(cesaro2_kind()), std::move(c));
    ref_eval = curve2(st, ref);
  }
  template <typename F> void terrain(double h, uint32_t n, F &&H)
  {
    util::Vector<double> z;
    for (uint32_t j = 0; j < n; j++) {
      for (uint32_t i = 0; i < n; i++) {
        z.append(H(i * h, j * h));
      }
    }
    UT_CHECK(Heightfield::make(0, 0, h, n, n, z, hf) == nullptr);
    ground = st.intern<HeightfieldPool>(pool_id(heightfield_kind()), Heightfield(hf));
  }
};

/* planar terrain H = 4 + 0.01 x + c y; the road along y = 50 at height
 * 8 + 0.02 s; hinge at |b| = 5 */
void test_planar()
{
  for (int side : {1, -1}) {
    const double c = 0.1 * side; /* rising away from the road on both sides */
    World w;
    w.road(10, 50, 0, 60);
    w.terrain(5, 41, [&](double x, double y) { return 4 + 0.01 * x + c * (y - 50); });
    const HeightfieldView hv(&w.hf);
    const Fn1D b = Fn1D::constant(5.0 * side, 0, 60), z = Fn1D::linear(8, 9.2, 0, 60);
    const DaylightSide in{w.ref_eval.get(), &b, &z, side, &hv};
    DaylightParams p;
    double worst = 0;
    for (int k = 0; k <= 60; k++) {
      const double s = k, x = 10 + s, y = 50 + 5 * side;
      const double delta = z.eval(s) - (4 + 0.01 * x + c * (y - 50));
      UT_CHECK(delta > 0); /* fill */
      const double g = -1 / p.fill_run;
      /* Z + g d = 4 + 0.01 x + c (y + side d): d = delta / (c side - g) */
      const double want = delta / (c * side - g);
      double d, dd;
      UT_CHECK(daylight_root(in, p, s, g, &d, &dd) == DaylightFail::None);
      worst = std::max(worst, std::fabs(d - want));
      /* d'(s) = (0.02 - 0.01) / (c side - g) */
      UT_CHECK(std::fabs(dd - 0.01 / (c * side - g)) < 1e-9);
    }
    UT_CHECK(worst < 1e-9);
    DaylightFit fit;
    UT_CHECK(fit_daylight(in, p, fit) == nullptr);
    UT_CHECK(fit.switches.size() == 0 && fit.work.halvings == 0);
    for (int k = 0; k <= 600; k++) {
      const double s = k * 0.1, delta = z.eval(s) - (4 + 0.01 * (10 + s) + c * 5 * side);
      UT_CHECK(std::fabs(fit.d.eval(s) - delta / (c * side + 1 / p.fill_run)) < 1e-9);
    }
  }
  /* cut: the road below the terrain */
  World w;
  w.road(10, 50, 0, 60);
  w.terrain(5, 41, [&](double x, double y) { return 12 + 0.01 * x + 0.1 * y; });
  const HeightfieldView hv(&w.hf);
  const Fn1D b = Fn1D::constant(5.0, 0, 60), z = Fn1D::linear(8, 9.2, 0, 60);
  const DaylightSide in{w.ref_eval.get(), &b, &z, 1, &hv};
  DaylightParams p;
  DaylightFit fit;
  UT_CHECK(fit_daylight(in, p, fit) == nullptr);
  UT_CHECK(fit.g.eval(30) == 1 / p.cut_run);
  const double delta = z.eval(30) - (12 + 0.01 * 40 + 0.1 * 55);
  UT_CHECK(std::fabs(fit.d.eval(30) - delta / (0.1 - 1 / p.cut_run)) < 1e-9);
}

void test_failures()
{
  DaylightParams p;
  /* steeper than the cut slope: f = delta + (1/2 - 0.6) d < 0 for all d */
  {
    World w;
    w.road(10, 50, 0, 60);
    w.terrain(5, 41, [&](double, double y) { return 10 + 0.6 * (y - 50); });
    const HeightfieldView hv(&w.hf);
    const Fn1D b = Fn1D::constant(5.0, 0, 60), z = Fn1D::constant(4, 0, 60);
    const DaylightSide in{w.ref_eval.get(), &b, &z, 1, &hv};
    double d, dd;
    UT_CHECK(daylight_root(in, p, 30, 1 / p.cut_run, &d, &dd) == DaylightFail::NoRoot);
    DaylightFit fit;
    UT_CHECK(fit_daylight(in, p, fit) != nullptr && fit.fail == DaylightFail::NoRoot && fit.fail_s == 0);
  }
  /* grazing: f = eps - k (d - d0)^2, two roots 0.16 apart with |f'| = 0.006 */
  {
    const double k = 0.02, d0 = 10, eps = 0.0005, g = 0.5;
    World w;
    w.road(10, 50, 0, 60);
    w.terrain(5, 41, [&](double, double y) {
      const double d = y - 55;
      return 4 + g * d + k * (d - d0) * (d - d0) - eps;
    });
    const HeightfieldView hv(&w.hf);
    const Fn1D b = Fn1D::constant(5.0, 0, 60), z = Fn1D::constant(4, 0, 60);
    const DaylightSide in{w.ref_eval.get(), &b, &z, 1, &hv};
    double d, dd;
    UT_CHECK(daylight_root(in, p, 30, g, &d, &dd) == DaylightFail::Tangent);
  }
  /* a fill that runs off the grid's top edge before meeting the ground */
  {
    World w;
    w.road(10, 150, 0, 60);
    w.terrain(5, 33, [&](double, double) { return 0.0; });
    const HeightfieldView hv(&w.hf);
    const Fn1D b = Fn1D::constant(5.0, 0, 60), z = Fn1D::constant(8, 0, 60);
    const DaylightSide in{w.ref_eval.get(), &b, &z, 1, &hv};
    double d, dd;
    UT_CHECK(daylight_root(in, p, 30, -1 / p.fill_run, &d, &dd) == DaylightFail::OffGrid);
  }
}

/* delta = Z - H changes sign where H crosses the hinge profile */
void test_switches()
{
  DaylightParams p;
  {
    World w;
    w.road(10, 50, 0, 60);
    w.terrain(5, 41, [&](double x, double y) { return 10 + 0.02 * (x - 40) + 0.1 * (y - 55); });
    const HeightfieldView hv(&w.hf);
    const Fn1D b = Fn1D::constant(5.0, 0, 60), z = Fn1D::constant(10, 0, 60);
    const DaylightSide in{w.ref_eval.get(), &b, &z, 1, &hv};
    DaylightFit fit;
    UT_CHECK(fit_daylight(in, p, fit) == nullptr);
    UT_CHECK(fit.switches.size() == 1);
    const double sw = fit.switches.size() ? fit.switches[0] : 0;
    UT_CHECK(std::fabs(sw - 30) < 1e-9);
    /* pinned exactly, from both sides, and g jumps from fill to cut */
    UT_CHECK(fit.d.eval(sw, 0, Side::Below) == 0 && fit.d.eval(sw, 0, Side::Above) == 0);
    UT_CHECK(fit.work.end_pieces == 0);
    UT_CHECK(fit.g.eval(sw, 0, Side::Below) == -1 / p.fill_run && fit.g.eval(sw, 0, Side::Above) == 1 / p.cut_run);
    for (int i = 1; i < fit.d.pieces.size(); i++) {
      UT_CHECK(fit.d.continuity_at(i) >= 0);
    }
    /* the closed form on each side */
    for (double s : {5.0, 20.0, 45.0, 55.0}) {
      const double delta = -0.02 * (10 + s - 40);
      const double want = delta > 0 ? delta / (0.1 + 1 / p.fill_run) : delta / (0.1 - 1 / p.cut_run);
      UT_CHECK(std::fabs(fit.d.eval(s) - want) < 1e-9);
    }
    /* the build accepts the border and carrier (no provable jumps) */
    const double stations[] = {0, 10, 20, sw, 40, 50, 60};
    DaylightBuild out;
    const char *e = build_daylight(w.st, store_interner(w.st), w.ref, b, z, 1, w.ground, p, stations, fit, out);
    UT_CHECK(e == nullptr);
    if (e) {
      fprintf(stderr, "%s\n", e);
    }
    UT_CHECK(out.cross.size() == 7 && out.cross[3].none() && !out.cross[2].none());
    for (int i = 1; i < out.z_o.pieces.size(); i++) {
      UT_CHECK(out.z_o.continuity_at(i) >= 0 && out.b_o.continuity_at(i) >= 0);
    }
    /* a switch missing from the stations is refused */
    const double no_sw[] = {0, 10, 20, 40, 50, 60};
    DaylightBuild out2;
    UT_CHECK(build_daylight(w.st, store_interner(w.st), w.ref, b, z, 1, w.ground, p, no_sw, fit, out2) != nullptr);
  }
  /* two switches 1.5 apart: a run shorter than 2 steps */
  {
    World w;
    w.road(10, 50, 0, 60);
    w.terrain(5, 41, [&](double x, double y) { return 10 + 0.02 * (x - 40) * (x - 41.5) + 0.1 * (y - 55); });
    const HeightfieldView hv(&w.hf);
    const Fn1D b = Fn1D::constant(5.0, 0, 60), z = Fn1D::constant(10, 0, 60);
    const DaylightSide in{w.ref_eval.get(), &b, &z, 1, &hv};
    DaylightFit fit;
    UT_CHECK(fit_daylight(in, p, fit) != nullptr && fit.fail == DaylightFail::ShortRun);
    UT_CHECK(std::fabs(fit.fail_s - 30) < 1e-6);
  }
}

/* a curved road over rolling terrain: the certified tolerances hold; with
 * a sampled check looser than tol, the certification refines (rounds > 1) */
struct Pin {
  uint64_t roots, pieces, halvings; /* left, then right; roots 0: not pinned */
};

void test_certified(double tol, double fit_fraction, int want_rounds, const Pin *pin = nullptr)
{
  World w;
  w.road(20, 60, 1.0 / 150, 120);
  w.terrain(5, 41, [&](double x, double y) {
    return std::round((12 + 2 * std::sin(x / 19) * std::cos(y / 23) + 0.03 * y) * 64) / 64;
  });
  const HeightfieldView hv(&w.hf);
  DaylightParams p;
  p.tol = tol;
  p.fit_fraction = fit_fraction;
  for (int side : {1, -1}) {
    const Fn1D b = Fn1D::constant(6.0 * side, 0, 120), z = Fn1D::linear(13, 14, 0, 120);
    const DaylightSide in{w.ref_eval.get(), &b, &z, side, &hv};
    DaylightFit fit;
    const char *fe = fit_daylight(in, p, fit);
    UT_CHECK(fe == nullptr);
    if (fe) {
      fprintf(stderr, "fit: %s at %g\n", fe, fit.fail_s);
      continue;
    }
    std::vector<double> st;
    for (double s = 0; s < 120; s += 10) {
      st.push_back(s);
    }
    for (double sw : fit.switches) {
      st.push_back(sw);
    }
    st.push_back(120);
    std::sort(st.begin(), st.end());
    DaylightBuild out;
    const char *e = build_daylight(w.st, store_interner(w.st), w.ref, b, z, side, w.ground, p,
                                   std::span<const double>(st.data(), st.size()), fit, out);
    UT_CHECK(e == nullptr);
    if (e) {
      fprintf(stderr, "build: %s\n", e);
      continue;
    }
    auto carrier = curve3(w.st, out.carrier);
    auto slope = surface(w.st, out.slope);
    double worst = 0;
    int zero_fails = 0;
    for (size_t i = 0; i + 1 < st.size(); i++) {
      const double tol = out.edge_tol[int(i)];
      int ex;
      UT_CHECK(tol <= p.tol && tol >= out.edge_bound[int(i)] && std::frexp(tol, &ex) == 0.5);
      for (int k = 0; k <= 200; k++) {
        const double s = st[i] + (st[i + 1] - st[i]) * k / 200;
        Vec<3> x;
        carrier->eval(s, 0, &x, Side::Above);
        const double gg = std::fabs(x[2] - hv.height(x[0], x[1]));
        Vec<3> q;
        slope->eval(s, out.b_o.eval(s), 0, &q);
        const double gs = std::sqrt((x[0] - q[0]) * (x[0] - q[0]) + (x[1] - q[1]) * (x[1] - q[1]) + (x[2] - q[2]) * (x[2] - q[2]));
        UT_CHECK(gg <= tol && gs <= tol);
        worst = std::max(worst, std::max(gg, gs) / tol);
      }
      /* D6: with .e.tol = 0 the slope side doesn't certify at curve_tol */
      PcurveGeom pc;
      pc.eval = curve2(w.st, out.pcurve);
      pc.graph = w.st.try_get<Graph2Pool>(out.pcurve);
      pc.pe = pc.eval->eval_error();
      DeviationEdge de;
      de.carrier = carrier.get();
      zero_fails += !std::isfinite(deviation_bound(de, pc, *slope, 0, st[i], st[i + 1], 0x1p-30));
    }
    UT_CHECK(zero_fails > 0);
    UT_CHECK(want_rounds == 1 ? out.rounds == 1 : out.rounds > 1);
    UT_CHECK(fit.work.end_pieces == 0); /* every switch ends exactly at 0 (zero_end) */
    if (pin) {
      /* the fit is deterministic: these move only with the algorithm */
      const Pin &q = pin[side > 0 ? 0 : 1];
      UT_CHECK(fit.work.roots == q.roots && fit.work.pieces == q.pieces && fit.work.halvings == q.halvings);
    }
    printf("tol %g, side %+d: %d switches, %llu roots, %llu pieces, %llu halvings, %d rounds, worst seen / .e.tol %.3g, "
           "%d of %d edges fail at .e.tol 0\n",
           tol, side, int(fit.switches.size()), (unsigned long long)fit.work.roots, (unsigned long long)fit.work.pieces,
           (unsigned long long)fit.work.halvings, out.rounds, worst, zero_fails, int(st.size() - 1));
  }
}

} // namespace

int main()
{
  test_planar();
  test_failures();
  test_switches();
  const Pin coarse[2] = {{32, 32, 0}, {32, 32, 0}}, fine[2] = {{84, 84, 52}, {91, 91, 59}};
  test_certified(0x1p-6, 0.25, 1, coarse);
  test_certified(0x1p-14, 0.25, 1, fine);
  test_certified(0x1p-14, 4.0, 2);
  return ut_test_end();
}
