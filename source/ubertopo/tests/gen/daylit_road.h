#pragma once

/* The daylit-road acceptance generator (plan P4c §6): the definition and the
 * plan, in double metres. daylit_road_place.h builds the model from them.
 *
 * The tile: 2 km x 2 km of heightfield, 401 x 401 samples at 5 m, from a
 * fixed smooth function rounded to 2^-4 m, with grades under 12 %. Terrain
 * faces are 40 x 40 blocks of 50 m with drape3 edges.
 *
 * The road: from (0, 1000) heading east, line, clothoid, 300 m arc,
 * clothoid, line, then the mirrored S back to heading 0; trimmed so its
 * centre line ends at x = 1999.5 (D7). The cross-section is two 3.5 m lanes
 * and two 2 m shoulders with a -2 % crown. The profile follows the terrain
 * under the centre line plus 7 sin(2 pi s / 520) - 1 m, so the slopes
 * alternate between fills up to about 6 m and cuts up to about 8 m.
 *
 * The plan (plan_daylit) decides everything once, in metres:
 *  - both sides' daylight fits (fit_daylight), failing on any station;
 *  - the stations: 50 m steps, the road's breaks and both sides' switches
 *    (a switch within 1 m of a step station replaces it; the two sides'
 *    switches may be as close as 0.1 m), plus a midpoint
 *    in any switch-to-switch run that would have no station inside, so no
 *    slope face is a two-edge lens;
 *  - the certified fits and each daylight edge's .e.tol (build_daylight on
 *    a metre store);
 *  - the pinch check: at each switch, atan |d'| on both sides is at least
 *    4 times the chord rotation sqrt(2 kappa skeleton_tol) of the hinge and
 *    daylight curves near it;
 *  - the kill set: the blocks meeting the footprint between the daylight
 *    lines grown by 10 m, closed as P4b's is, which leaves a band from the
 *    west edge to the east edge between a north and a south part. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "road_terrain.h"
#include "ubertopo/curves/daylight.h"
#include "ubertopo/curves/heightfield.h"
#include "ubertopo/gen/road/daylight_build.h"

namespace ubertopo::test::gen::dr {

namespace util = litestl::util;
namespace attr = litestl::attr;
using attr::PoolRef;
using ident::PersistentId;
using rt::MFn;

inline constexpr int kBlocks = 40;        /* per side, as rt::kCells */
inline constexpr double kBlock = 50;      /* m */
inline constexpr double kH = 5;           /* m: the sample spacing */
inline constexpr int kSamples = 401;      /* per side */
inline constexpr double kTile = 2000;     /* m */
inline constexpr double kEastX = 1999.5;  /* m: the centre line's end */
inline constexpr double kStationStep = 50;
inline constexpr double kStationSnap = 1;
inline constexpr double kMinSwitchGap = 0.1; /* m: two switches (one per side) at least this far apart */
inline constexpr double kBuffer = 10;     /* m beyond the daylight lines */
inline constexpr int kMaxEdgeTolLog2 = -4; /* m */
inline constexpr int kDaylightTolLog2 = -6; /* m */
inline constexpr double kPinchFactor = 4;
using rt::kLatticeQuantumLog2;
using rt::kSkeletonTolLog2;
using rt::scale_log2;

static_assert(kBlocks == rt::kCells && kBlock == rt::kCell, "the kill set reuses rt's block grid");

/* ---- the terrain -------------------------------------------------------- */

/** The smooth function, in metres (grades: 15/300 + 6/130 + 0.02 < 0.12). */
inline double terrain_fn(double x, double y)
{
  return 100 + 15 * std::sin(x / 300 + 0.3) * std::cos(y / 350 - 0.2) + 6 * std::sin(x / 130 + 1.1) * std::sin(y / 170 + 0.4) +
         0.02 * x;
}

/** Sample (i, j) in sixteenths of a metre. */
inline int64_t terrain_h16(int i, int j)
{
  return int64_t(std::llround(terrain_fn(i * kH, j * kH) * 16));
}

/** The heightfield in frame units (u = 2^ul2 per metre): exact. */
inline curves::Heightfield heightfield(int ul2)
{
  util::Vector<double> z;
  for (int j = 0; j < kSamples; j++) {
    for (int i = 0; i < kSamples; i++) {
      z.append(std::ldexp(double(terrain_h16(i, j)), ul2 - 4));
    }
  }
  curves::Heightfield d;
  curves::Heightfield::make(0, 0, std::ldexp(kH, ul2), kSamples, kSamples, z, d);
  return d;
}

