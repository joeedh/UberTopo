#pragma once

/* The daylight builder (plan P4c §4): a helper for generators, the
 * counterpart of build_road, for one side of a road.
 *
 * From a fit (fit_daylight) and the corridor's final stations it interns:
 *  - the side's slope3, sharing the hinge border's Fn1Ds, with the fit's g
 *    and reach d_max;
 *  - the daylight carrier alignment3(offset2(reference, b_o), Z_o), with
 *    b_o = b_h + sigma d and Z_o = Z_h + g d (Fn1D::add and mul);
 *  - its pcurve on the slope, graph2(b_o);
 *  - per station, the cross edge's pcurve on the slope, segment2 from
 *    (s, b_h(s)) to (s, b_o(s)); NONE where d(s) = 0 (a switch: the pinch).
 * Then it certifies each daylight edge [stations[i], stations[i + 1]]
 * against the heightfield (its implicit pcurve, the carrier's xy) and the
 * slope (graph2) with curves::deviation_bound, the validator's own
 * function. Where an edge's bound exceeds tol, every fit piece under it is
 * halved, the side refitted (refit_daylight) and the carrier rebuilt, up to
 * a fixed number of rounds. The edge's .e.tol is its certified bound (the
 * larger side's) rounded up to a power of two, and at most tol.
 *
 * Every switch must be one of the stations (the generator adds them, so no
 * face spans one). Entries interned in a round that is then refitted are
 * left as orphans for a later collect. */

#include <cmath>
#include <cstdio>
#include <span>

#include "ubertopo/curves/alignment.h"
#include "ubertopo/curves/daylight.h"
#include "ubertopo/curves/deviation.h"
#include "ubertopo/curves/offset.h"
#include "ubertopo/curves/pcurve.h"
#include "ubertopo/gen/road/road_build.h"
#include "ubertopo/curves/slope.h"

