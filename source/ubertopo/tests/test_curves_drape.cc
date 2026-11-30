/* The drape3 kind (plan P4c W2c, §3.2, §7):
 *  - certified eval_error and deriv_eval_error(1, 2) against a double-double
 *    oracle (the exact point a + t (b - a) is not a double), at random
 *    parameters, at every reported crossing from both sides and next to it;
 *  - deriv_bound(k <= 6) against the oracle between crossings, and +inf for
 *    k >= 2 across one;
 *  - the reported crossings: one per interior line crossed (merged where
 *    two meet at a grid vertex), each the largest double at or below its
 *    crossing;
 *  - segments along grid lines, through grid vertices, with ends on lines,
 *    reversed, inside one cell, on the domain's boundary;
 *  - flatten and approximate certify on drapes;
 *  - refusals, canonical reads, write/read round trips; registration. */

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <vector>

#include "support/hf_oracle.h"
#include "support/splitmix64.h"
#include "ubertopo/curves/approx.h"
#include "ubertopo/curves/drape.h"
#include "ubertopo/curves/heightfield.h"
#include "ubertopo/ident/id.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::curves;
using namespace ubertopo::test::hf;

namespace {

litestl::test::SplitMix64 rng(0x7d0a1e);
double unit()
{
  return double(rng.next() >> 11) * 0x1p-53;
}

constexpr double kBinom[7][7] = {
    {1, 0, 0, 0, 0, 0, 0},   {1, 1, 0, 0, 0, 0, 0},     {1, 2, 1, 0, 0, 0, 0},     {1, 3, 3, 1, 0, 0, 0},
    {1, 4, 6, 4, 1, 0, 0},   {1, 5, 10, 10, 5, 1, 0},   {1, 6, 15, 20, 15, 6, 1},
};

struct Field {
  attr::PoolStore s;
  attr::PoolRef ref;
  const Heightfield *f = nullptr;
};

void make_field(Field &F, uint32_t nx, uint32_t ny, double x0, double y0, double h, double zamp)
{
  register_pools(F.s);
  util::Vector<double> z;
  for (uint32_t j = 0; j < ny; j++) {
    for (uint32_t i = 0; i < nx; i++) {
      z.append(100 + zamp * (2 * unit() - 1));
    }
  }
  Heightfield d;
  UT_CHECK(Heightfield::make(x0, y0, h, nx, ny, z, d) == nullptr);
  F.ref = F.s.intern<HeightfieldPool>(pool_id(heightfield_kind()), std::move(d));
  F.f = F.s.try_get<HeightfieldPool>(F.ref);
}

attr::PoolRef make_drape(Field &F, double ax, double ay, double bx, double by)
{
  Drape3 d;
  const char *e = Drape3::make(F.s, F.ref, ax, ay, bx, by, d);
  UT_CHECK(e == nullptr);
  if (e) {
    fprintf(stderr, "drape make: %s\n", e);
    return attr::kNoRef;
  }
  return F.s.intern<Drape3Pool>(pool_id(drape3_kind()), Drape3(d));
}

/* ---- the oracle ---- */

struct ExactPoint {
  DD x, y;
};
ExactPoint point(const Drape3 &d, double t)
{
  const DD dx = DD{d.bx} - DD{d.ax}, dy = DD{d.by} - DD{d.ay};
  return {DD{d.ax} + DD{t} * dx, DD{d.ay} + DD{t} * dy};
}

/* the cell holding x on one axis; on a line, the side in the direction of
 * travel (dir: +1, -1, or 0 for a segment along the line) */
int oracle_cell(DD x, double o, double h, uint32_t n, int dir, Side side)
{
  auto diff = [&](double f) { return val(x - (DD{o} + DD{f} * DD{h})); };
  double f = std::floor(val((x - DD{o}) / DD{h}));
  for (int g = 0; g < 4; g++) {
    if (diff(f) < 0) {
      f -= 1;
    }
    else if (diff(f + 1) >= 0) {
      f += 1;
    }
  }
  const double tiny = 1e-25 * std::max(1.0, std::fabs(val(x)));
  if (std::fabs(diff(f)) <= tiny) {
    /* on line f: travelling up, Above is the cell starting there */
    if ((dir > 0 && side == Side::Below) || (dir < 0 && side == Side::Above)) {
      f -= 1;
    }
  }
  return int(std::clamp(f, 0.0, double(n - 2)));
}

/* r^(k)(t) of the certified curve C* (drape.h), k <= 6: at a reported
 * crossing with Side::Above, the cell after it (the cell of the next
 * double's point), its polynomial at p(t) */
void oracle(const Heightfield &F, const Drape3 &d, double t, Side side, int kmax, Vec<3> *out,
            bool at_crossing = false)
{
  const ExactPoint p = point(d, t);
  const ExactPoint pc = at_crossing && side == Side::Above ? point(d, std::nextafter(t, 2.0)) : p;
  const DD dx = DD{d.bx} - DD{d.ax}, dy = DD{d.by} - DD{d.ay};
  const int sx = d.bx > d.ax ? 1 : d.bx < d.ax ? -1 : 0, sy = d.by > d.ay ? 1 : d.by < d.ay ? -1 : 0;
  const int ci = oracle_cell(pc.x, F.x0, F.h, F.nx, sx, side), cj = oracle_cell(pc.y, F.y0, F.h, F.ny, sy, side);
  for (int k = 0; k <= kmax; k++) {
    DD z;
    if (k == 0) {
      z = oracle_dd(F, ci, cj, p.x, p.y, 0, 0);
    }
    for (int i = std::max(0, k - 3); k > 0 && i <= std::min(k, 3); i++) {
      DD term = DD{kBinom[k][i]} * oracle_dd(F, ci, cj, p.x, p.y, i, k - i);
      for (int m = 0; m < i; m++) {
        term = term * dx;
      }
      for (int m = 0; m < k - i; m++) {
        term = term * dy;
      }
      z = z + term;
    }
    if (k == 0) {
      out[k] = Vec<3>(val(p.x), val(p.y), val(z));
    }
    else if (k == 1) {
      out[k] = Vec<3>(val(dx), val(dy), val(z));
    }
    else {
      out[k] = Vec<3>(0.0, 0.0, val(z));
    }
  }
}

double dist(const Vec<3> &a, const Vec<3> &b)
{
  const double x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}
double norm(const Vec<3> &a)
{
  return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}

double worst_err[3] = {0, 0, 0};
double worst_bound = 0;

bool is_crossing(const Curve3 &c, double t)
{
  util::Vector<SpecialParam> sp;
  c.special_params(t, t, sp);
  return sp.size() > 0;
}

void check_at(const Heightfield &F, const Drape3 &d, const Curve3 &c, double t, Side side)
{
  Vec<3> got[3], want[3];
  c.eval(t, 2, got, side);
  oracle(F, d, t, side, 2, want, is_crossing(c, t));
  for (int k = 0; k <= 2; k++) {
    const double e = dist(got[k], want[k]);
    const double b = c.deriv_eval_error(k);
    UT_CHECK(e <= b);
    if (!(e <= b)) {
      fprintf(stderr, "k=%d t=%.17g side=%d: |err| %.3e > %.3e\n", k, t, int(side), e, b);
    }
    if (b > 0) {
      worst_err[k] = std::max(worst_err[k], e / b);
    }
  }
}

/* the reported crossings against brute force: every crossed interior line
 * gives the largest double at or below its crossing */
void check_specials(const Heightfield &F, const Drape3 &d, const Curve3 &c)
{
  util::Vector<SpecialParam> sp;
  c.special_params(0, 1, sp);
  std::vector<double> want;
  auto axis = [&](double a, double b, double o, uint32_t n) {
    if (a == b) {
      return;
    }
    for (uint32_t f = 1; f + 1 < n; f++) {
      const DD L = DD{o} + DD{double(f)} * DD{F.h};
      const double sa = val(DD{a} - L), sb = val(DD{b} - L);
      if (!((sa < 0 && sb > 0) || (sa > 0 && sb < 0))) {
        continue;
      }
      /* the largest double at or below (L - a) / (b - a) */
      double t = val((L - DD{a}) / (DD{b} - DD{a}));
      auto past = [&](double tt) {
        const double x = val(DD{a} + DD{tt} * (DD{b} - DD{a}) - L);
        return b > a ? x > 0 : x < 0;
      };
      while (past(t)) {
        t = std::nextafter(t, 0.0);
      }
      while (!past(std::nextafter(t, 2.0))) {
        t = std::nextafter(t, 2.0);
      }
      want.push_back(t);
    }
  };
  axis(d.ax, d.bx, F.x0, F.nx);
  axis(d.ay, d.by, F.y0, F.ny);
  std::sort(want.begin(), want.end());
  want.erase(std::unique(want.begin(), want.end()), want.end());
  UT_CHECK(size_t(sp.size()) == want.size());
  for (int i = 0; i < sp.size() && size_t(i) < want.size(); i++) {
    UT_CHECK(sp[i].t == want[size_t(i)] && sp[i].continuity == 1);
  }
}

/* deriv_bound against the oracle on pieces between crossings (and inside
 * them), and +inf across a crossing for k >= 2 */
void check_bounds(const Heightfield &F, const Drape3 &d, const Curve3 &c)
{
  util::Vector<SpecialParam> sp;
  c.special_params(0, 1, sp);
  std::vector<double> cuts{0.0};
  for (const SpecialParam &p : sp) {
    if (p.t > cuts.back()) {
      cuts.push_back(p.t);
    }
  }
  if (cuts.back() < 1) {
    cuts.push_back(1.0);
  }
  for (size_t i = 0; i + 1 < cuts.size(); i++) {
    for (int sub = 0; sub < 2; sub++) {
      double t0 = cuts[i], t1 = cuts[i + 1];
      if (sub == 1) {
        const double w = t1 - t0;
        t0 += 0.25 * w;
        t1 -= 0.4 * w;
      }
      if (!(t1 > t0)) {
        continue;
      }
      for (int k = 0; k <= 6; k++) {
        const double b = c.deriv_bound(t0, t1, k);
        UT_CHECK(std::isfinite(b));
        for (int q = 0; q <= 16; q++) {
          const double t = q == 16 ? t1 : t0 + (t1 - t0) * (q / 16.0);
          const Side side = q == 0 ? Side::Above : q == 16 ? Side::Below : Side::Above;
          Vec<3> want[7];
          oracle(F, d, t, side, k, want, is_crossing(c, t));
          const double m = norm(want[k]);
          UT_CHECK(m <= b);
          if (!(m <= b)) {
            fprintf(stderr, "deriv_bound k=%d [%.17g, %.17g] t=%.17g: %.3e > %.3e\n", k, t0, t1, t, m, b);
          }
          if (b > 0 && k >= 2) {
            worst_bound = std::max(worst_bound, m / b);
          }
        }
      }
    }
  }
  if (cuts.size() >= 3) {
    /* across the first crossing */
    const double t0 = 0.5 * (cuts[0] + cuts[1]), t1 = 0.5 * (cuts[1] + cuts[2]);
    if (t0 < cuts[1] && cuts[1] < t1) {
      UT_CHECK(std::isfinite(c.deriv_bound(t0, t1, 1)));
      UT_CHECK(std::isinf(c.deriv_bound(t0, t1, 2)));
      UT_CHECK(std::isinf(c.deriv_bound(t0, t1, 6)));
    }
  }
}

/* every check on one segment */
void check_segment(Field &Fd, double ax, double ay, double bx, double by, int samples = 40)
{
  const attr::PoolRef r = make_drape(Fd, ax, ay, bx, by);
  if (r.none()) {
    return;
  }
  const Drape3 &d = *Fd.s.try_get<Drape3Pool>(r);
  const Heightfield &F = *Fd.f;
  auto c = curve3(Fd.s, r);
  UT_CHECK(c.get() != nullptr);
  if (!c) {
    return;
  }
  UT_CHECK(std::isfinite(c->eval_error()) && std::isfinite(c->deriv_eval_error(2)));
  check_specials(F, d, *c);
  for (int q = 0; q < samples; q++) {
    check_at(F, d, *c, unit(), Side::Above);
  }
  check_at(F, d, *c, 0, Side::Above);
  check_at(F, d, *c, 1, Side::Below);
  util::Vector<SpecialParam> sp;
  c->special_params(0, 1, sp);
  for (const SpecialParam &p : sp) {
    check_at(F, d, *c, p.t, Side::Below);
    check_at(F, d, *c, p.t, Side::Above);
    check_at(F, d, *c, std::nextafter(p.t, 0.0), Side::Above);
    check_at(F, d, *c, std::nextafter(p.t, 2.0), Side::Above);
  }
  check_bounds(F, d, *c);
}

/* ---- tests ---- */

void test_random_segments()
{
  for (int trial = 0; trial < 12; trial++) {
    Field F;
    const double h = trial % 3 == 0 ? 0.3 : trial % 3 == 1 ? 5.0 : 0.71;
    const double x0 = trial % 2 ? -37.25 : 1234.5, y0 = trial % 2 ? 802.1 : -9.75;
    const uint32_t nx = 6 + trial, ny = 9 + trial / 2;
    make_field(F, nx, ny, x0, y0, h, trial % 4 == 0 ? 0.01 : 20);
    const double W = (nx - 1) * h, Hh = (ny - 1) * h;
    for (int s = 0; s < 6; s++) {
      const double ax = x0 + W * unit(), ay = y0 + Hh * unit();
      const double bx = x0 + W * unit(), by = y0 + Hh * unit();
      check_segment(F, ax, ay, bx, by);
    }
  }
}

void test_special_segments()
{
  Field F;
  /* dyadic origin and spacing: lines and vertices are exact doubles */
  const double x0 = 10, y0 = -4, h = 0.5;
  make_field(F, 12, 10, x0, y0, h, 3);
  /* along grid line x = x0 + 3h, and along y = y0 + 2h, both directions */
  check_segment(F, x0 + 3 * h, y0 + 0.3, x0 + 3 * h, y0 + 4.1);
  check_segment(F, x0 + 3 * h, y0 + 4.1, x0 + 3 * h, y0 + 0.3);
  check_segment(F, x0 + 0.2, y0 + 2 * h, x0 + 5.3, y0 + 2 * h);
  /* through grid vertices on the diagonal, ends on vertices */
  check_segment(F, x0 + h, y0 + h, x0 + 7 * h, y0 + 7 * h);
  check_segment(F, x0 + 7 * h, y0 + 7 * h, x0 + h, y0 + h);
  /* ends on lines, otherwise generic */
  check_segment(F, x0 + 2 * h, y0 + 0.37, x0 + 0.13, y0 + 6 * h);
  /* inside one cell */
  check_segment(F, x0 + 1.1, y0 + 1.1, x0 + 1.4, y0 + 1.2);
  /* on the domain's boundary, corner to corner of the east edge */
  check_segment(F, x0 + 11 * h, y0, x0 + 11 * h, y0 + 9 * h);
  check_segment(F, x0, y0, x0 + 11 * h, y0 + 9 * h);
  /* a crossing within a few ulps of a vertex (two crossings, nearly one) */
  check_segment(F, x0 + 0.1, y0 + 0.1, x0 + 2 * h + 1e-13, y0 + 2 * h);
  /* a nearly axis-parallel segment: crossings far from the rounded quotient */
  check_segment(F, x0 + 0.1, y0 + 0.2, x0 + 5.2, y0 + 0.2 + 1e-9);
}

void test_flatten_and_approximate()
{
  Field F;
  make_field(F, 30, 30, 0, 0, 5, 4);
  const attr::PoolRef r = make_drape(F, 3.3, 7.1, 120.2, 61.9);
  {
    auto c = curve3(F.s, r);
    util::Vector<double> ts;
    const char *err = nullptr;
    UT_CHECK(flatten(*c, 0, 1, 1e-3, ts, &err));
    UT_CHECK(ts.size() >= 2 && ts[0] == 0 && ts.last() == 1);
    /* the chords stay within tol of the exact curve at their midpoints */
    const Drape3 &d = *F.s.try_get<Drape3Pool>(r);
    for (int i = 0; i + 1 < ts.size(); i++) {
      Vec<3> a, b, m[1];
      c->eval(ts[i], 0, &a, Side::Above);
      c->eval(ts[i + 1], 0, &b, Side::Below);
      oracle(*F.f, d, 0.5 * (ts[i] + ts[i + 1]), Side::Above, 0, m);
      const Vec<3> mid((a[0] + b[0]) / 2, (a[1] + b[1]) / 2, (a[2] + b[2]) / 2);
      UT_CHECK(dist(mid, m[0]) <= 1e-3);
    }
  }
  const char *err = nullptr;
  const attr::PoolRef ar = approximate(F.s, r, 0, 1, 1e-6, &err);
  UT_CHECK(!ar.none());
  if (ar.none()) {
    fprintf(stderr, "approximate failed: %s\n", err ? err : "?");
    return;
  }
  auto c = curve3(F.s, r);
  auto a = curve3(F.s, ar);
  UT_CHECK(a.get() != nullptr);
  for (int q = 0; q <= 200; q++) {
    Vec<3> x, y;
    c->eval(q / 200.0, 0, &x, Side::Above);
    a->eval(q / 200.0, 0, &y, Side::Above);
    UT_CHECK(dist(x, y) <= 1e-6 + c->eval_error() + a->eval_error());
  }
}

template <typename T> bool round_trip(const T &v)
{
  io::ByteWriter w;
  v.write(w);
  io::ByteReader r(w.data(), w.size());
  T back;
  return T::read(r, back, {}) && back.equal(v) && r.remaining() == 0;
}

void test_make_and_io()
{
  Field F;
  const double x0 = 10, y0 = -4, h = 0.5;
  make_field(F, 5, 5, x0, y0, h, 1);
  Drape3 d;
  UT_CHECK(Drape3::make(F.s, F.ref, x0, y0, x0 + 2, y0 + 2, d) == nullptr); /* the whole domain, corners */
  UT_CHECK(round_trip(d));
  UT_CHECK(Drape3::make(F.s, F.ref, x0, y0, x0, y0, d) != nullptr);          /* equal ends */
  UT_CHECK(Drape3::make(F.s, F.ref, std::nextafter(x0, 0.0), y0, 11, -3, d) != nullptr); /* outside by an ulp */
  UT_CHECK(Drape3::make(F.s, F.ref, x0, y0, 11, std::nextafter(y0 + 2, 100.0), d) != nullptr);
  UT_CHECK(Drape3::make(F.s, F.ref, NAN, y0, 11, -3, d) != nullptr);
  UT_CHECK(Drape3::make(F.s, attr::kNoRef, x0, y0, 11, -3, d) != nullptr);
  /* a ref that is not a heightfield: a drape */
  Drape3 ok;
  UT_CHECK(Drape3::make(F.s, F.ref, 10.5, -3.5, 11, -3, ok) == nullptr);
  const attr::PoolRef dr = F.s.intern<Drape3Pool>(pool_id(drape3_kind()), Drape3(ok));
  UT_CHECK(Drape3::make(F.s, dr, 10.5, -3.5, 11, -3, d) != nullptr);
  /* -0.0 is canonicalised by make and refused by read */
  {
    Field G;
    make_field(G, 4, 4, -1, -1, 1, 1);
    Drape3 z;
    UT_CHECK(Drape3::make(G.s, G.ref, -0.0, 0.5, 1, 1, z) == nullptr);
    UT_CHECK(std::bit_cast<uint64_t>(z.ax) == 0);
    Drape3 raw = z;
    raw.ax = -0.0;
    io::ByteWriter w;
    raw.write(w);
    io::ByteReader rd(w.data(), w.size());
    Drape3 back;
    UT_CHECK(!Drape3::read(rd, back, {}));
  }
  /* hash and equality follow the bits */
  Drape3 a1, a2;
  UT_CHECK(Drape3::make(F.s, F.ref, 10.5, -3.5, 11, -3, a1) == nullptr);
  UT_CHECK(Drape3::make(F.s, F.ref, 10.5, -3.5, 11, -2.75, a2) == nullptr);
  hash::Hasher128 h1(ident::tag::TestOnly), h2(ident::tag::TestOnly), h3(ident::tag::TestOnly);
  a1.hash_into(h1);
  ok.hash_into(h2);
  a2.hash_into(h3);
  UT_CHECK(a1.equal(ok) && h1.finish() == h2.finish() && !a1.equal(a2) && !(h1.finish() == h3.finish()));
}

void test_registration()
{
  UT_CHECK(pool_id(drape3_kind()) == 11); /* appended after heightfield */
  Field F;
  make_field(F, 4, 4, 0, 0, 1, 1);
  const attr::PoolRef r = make_drape(F, 0.5, 0.5, 2.5, 1.5);
  UT_CHECK(curve_dim(F.s, r) == 3 && kind_of(r) == &drape3_kind());
  UT_CHECK(curve3(F.s, r).get() != nullptr && curve2(F.s, r).get() == nullptr);
  auto c = curve3(F.s, r);
  UT_CHECK(c->domain().lo == 0 && c->domain().hi == 1 && c->param_kind() == ParamKind::General);
}

} // namespace

int main()
{
  test_registration();
  test_make_and_io();
  test_special_segments();
  test_random_segments();
  test_flatten_and_approximate();
  printf("worst |err| / bound: k=0 %.3g, k=1 %.3g, k=2 %.3g; worst |r^(k)| / deriv_bound (k >= 2): %.3g\n",
         worst_err[0], worst_err[1], worst_err[2], worst_bound);
  return ut_test_end();
}