inline PersistentId root_id()
{
  return ident::derive_generator(PersistentId{}, "daylit_road");
}

/* ---- the road ----------------------------------------------------------- */

inline constexpr double kArcKappa = 0x1p-11; /* 1/2048 m */
inline constexpr double kClothoid = 128, kArc = 300;
inline constexpr double kLine1 = 300, kLine2 = 200, kLine3 = 600; /* the last is trimmed */

/** The alignment alone (x0, y0, th0, segments), with length the Cesaro
 * length; the trimmed station range is set by road_def. */
inline rt::RoadDef alignment_def()
{
  rt::RoadDef d;
  d.x0 = 0;
  d.y0 = 1000;
  d.th0 = 0;
  const double k = kArcKappa, lc = kClothoid;
  d.segs = {{kLine1, {0.0}},    {lc, {0.0, k / lc}},   {kArc, {k}},  {lc, {k, -k / lc}}, {kLine2, {0.0}},
            {lc, {0.0, -k / lc}}, {kArc, {-k}}, {lc, {-k, k / lc}}, {kLine3, {0.0}}};
  d.length = 0;
  for (const auto &s : d.segs) {
    d.length += s.first;
  }
  return d;
}

/** A Hermite piece from value a0 (exactly) to d1 with slopes m0, m1. */
inline std::vector<double> hermite_m(double a0, double d1, double m0, double m1, double h)
{
  const double del = (d1 - a0) / h;
  return {a0, m0, (3 * del - 2 * m0 - m1) / h, (m0 + m1 - 2 * del) / (h * h)};
}

/** The value at the end of a metre piece, as Fn1D::eval computes it. */
inline double mpiece_end(const std::vector<double> &c, double s0, double s1)
{
  MFn f{{s0, s1}, {c}};
  curves::Fn1D g;
  if (rt::frame_fn(f, 0, 1, g)) {
    return NAN;
  }
  return g.eval(s1, 0, curves::Side::Below);
}

/** The road: the alignment trimmed at x = kEastX, the profile from the
 * terrain under the centre line (Hermite pieces every 50 m, chained), the
 * cross-section. nullptr on success. */
/** Edit E2's re-profile: the profile target raised by up to @c bump m over
 * [at, at + len], with a sin^2 window (smooth, so the fit stays as it is
 * elsewhere). */
struct PlanOptions {
  double bump = 0, at = 0, len = 300;
};

inline const char *road_def(rt::RoadDef &d, const PlanOptions &opt = {})
{
  using namespace curves;
  d = alignment_def();
  attr::PoolStore st;
  register_pools(st);
  util::Vector<CesaroSegment, 4> segs;
  for (const auto &[len, kappa] : d.segs) {
    segs.append({len, rt::frame_poly(kappa, 0, -1)});
  }
  Cesaro2 c;
  if (const char *e = Cesaro2::make(d.x0, d.y0, d.th0, segs, c)) {
    return e;
  }
  const PoolRef ref = st.intern<Cesaro2Pool>(pool_id(cesaro2_kind()), std::move(c));
  const auto rc = curve2(st, ref);
  /* the station where the centre line reaches kEastX, rounded down to 2^-4 m */
  double lo = 0, hi = d.length;
  for (int i = 0; i < 80; i++) {
    const double m = 0.5 * (lo + hi);
    Vec<2> p;
    rc->eval(m, 0, &p);
    (p[0] <= kEastX ? lo : hi) = m;
  }
  const double L = std::floor(lo * 16) / 16;
  Vec<2> pe;
  rc->eval(L, 0, &pe);
  if (!(pe[0] <= kEastX && pe[0] > kEastX - 1)) {
    return "road_def: the trim missed the east edge";
  }
  /* the profile */
  const Heightfield hf = heightfield(0);
  const HeightfieldView hv(&hf);
  auto target = [&](double s) {
    Vec<2> p;
    rc->eval(s, 0, &p);
    double z = hv.height(p[0], p[1]) + 7 * std::sin(6.283185307179586 * s / 520) - 1;
    if (opt.bump != 0 && s > opt.at && s < opt.at + opt.len) {
      const double w = std::sin(3.141592653589793 * (s - opt.at) / opt.len);
      z += opt.bump * w * w;
    }
    return z;
  };
  std::vector<double> br;
  for (double s = 0; s < L; s += kStationStep) {
    br.push_back(s);
  }
  if (L - br.back() < 10) {
    br.back() = L; /* no sliver piece at the end */
  }
  else {
    br.push_back(L);
  }
  d.z.breaks = br;
  d.z.pieces.clear();
  double a0 = target(0);
  for (size_t i = 0; i + 1 < br.size(); i++) {
    const double s0 = br[i], s1 = br[i + 1], h = s1 - s0, e = 0.5;
    const double m0 = (target(s0 + e) - target(s0 - e)) / (2 * e), m1 = (target(s1 + e) - target(s1 - e)) / (2 * e);
    std::vector<double> p = hermite_m(a0, target(s1), m0, m1, h);
    d.z.pieces.push_back(p);
    a0 = mpiece_end(p, s0, s1);
  }
  d.length = L;
  const MFn fall = rt::mconstant(-0.02, 0, L);
  d.left = {{rt::mconstant(3.5, 0, L), fall}, {rt::mconstant(2, 0, L), fall}};
  d.right = {{rt::mconstant(3.5, 0, L), fall}, {rt::mconstant(2, 0, L), fall}};
  /* every break: the clothoid ends and the profile's */
  std::vector<double> all = {0, L};
  double s = 0;
  for (const auto &sg : d.segs) {
    s += sg.first;
    if (s < L) {
      all.push_back(s);
    }
  }
  all.insert(all.end(), br.begin(), br.end());
  std::sort(all.begin(), all.end());
  all.erase(std::unique(all.begin(), all.end()), all.end());
  d.breaks = all;
  return nullptr;
}

