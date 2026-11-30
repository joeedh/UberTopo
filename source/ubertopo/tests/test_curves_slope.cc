/* slope3, the cut and fill slopes (plan P4c W2d, §3.3, D5, §7):
 *  - the hinge: S(s, b_h(s)) equals road3's outer border point bit for bit
 *    (up to the sign of zero), on both sides, at every station and break,
 *    both sides of a cut/fill switch;
 *  - the white-box terms: xy is road3's expression (bitwise equal at any t),
 *    z and its partials against double-double from the same Fn1D data,
 *    within their certified terms;
 *  - derivative bounds against dense samples; domain_v; special_u reports
 *    the switches (continuity 0), and Side picks g's side there;
 *  - refusals: non-constant or too steep g, domains, side, reach, folds,
 *    hinge jumps; canonical reads; structural_edge; registration.
 * Finiteness is checked before any comparison (a NaN passes every <=). */

#include <bit>
#include <cmath>
#include <cstdio>
#include <vector>

#include "support/hf_oracle.h"
#include "support/road_fixtures.h"
#include "ubertopo/curves/alignment.h"
#include "ubertopo/curves/cesaro.h"
#include "ubertopo/curves/offset.h"
#include "ubertopo/curves/road.h"
#include "ubertopo/curves/slope.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::curves;
using test::FnData;
using test::RoadFixture;
using test::hf::DD;
using test::hf::val;