namespace ubertopo::curves {

struct DaylightBuild {
  attr::PoolRef slope;                     /* slope3 */
  Fn1D b_o, z_o;                           /* the daylight border */
  attr::PoolRef offset, carrier, pcurve;   /* offset2(reference, b_o), alignment3, graph2(b_o) */
  util::Vector<attr::PoolRef> cross;       /* per station: segment2 on the slope, NONE at a pinch */
  util::Vector<double> edge_bound;         /* per daylight edge: max(ground, slope) certified bound */
  util::Vector<double> edge_tol;           /* per daylight edge: its .e.tol */
  int rounds = 0;                          /* certification rounds (1: no refit) */
  uint64_t certifications = 0;             /* deviation_bound calls */
};

namespace daylight_detail {

inline constexpr int kMaxRounds = 8;

/* the smallest power of two >= x (x > 0), else 0 */
inline double pow2_up(double x)
{
  if (!(x > 0)) {
    return 0;
  }
  int e;
  const double m = std::frexp(x, &e); /* x = m 2^e, 0.5 <= m < 1 */
  return m == 0.5 ? x : std::ldexp(1.0, e);
}

} // namespace daylight_detail

/** Builds one side (see the header comment). @p reference is the road's
 * reference cesaro2, (hinge_b, hinge_z) its outer border on this side,
 * @p ground the heightfield. @p fit is refined in place. nullptr on
 * success, else a reason. */
template <typename Intern>
const char *build_daylight(const attr::PoolStore &s,
                           Intern &&intern,
                           attr::PoolRef reference,
                           const Fn1D &hinge_b,
                           const Fn1D &hinge_z,
                           int side,
                           attr::PoolRef ground,
                           const DaylightParams &p,
                           std::span<const double> stations,
                           DaylightFit &fit,
                           DaylightBuild &out)
{
  using daylight_detail::pow2_up;
  out = DaylightBuild();
  const Heightfield *hf = s.try_get<HeightfieldPool>(ground);
  auto ref_eval = curve2(s, reference);
  if (!hf || !ref_eval) {
    return "build_daylight: the ground must be a heightfield and the reference a curve";
  }
  if (stations.size() < 2 || stations[0] != hinge_b.lo() || stations[stations.size() - 1] != hinge_b.hi()) {
    return "build_daylight: the stations must run over the hinge's whole domain";
  }
  for (const double sw : fit.switches) {
    bool found = false;
    for (const double st : stations) {
      found = found || st == sw;
    }
    if (!found) {
      return "build_daylight: every switch must be a station";
    }
  }
  const HeightfieldView hv(hf);
  const DaylightSide in{ref_eval.get(), &hinge_b, &hinge_z, side, &hv};

  /* the slope: g is fixed by the switches, so one entry for every round */
  {
    Slope3 sl;
    if (const char *e = Slope3::make(s, reference, hinge_b, hinge_z, fit.g, side, p.d_max, sl)) {
      return e;
    }
    out.slope = intern(slope3_kind(), sl);
    if (out.slope.none()) {
      return "build_daylight: interning the slope3 failed";
    }
  }
  const auto ground_ev = surface(s, ground);
  if (!ground_ev) {
    return "build_daylight: the heightfield has no evaluator";
  }
  const size_t E = stations.size() - 1;
  for (int round = 1;; round++) {
    out.rounds = round;
    /* the border */
    Fn1D gd;
    if (const char *e = Fn1D::add(hinge_b, side > 0 ? fit.d : road_detail::negated(fit.d), out.b_o)) {
      return e;
    }
    if (const char *e = Fn1D::mul(fit.g, fit.d, gd)) {
      return e;
    }
    if (const char *e = Fn1D::add(hinge_z, gd, out.z_o)) {
      return e;
    }
    Offset2 o;
    if (const char *e = Offset2::make(s, reference, out.b_o, o)) {
      return e;
    }
    out.offset = intern(offset2_kind(), o);
    if (out.offset.none()) {
      return "build_daylight: interning the offset failed";
    }
    Alignment3 al;
    if (const char *e = Alignment3::make(s, out.offset, out.z_o, al)) {
      return e;
    }
    Graph2 gr;
    if (const char *e = Graph2::make(out.b_o, gr)) {
      return e;
    }
    out.carrier = intern(alignment3_kind(), al);
    out.pcurve = intern(graph2_kind(), gr);
    if (out.carrier.none() || out.pcurve.none()) {
      return "build_daylight: interning the carrier or its pcurve failed";
    }
    /* certify every daylight edge on both surfaces */
    const auto slope_ev = surface(s, out.slope);
    auto carrier = curve3(s, out.carrier);
    if (!slope_ev || !carrier) {
      return "build_daylight: no evaluator for the slope or the carrier";
    }
    PcurveGeom on_slope;
    on_slope.eval = curve2(s, out.pcurve);
    on_slope.graph = s.try_get<Graph2Pool>(out.pcurve);
    on_slope.pe = on_slope.eval->eval_error();
    PcurveGeom on_ground;
    on_ground.eval = util::UniquePtr<Curve2>(
        litestl::alloc::New<XYOfCurve>("curves::XYOfCurve", curve3(s, out.carrier).release()));
    on_ground.implicit = true;
    on_ground.pe = on_ground.eval->eval_error();
    DeviationEdge de;
    de.carrier = carrier.get();
    out.edge_bound.clear();
    util::Vector<uint8_t> bad;
    bool any_bad = false;
    double bad_a = 0, bad_b = 0, bad_g = 0, bad_s = 0;
    for (size_t i = 0; i < E; i++) {
      const double a = stations[i], b = stations[i + 1];
      const double bg = deviation_bound(de, on_ground, *ground_ev, 0, a, b, p.tol);
      const double bs = deviation_bound(de, on_slope, *slope_ev, 0, a, b, p.tol);
      out.certifications += 2;
      const double m = std::max(bg, bs);
      out.edge_bound.append(m);
      bad.append(std::isfinite(m) ? 0 : 1);
      if (!any_bad && !std::isfinite(m)) {
        bad_a = a;
        bad_b = b;
        bad_g = bg;
        bad_s = bs;
      }
      any_bad = any_bad || !std::isfinite(m);
    }
    if (!any_bad) {
      break;
    }
    if (round >= daylight_detail::kMaxRounds) {
      static thread_local char msg[200];
      snprintf(msg, sizeof msg,
               "build_daylight: the edge [%.6g, %.6g] doesn't certify within tol after %d rounds (ground %g, slope %g)",
               bad_a, bad_b, round, bad_g, bad_s);
      return msg;
    }
    /* halve every fit piece under a bad edge, then refit */
    util::Vector<double> ks;
    const auto &kn = fit.knots;
    for (int j = 0; j < kn.size(); j++) {
      ks.append(kn[j]);
      if (j + 1 < kn.size()) {
        bool under = false;
        for (size_t i = 0; i < E && !under; i++) {
          under = bad[i] && kn[j] < stations[i + 1] && kn[j + 1] > stations[i];
        }
        const double mid = kn[j] + 0.5 * (kn[j + 1] - kn[j]);
        if (under && mid > kn[j] && mid < kn[j + 1]) {
          ks.append(mid);
        }
      }
    }
    if (const char *e = refit_daylight(in, p, ks, fit)) {
      return e;
    }
  }
  for (size_t i = 0; i < E; i++) {
    out.edge_tol.append(std::min(pow2_up(out.edge_bound[i]), p.tol));
  }
  /* the cross edges' pcurves on the slope */
  for (const double st : stations) {
    const double d = fit.d.eval(st);
    if (d == 0) {
      out.cross.append(attr::PoolRef());
      continue;
    }
    Segment2 sg;
    if (const char *e = Segment2::make(st, hinge_b.eval(st), st, out.b_o.eval(st), sg)) {
      return e;
    }
    const attr::PoolRef r = intern(segment2_kind(), sg);
    if (r.none()) {
      return "build_daylight: interning a cross pcurve failed";
    }
    out.cross.append(r);
  }
  return nullptr;
}

} // namespace ubertopo::curves