/* ---- the plan ------------------------------------------------------------ */

/** Side index 0 is the right (sigma -1, border 0), 1 the left (sigma +1, the
 * last border). */
inline int sigma_of(int side)
{
  return side == 0 ? -1 : 1;
}

struct Plan {
  rt::RoadDef def;
  std::vector<double> stations;  /* metres */
  curves::DaylightFit fit[2];    /* certified, metres */
  std::vector<double> edge_tol[2];
  std::vector<uint8_t> killed;   /* [j * kBlocks + i] */
  int n_killed = 0;
  /* reported */
  int rounds[2] = {0, 0};
  double max_fill = 0, max_cut = 0, min_pinch_ratio = INFINITY;
  double min_pinch_at = 0, min_pinch_kappa = 0, min_pinch_angle = 0;
};

inline curves::DaylightParams daylight_params(int ul2)
{
  curves::DaylightParams p;
  p.d_max = std::ldexp(40.0, ul2);
  p.step = std::ldexp(1.0, ul2);
  p.tol = std::ldexp(1.0, kDaylightTolLog2 + ul2);
  return p;
}

namespace plan_detail {

using P2 = litestl::math::double2;

/* the largest xy curvature of a 3D carrier over [a, b] (sampled) */
inline double max_kappa(const curves::Curve3 &c, double a, double b)
{
  double k = 0;
  for (int i = 0; i <= 64; i++) {
    const double s = a + (b - a) * i / 64;
    curves::Vec<3> d[3];
    c.eval(s, 2, d);
    const double vx = d[1][0], vy = d[1][1], ax = d[2][0], ay = d[2][1];
    const double v2 = vx * vx + vy * vy;
    k = std::max(k, std::fabs(vx * ay - vy * ax) / (v2 * std::sqrt(v2)));
  }
  return k;
}

} // namespace plan_detail