namespace {

Fn1D to_fn(const FnData &d)
{
  util::Vector<double, 2> br;
  for (double b : d.breaks) {
    br.append(b);
  }
  util::Vector<Poly, 1> ps;
  for (const auto &p : d.pieces) {
    ps.append(Poly::exact(p.data(), int(p.size())));
  }
  Fn1D f;
  UT_CHECK(Fn1D::make(br, ps, f) == nullptr);
  return f;
}

/* f's k-th derivative at s in double-double from the same data; at a break,
 * side picks the piece */
DD fn_dd(const FnData &f, double s, int k, Side side)
{
  size_t i = 0;
  while (i + 2 < f.breaks.size() && (side == Side::Above ? s >= f.breaks[i + 1] : s > f.breaks[i + 1])) {
    i++;
  }
  const DD sig = DD{s} - DD{f.breaks[i]};
  const auto &p = f.pieces[i];
  DD v;
  for (int j = int(p.size()) - 1; j >= k; j--) {
    double c = p[size_t(j)];
    for (int m = 0; m < k; m++) {
      c *= double(j - m); /* small integers: exact */
    }
    v = v * sig + DD{c};
  }
  return v;
}

/* a switch from cut (+1/2) to fill (-1/3) at the middle of [s0, s1] */
FnData switch_g(double s0, double s1)
{
  const double mid = 0.5 * (s0 + s1);
  return {{s0, mid, s1}, {{0.5}, {-1.0 / 3}}};
}

struct Built {
  attr::PoolStore st;
  attr::PoolRef ref, road;
  util::Vector<Fn1D, 2> b, z;
  /* the two slopes: left on the last border, right on the first */
  attr::PoolRef slope[2];
  FnData hb[2], hz[2], g;
};

constexpr double kReach = 20;

bool build(const RoadFixture &f, Built &out)
{
  register_pools(out.st);
  util::Vector<CesaroSegment, 4> segs;
  for (auto &s : f.ref.segs) {
    segs.append({s[0], Poly::exact({s[1], s[2], s[3], s[4]})});
  }
  Cesaro2 c;
  if (Cesaro2::make(f.ref.x0, f.ref.y0, f.ref.th0, segs, c)) {
    return false;
  }
  out.ref = out.st.intern<Cesaro2Pool>(pool_id(cesaro2_kind()), std::move(c));
  for (size_t i = 0; i < f.borders.size(); i++) {
    out.b.append(to_fn(f.borders[i]));
    out.z.append(to_fn(f.heights[i]));
  }
  Road3 d;
  if (const char *e = Road3::make(out.st, out.ref, out.b, out.z, d)) {
    fprintf(stderr, "%s: %s\n", f.name, e);
    return false;
  }
  out.road = out.st.intern<Road3Pool>(pool_id(road3_kind()), std::move(d));
  const size_t m = f.borders.size() - 1;
  out.g = switch_g(f.borders[0].breaks.front(), f.borders[0].breaks.back());
  for (int side = 0; side < 2; side++) {
    const size_t k = side == 0 ? m : 0;
    out.hb[side] = f.borders[k];
    out.hz[side] = f.heights[k];
    Slope3 sl;
    const char *e = Slope3::make(out.st, out.ref, out.b[int(k)], out.z[int(k)], to_fn(out.g), side == 0 ? 1 : -1,
                                 kReach, sl);
    if (e) {
      fprintf(stderr, "%s slope %d: %s\n", f.name, side, e);
      return false;
    }
    out.slope[side] = out.st.intern<Slope3Pool>(pool_id(slope3_kind()), std::move(sl));
  }
  return true;
}

bool finite3(const Vec<3> &v)
{
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

bool same_bits(double a, double b)
{
  return std::bit_cast<uint64_t>(a + 0.0) == std::bit_cast<uint64_t>(b + 0.0);
}

/* the stations to probe: the fixture's, every break of every function,
 * the domain's ends */
std::vector<double> probe_stations(const RoadFixture &f, const Built &b)
{
  std::vector<double> ss = f.stations;
  for (const FnData *fd : {&b.hb[0], &b.hz[0], &b.hb[1], &b.hz[1], &b.g}) {
    for (double x : fd->breaks) {
      ss.push_back(x);
    }
  }
  return ss;
}

/* S(s, b_h(s)) is road3's border point bit for bit */
void test_hinge_bits()
{
  int n = 0;
  for (const RoadFixture &f : test::road_fixtures()) {
    Built b;
    UT_CHECK(build(f, b));
    if (b.slope[0].none()) {
      continue;
    }
    auto road = surface(b.st, b.road);
    const int links = road->piece_count();
    for (int side = 0; side < 2; side++) {
      auto sl = surface(b.st, b.slope[side]);
      const Fn1D &B = b.b[side == 0 ? b.b.size() - 1 : 0];
      for (double s : probe_stations(f, b)) {
        for (Side su : {Side::Below, Side::Above}) {
          const double t = B.eval(s, 0, su);
          Vec<3> p[1], q[1];
          sl->eval(s, t, 0, p, su);
          road->eval_piece(s, t, 0, q, side == 0 ? links - 1 : 0, su);
          UT_CHECK(finite3(p[0]) && same_bits(p[0][0], q[0][0]) && same_bits(p[0][1], q[0][1]) &&
                   same_bits(p[0][2], q[0][2]));
          n++;
        }
      }
    }
  }
  printf("slope hinges: %d bitwise comparisons\n", n);
}

/* the white-box terms against double-double from the same data */
void test_terms()
{
  double worst = 0;
  int n = 0;
  for (const RoadFixture &f : test::road_fixtures()) {
    Built b;
    UT_CHECK(build(f, b));
    if (b.slope[0].none()) {
      continue;
    }
    auto road = surface(b.st, b.road);
    for (int side = 0; side < 2; side++) {
      detail::Slope3Terms T;
      UT_CHECK(detail::slope3_terms(b.st, b.slope[side], T));
      UT_CHECK(T.e0 >= T.xy + T.z && std::isfinite(T.e1) && std::isfinite(T.e2));
      auto sl = surface(b.st, b.slope[side]);
      const double sigma = side == 0 ? 1 : -1;
      for (double s : probe_stations(f, b)) {
        for (Side su : {Side::Below, Side::Above}) {
          for (double frac : {0.0, 0.125, 0.5, 0.875, 1.0}) {
            const Interval dv = sl->domain_v(s, su);
            const double t = dv.lo + frac * (dv.hi - dv.lo);
            Vec<3> p[6], q[6];
            sl->eval(s, t, 2, p, su);
            road->eval_piece(s, t, 2, q, 0, su);
            /* xy: road3's expression, bit for bit, in S and its partials */
            UT_CHECK(same_bits(p[0][0], q[0][0]) && same_bits(p[0][1], q[0][1]));
            UT_CHECK(same_bits(p[1][0], q[1][0]) && same_bits(p[1][1], q[1][1]));
            UT_CHECK(same_bits(p[2][0], q[2][0]) && same_bits(p[3][0], q[3][0]) && same_bits(p[4][1], q[4][1]));
            /* z and its partials */
            const DD bh = fn_dd(b.hb[side], s, 0, su), zh = fn_dd(b.hz[side], s, 0, su);
            const DD gs = DD{sigma} * fn_dd(b.g, s, 0, su);
            const double z = val(zh + gs * (DD{t} - bh));
            const double zs = val(fn_dd(b.hz[side], s, 1, su) - gs * fn_dd(b.hb[side], s, 1, su));
            const double zss = val(fn_dd(b.hz[side], s, 2, su) - gs * fn_dd(b.hb[side], s, 2, su));
            UT_CHECK(finite3(p[0]) && finite3(p[1]) && finite3(p[3]));
            UT_CHECK(std::fabs(p[0][2] - z) <= T.z);
            UT_CHECK(std::fabs(p[1][2] - zs) <= T.e1);
            UT_CHECK(std::fabs(p[2][2] - val(gs)) <= T.e1);
            UT_CHECK(std::fabs(p[3][2] - zss) <= T.e2);
            UT_CHECK(p[4][2] == 0 && p[5][0] == 0 && p[5][1] == 0 && p[5][2] == 0);
            if (T.z > 0) {
              worst = std::max(worst, std::fabs(p[0][2] - z) / T.z);
            }
            n++;
          }
        }
      }
    }
  }
  printf("slope terms: %d samples, worst z error / term %.3g\n", n, worst);
}

/* derivative bounds on dense samples between special stations; S_tt is 0 */
void test_deriv_bounds()
{
  for (const RoadFixture &f : test::road_fixtures()) {
    Built b;
    UT_CHECK(build(f, b));
    if (b.slope[0].none()) {
      continue;
    }
    for (int side = 0; side < 2; side++) {
      auto sl = surface(b.st, b.slope[side]);
      const Interval du = sl->domain_u();
      util::Vector<SpecialParam> sp;
      sl->special_u(du.lo, du.hi, sp);
      std::vector<double> cuts{du.lo};
      for (const SpecialParam &p : sp) {
        if (p.t > cuts.back()) {
          cuts.push_back(p.t);
        }
      }
      if (cuts.back() < du.hi) {
        cuts.push_back(du.hi);
      }
      for (size_t i = 0; i + 1 < cuts.size(); i++) {
        const double u0 = cuts[i], u1 = cuts[i + 1];
        const Interval v0 = sl->domain_v(u0, Side::Above), v1 = sl->domain_v(u1, Side::Below);
        const ParamBox box{{u0, u1}, {std::min(v0.lo, v1.lo), std::max(v0.hi, v1.hi)}};
        const int idx[5][2] = {{0, 0}, {1, 0}, {0, 1}, {2, 0}, {1, 1}};
        double bound[5];
        for (int q = 0; q < 5; q++) {
          bound[q] = sl->deriv_bound(box, idx[q][0], idx[q][1]);
          UT_CHECK(std::isfinite(bound[q]));
        }
        UT_CHECK(sl->deriv_bound(box, 0, 2) == 0);
        for (int a = 0; a <= 16; a++) {
          const double s = a == 16 ? u1 : u0 + (u1 - u0) * (a / 16.0);
          const Side su = a == 16 ? Side::Below : Side::Above;
          const Interval dv = sl->domain_v(s, su);
          for (int c = 0; c <= 4; c++) {
            const double t = dv.lo + (dv.hi - dv.lo) * (c / 4.0);
            Vec<3> p[6];
            sl->eval(s, t, 2, p, su);
            const int at[5] = {0, 1, 2, 3, 4};
            for (int q = 0; q < 5; q++) {
              const Vec<3> &v = p[at[q]];
              const double m = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
              const double e = sl->deriv_eval_error(idx[q][0] + idx[q][1]);
              UT_CHECK(m <= bound[q] + e);
            }
          }
        }
      }
    }
  }
}

/* a cut/fill switch: special_u reports it with continuity 0; Side picks g;
 * the hinge is the same from both sides */
void test_switch()
{
  const RoadFixture f = test::road_fixtures()[0];
  Built b;
  UT_CHECK(build(f, b));
  auto sl = surface(b.st, b.slope[0]);
  const double sw = b.g.breaks[1];
  util::Vector<SpecialParam> sp;
  sl->special_u(sw, sw, sp);
  UT_CHECK(sp.size() == 1 && sp[0].t == sw && sp[0].continuity == 0);
  const Interval dv = sl->domain_v(sw, Side::Above);
  Vec<3> lo[3], hi[3];
  sl->eval(sw, dv.hi, 1, lo, Side::Below);
  sl->eval(sw, dv.hi, 1, hi, Side::Above);
  UT_CHECK(lo[2][2] == 0.5 && hi[2][2] == -1.0 / 3); /* Z_t = sigma g */
  UT_CHECK(lo[0][2] - hi[0][2] > kReach * 0.8);     /* a cut above a fill */
  sl->eval(sw, dv.lo, 0, lo, Side::Below);
  sl->eval(sw, dv.lo, 0, hi, Side::Above);
  UT_CHECK(lo[0][2] == hi[0][2]); /* the hinge */
  /* domain_v: [b_h, b_h + R] on the left, [b_h - R, b_h] on the right */
  auto sr = surface(b.st, b.slope[1]);
  const Interval dr = sr->domain_v(50, Side::Above);
  UT_CHECK(dv.hi - dv.lo == kReach && dr.hi - dr.lo == kReach && dr.hi == b.b[0].eval(50));
}

void test_refusals()
{
  const RoadFixture f = test::road_fixtures()[2]; /* the right-hand arc */
  Built b;
  UT_CHECK(build(f, b));
  const Fn1D &B = b.b[b.b.size() - 1], &Z = b.z[b.z.size() - 1];
  const double lo = B.lo(), hi = B.hi();
  const Fn1D g = to_fn(b.g);
  Slope3 out;
  auto make = [&](const Fn1D &bb, const Fn1D &zz, const Fn1D &gg, int side, double R) {
    return Slope3::make(b.st, b.ref, bb, zz, gg, side, R, out);
  };
  UT_CHECK(make(B, Z, g, 1, kReach) == nullptr);
  UT_CHECK(make(B, Z, Fn1D::linear(0.1, 0.2, lo, hi), 1, kReach) != nullptr); /* g not constant */
  UT_CHECK(make(B, Z, Fn1D::constant(4.5, lo, hi), 1, kReach) != nullptr);    /* too steep */
  UT_CHECK(make(B, Z, Fn1D::constant(-4, lo, hi), 1, kReach) == nullptr);     /* the limit itself */
  UT_CHECK(make(B, Z, Fn1D::constant(0.5, lo, hi - 1), 1, kReach) != nullptr); /* domains differ */
  UT_CHECK(make(B, Z, g, 0, kReach) != nullptr);
  UT_CHECK(make(B, Z, g, 2, kReach) != nullptr);
  UT_CHECK(make(B, Z, g, 1, 0) != nullptr);
  UT_CHECK(make(B, Z, g, 1, -1) != nullptr);
  UT_CHECK(make(B, Z, g, 1, NAN) != nullptr);
  UT_CHECK(make(B, Z, g, 1, INFINITY) != nullptr);
  /* the arc has radius 128 and turns right: the left side (t > 0) never
   * folds, the right side folds past t = -128 */
  UT_CHECK(make(B, Z, g, 1, 500) == nullptr);
  const Fn1D &B0 = b.b[0], &Z0 = b.z[0];
  UT_CHECK(make(B0, Z0, g, -1, 100) == nullptr);
  UT_CHECK(make(B0, Z0, g, -1, 140) != nullptr);
  /* a hinge that jumps */
  {
    util::Vector<double, 2> br;
    br.append(lo);
    br.append(0.5 * (lo + hi));
    br.append(hi);
    util::Vector<Poly, 1> ps;
    ps.append(Poly::constant(3));
    ps.append(Poly::constant(4));
    Fn1D jb;
    UT_CHECK(Fn1D::make(br, ps, jb) == nullptr);
    UT_CHECK(make(jb, Z, g, 1, kReach) != nullptr);
  }
  /* a reference that is not a cesaro2, and none */
  UT_CHECK(Slope3::make(b.st, b.road, B, Z, g, 1, kReach, out) != nullptr);
  UT_CHECK(Slope3::make(b.st, attr::kNoRef, B, Z, g, 1, kReach, out) != nullptr);
}

template <typename T> bool round_trip(const T &v)
{
  io::ByteWriter w;
  v.write(w);
  io::ByteReader r(w.data(), w.size());
  T back;
  return T::read(r, back, {}) && back.equal(v) && r.remaining() == 0;
}

void test_io_and_structural()
{
  const RoadFixture f = test::road_fixtures()[1];
  Built b;
  UT_CHECK(build(f, b));
  const Slope3 &d = *b.st.try_get<Slope3Pool>(b.slope[0]);
  UT_CHECK(round_trip(d));
  for (int bad = 0; bad < 2; bad++) {
    Slope3 raw = d;
    if (bad == 0) {
      raw.side = 0;
    }
    else {
      raw.reach = -0.0;
    }
    io::ByteWriter w;
    raw.write(w);
    io::ByteReader r(w.data(), w.size());
    Slope3 back;
    UT_CHECK(!Slope3::read(r, back, {}));
  }
  /* the hinge carrier is structural; another height or offset is not */
  const SurfaceKindOps *ops = surface_kind_of(b.st, b.slope[0]);
  UT_CHECK(ops == slope3_kind().as_surface() && !ops->implicit_pcurves());
  auto carrier = [&](const Fn1D &w, const Fn1D &z) {
    Offset2 o;
    UT_CHECK(Offset2::make(b.st, b.ref, w, o) == nullptr);
    const attr::PoolRef orf = b.st.intern<Offset2Pool>(pool_id(offset2_kind()), std::move(o));
    Alignment3 a;
    UT_CHECK(Alignment3::make(b.st, orf, z, a) == nullptr);
    return b.st.intern<Alignment3Pool>(pool_id(alignment3_kind()), std::move(a));
  };
  const Fn1D hb = d.hinge_b, hz = d.hinge_z;
  const attr::PoolRef hinge = carrier(hb, hz);
  const attr::PoolRef inner = carrier(b.b[1], b.z[1]);
  UT_CHECK(ops->structural_edge(b.st, b.slope[0], hinge, &hb, 0));
  UT_CHECK(!ops->structural_edge(b.st, b.slope[0], hinge, nullptr, 0));
  UT_CHECK(!ops->structural_edge(b.st, b.slope[0], inner, &b.b[1], 0));
  UT_CHECK(!ops->structural_edge(b.st, b.slope[1], hinge, &hb, 0)); /* the other side's slope */
}

void test_registration()
{
  UT_CHECK(pool_id(slope3_kind()) == 12); /* appended after drape3 */
  const RoadFixture f = test::road_fixtures()[0];
  Built b;
  UT_CHECK(build(f, b));
  UT_CHECK(surface_kind_of(b.st, b.slope[0]) == slope3_kind().as_surface() && curve_dim(b.st, b.slope[0]) == 0);
  auto sl = surface(b.st, b.slope[0]);
  UT_CHECK(sl.get() != nullptr && sl->piece_count() == 1 && sl->piece_border(0) == nullptr);
  UT_CHECK(sl->domain_u().lo == b.b[0].lo() && sl->domain_u().hi == b.b[0].hi());
}

} // namespace

int main()
{
  test_registration();
  test_hinge_bits();
  test_terms();
  test_deriv_bounds();
  test_switch();
  test_refusals();
  test_io_and_structural();
  return ut_test_end();
}