/** Decides the plan (see the header comment). nullptr on success. */
inline const char *plan_daylit(Plan &plan, const PlanOptions &opt = {})
{
  using namespace curves;
  using namespace plan_detail;
  if (const char *e = road_def(plan.def, opt)) {
    return e;
  }
  const rt::RoadDef &d = plan.def;
  attr::PoolStore st;
  register_pools(st);
  PoolRef ref;
  RoadBuild rb;
  if (const char *e = rt::build_road_def(st, store_interner(st), d, 0, ref, rb)) {
    return e;
  }
  const PoolRef ground = st.intern<HeightfieldPool>(pool_id(heightfield_kind()), heightfield(0));
  const Heightfield *hf = st.try_get<HeightfieldPool>(ground);
  const HeightfieldView hv(hf);
  const auto ref_eval = curve2(st, ref);
  const DaylightParams p = daylight_params(0);
  const int nb = int(rb.borders.size());
  /* 1. the fits */
  for (int side = 0; side < 2; side++) {
    const int hk = side == 0 ? 0 : nb - 1;
    const DaylightSide in{ref_eval.get(), &rb.borders[hk], &rb.heights[hk], sigma_of(side), &hv};
    if (const char *e = fit_daylight(in, p, plan.fit[side])) {
      (void)e;
      static thread_local char msg[160];
      snprintf(msg, sizeof msg, "daylight side %d: %s at s = %g", side, daylight_fail_name(plan.fit[side].fail),
               plan.fit[side].fail_s);
      return msg;
    }
    for (int k = 0; k <= 2000; k++) {
      const double s = d.length * k / 2000, delta = daylight_delta(in, s);
      plan.max_fill = std::max(plan.max_fill, delta);
      plan.max_cut = std::max(plan.max_cut, -delta);
    }
  }
  /* 2. the stations */
  {
    std::vector<double> sw;
    for (int side = 0; side < 2; side++) {
      for (double x : plan.fit[side].switches) {
        sw.push_back(x);
      }
    }
    std::sort(sw.begin(), sw.end());
    std::vector<double> stn;
    for (double s = 0; s < d.length; s += kStationStep) {
      bool replaced = false;
      for (double x : sw) {
        replaced = replaced || std::fabs(x - s) < kStationSnap;
      }
      if (!replaced) {
        stn.push_back(s);
      }
    }
    stn.insert(stn.end(), d.breaks.begin(), d.breaks.end());
    stn.insert(stn.end(), sw.begin(), sw.end());
    std::sort(stn.begin(), stn.end());
    stn.erase(std::unique(stn.begin(), stn.end()), stn.end());
    /* a switch-to-switch run with no station inside gets its midpoint */
    for (int side = 0; side < 2; side++) {
      const auto &ws = plan.fit[side].switches;
      for (int i = 0; i + 1 < ws.size(); i++) {
        bool inside = false;
        for (double s : stn) {
          inside = inside || (s > ws[i] && s < ws[i + 1]);
        }
        if (!inside) {
          stn.push_back(ws[i] + 0.5 * (ws[i + 1] - ws[i]));
        }
      }
    }
    std::sort(stn.begin(), stn.end());
    auto is_switch = [&](double x) { return std::find(sw.begin(), sw.end(), x) != sw.end(); };
    for (size_t i = 1; i < stn.size(); i++) {
      /* the two sides' switches may lie close together (terrain level
       * across the road): a short station interval, not a sliver */
      const bool both = is_switch(stn[i - 1]) && is_switch(stn[i]);
      if (stn[i] - stn[i - 1] < (both ? kMinSwitchGap : kStationSnap)) {
        static thread_local char msg[160];
        snprintf(msg, sizeof msg, "plan: stations %.4f and %.4f are closer than 1 m (a switch near a break)",
                 stn[i - 1], stn[i]);
        return msg;
      }
    }
    /* the last step station may lie within 1 m of the end */
    plan.stations = stn;
  }
  /* 3. certify on the final stations */
  util::Vector<Fn1D, 2> outer[2];
  for (int side = 0; side < 2; side++) {
    const int hk = side == 0 ? 0 : nb - 1;
    DaylightBuild out;
    const char *e = build_daylight(st, store_interner(st), ref, rb.borders[hk], rb.heights[hk], sigma_of(side),
                                   ground, p, std::span<const double>(plan.stations.data(), plan.stations.size()),
                                   plan.fit[side], out);
    if (e) {
      return e;
    }
    plan.rounds[side] = out.rounds;
    plan.edge_tol[side].assign(out.edge_tol.begin(), out.edge_tol.end());
    outer[side].append(out.b_o);
    /* 4. the pinch check */
    const auto hinge = curve3(st, rb.carriers[hk]), day = curve3(st, out.carrier);
    const double tsk = std::ldexp(1.0, kSkeletonTolLog2);
    for (double s : plan.fit[side].switches) {
      const double a = std::max(0.0, s - 20), b = std::min(d.length, s + 20);
      const double kap = std::max(max_kappa(*hinge, a, b), max_kappa(*day, a, b));
      const double rot = std::sqrt(2 * kap * tsk);
      for (Side sd : {Side::Below, Side::Above}) {
        /* from below, just short of the switch: should the fit have used
         * its fallback end piece (a few ulps long, daylight.h), the slope
         * read is that of the Hermite piece before it */
        const double at = sd == Side::Below ? s - 1e-9 * std::max(1.0, std::fabs(s)) : s;
        const double ang = std::atan(std::fabs(plan.fit[side].d.eval(at, 1, sd)));
        const double r = rot > 0 ? ang / rot : INFINITY;
        if (r < plan.min_pinch_ratio) {
          plan.min_pinch_ratio = r;
          plan.min_pinch_at = s;
          plan.min_pinch_kappa = kap;
          plan.min_pinch_angle = ang;
        }
      }
    }
  }
  if (!(plan.min_pinch_ratio >= kPinchFactor)) {
    static thread_local char msg[200];
    snprintf(msg, sizeof msg, "plan: the pinch at s = %.4f has angle %.4g, %.3g times the chord rotation (kappa %.3g)",
             plan.min_pinch_at, plan.min_pinch_angle, plan.min_pinch_ratio, plan.min_pinch_kappa);
    return msg;
  }
  /* 5. the kill set */
  {
    using rt::plan_detail::offset_points;
    Fn1D lft, rgt;
    if (const char *e = Fn1D::add(outer[1][0], Fn1D::constant(kBuffer, 0, d.length), lft)) {
      return e;
    }
    if (const char *e = Fn1D::add(outer[0][0], Fn1D::constant(-kBuffer, 0, d.length), rgt)) {
      return e;
    }
    std::vector<P2> rp, lp;
    if (const char *e = offset_points(st, ref, rgt, rp)) {
      return e;
    }
    if (const char *e = offset_points(st, ref, lft, lp)) {
      return e;
    }
    /* past both tile edges */
    std::vector<P2> poly;
    poly.push_back(P2(rp.front()[0] - 2 * kBuffer, rp.front()[1]));
    poly.insert(poly.end(), rp.begin(), rp.end());
    poly.push_back(P2(rp.back()[0] + 2 * kBuffer, rp.back()[1]));
    poly.push_back(P2(lp.back()[0] + 2 * kBuffer, lp.back()[1]));
    poly.insert(poly.end(), lp.rbegin(), lp.rend());
    poly.push_back(P2(lp.front()[0] - 2 * kBuffer, lp.front()[1]));
    auto &K = plan.killed;
    K.assign(kBlocks * kBlocks, 0);
    for (int j = 0; j < kBlocks; j++) {
      for (int i = 0; i < kBlocks; i++) {
        K[j * kBlocks + i] = rt::plan_detail::cell_meets(poly, i, j);
      }
    }
    auto at = [&](int i, int j) { return i >= 0 && j >= 0 && i < kBlocks && j < kBlocks && K[j * kBlocks + i]; };
    for (bool changed = true; changed;) {
      changed = false;
      /* kept blocks reach the north or the south tile edge, not both */
      std::vector<uint8_t> part(kBlocks * kBlocks, 0); /* 1 south, 2 north */
      for (int which = 1; which <= 2; which++) {
        std::vector<std::array<int, 2>> stack;
        const int j0 = which == 1 ? 0 : kBlocks - 1;
        for (int i = 0; i < kBlocks; i++) {
          if (!at(i, j0)) {
            part[j0 * kBlocks + i] |= uint8_t(which);
            stack.push_back({i, j0});
          }
        }
        while (!stack.empty()) {
          const auto [i, j] = stack.back();
          stack.pop_back();
          for (const auto &[di, dj] : {std::array<int, 2>{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            const int a = i + di, b = j + dj;
            if (a >= 0 && b >= 0 && a < kBlocks && b < kBlocks && !at(a, b) && !(part[b * kBlocks + a] & which)) {
              part[b * kBlocks + a] |= uint8_t(which);
              stack.push_back({a, b});
            }
          }
        }
      }
      for (int c = 0; c < kBlocks * kBlocks; c++) {
        if (part[c] == 3) {
          return "plan: the band doesn't separate north from south";
        }
        if (!K[c] && part[c] == 0) {
          K[c] = 1;
          changed = true;
        }
      }
      for (int j = 1; j < kBlocks; j++) {
        for (int i = 1; i < kBlocks; i++) {
          const bool a = at(i - 1, j - 1), b = at(i, j - 1), c = at(i - 1, j), e = at(i, j);
          if ((a && e && !b && !c) || (b && c && !a && !e)) {
            K[(j - 1) * kBlocks + (a ? i : i - 1)] = 1;
            changed = true;
          }
        }
      }
    }
    plan.n_killed = 0;
    for (int c = 0; c < kBlocks * kBlocks; c++) {
      plan.n_killed += K[c];
    }
    /* every column killed in one run of rows, with kept blocks above and below */
    for (int i = 0; i < kBlocks; i++) {
      int runs = 0;
      for (int j = 0; j < kBlocks; j++) {
        runs += at(i, j) && !at(i, j - 1);
      }
      if (runs != 1 || at(i, 0) || at(i, kBlocks - 1)) {
        return "plan: a column of the band isn't one run inside the tile";
      }
    }
  }
  return nullptr;
}

} // namespace ubertopo::test::gen::dr
