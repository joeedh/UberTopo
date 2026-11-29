/* The heightfield kind (plan P4c W1, §3.1, §7):
 *  - interpolation through the samples, linear fields reproduced exactly,
 *    C1 continuity across grid lines;
 *  - certified partial_error, partial_bound and second_bound against a
 *    double-double oracle on random grids: at grid lines (both sides), next
 *    to them, in boundary cells and in the margin;
 *  - exact cell choice next to grid lines;
 *  - samples_in against brute force; special_u;
 *  - refusals, canonical reads, write/read round trips; registration. */

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <vector>

#include "support/splitmix64.h"
#include "ubertopo/curves/heightfield.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::curves;

namespace {

/* ---- double-double, the oracle's arithmetic ---- */

struct DD {
  double hi = 0, lo = 0;
};
DD two_sum(double a, double b)
{
  const double s = a + b, bv = s - a;
  return {s, (a - (s - bv)) + (b - bv)};
}
DD quick(double s, double e)
{
  const double t = s + e;
  return {t, e - (t - s)};
}
DD operator+(DD x, DD y)
{
  DD s = two_sum(x.hi, y.hi);
  return quick(s.hi, s.lo + x.lo + y.lo);
}
DD operator-(DD x)
{
  return {-x.hi, -x.lo};
}
DD operator-(DD x, DD y)
{
  return x + (-y);
}
DD operator*(DD x, DD y)
{
  const double p = x.hi * y.hi;
  const double e = std::fma(x.hi, y.hi, -p);
  return quick(p, e + x.hi * y.lo + x.lo * y.hi);
}
DD operator/(DD x, DD y)
{
  const double q1 = x.hi / y.hi;
  const DD r = x - DD{q1} * y;
  const double q2 = r.hi / y.hi;
  const DD r2 = r - DD{q2} * y;
  return DD{q1} + DD{q2} + DD{r2.hi / y.hi};
}
double val(DD x)
{
  return x.hi + x.lo;
}

constexpr double kM[4][4] = {
    {0, 1, 0, 0},
    {-0.5, 0, 0.5, 0},
    {1, -2.5, 2, -0.5},
    {-0.5, 1.5, -1.5, 0.5},
};
double ffo(int k, int m)
{
  double r = 1;
  for (int i = 0; i < m; i++) {
    r *= double(k - i);
  }
  return m > k ? 0 : r;
}

/* the oracle: d^(i+j) H / du^i dv^j at (u, v) on cell (ci, cj), in
 * double-double from the exact local coordinates */
double oracle(const Heightfield &d, int ci, int cj, double u, double v, int i, int j)
{
  const DD a = (DD{u} - DD{d.x0}) / DD{d.h} - DD{double(ci)};
  const DD b = (DD{v} - DD{d.y0}) / DD{d.h} - DD{double(cj)};
  DD wa[4], wb[4];
  for (int p = 0; p < 4; p++) {
    DD sa, sb;
    for (int k = 3; k >= i; k--) {
      sa = sa * a + DD{kM[k][p] * ffo(k, i)};
    }
    for (int k = 3; k >= j; k--) {
      sb = sb * b + DD{kM[k][p] * ffo(k, j)};
    }
    wa[p] = sa;
    wb[p] = sb;
  }
  DD s;
  for (int p = 0; p < 4; p++) {
    for (int q = 0; q < 4; q++) {
      s = s + wa[p] * wb[q] * DD{d.ghost(ci - 1 + p, cj - 1 + q)};
    }
  }
  DD hinv = DD{1.0} / DD{d.h};
  for (int k = 0; k < i + j; k++) {
    s = s * hinv;
  }
  return val(s);
}

litestl::test::SplitMix64 rng(0x4f1c2a);
double unit()
{
  return double(rng.next() >> 11) * 0x1p-53;
}

Heightfield random_field(uint32_t nx, uint32_t ny, double x0, double y0, double h, double zbase, double zamp)
{
  util::Vector<double> z;
  for (uint32_t j = 0; j < ny; j++) {
    for (uint32_t i = 0; i < nx; i++) {
      z.append(zbase + zamp * (2 * unit() - 1));
    }
  }
  Heightfield d;
  const char *e = Heightfield::make(x0, y0, h, nx, ny, z, d);
  UT_CHECK(e == nullptr);
  return d;
}

/* ---- tests ---- */

void test_through_samples()
{
  const Heightfield d = random_field(7, 5, -3.0, 10.0, 2.5, 100.0, 20.0);
  const HeightfieldView hv(&d);
  for (uint32_t j = 0; j < d.ny; j++) {
    for (uint32_t i = 0; i < d.nx; i++) {
      for (Side su : {Side::Below, Side::Above}) {
        for (Side sv : {Side::Below, Side::Above}) {
          double err = 0;
          const double hz = hv.height(d.sx(i), d.sy(j), &err, su, sv);
          UT_CHECK(std::fabs(hz - d.at(i, j)) <= err);
        }
      }
    }
  }
}

void test_linear_field()
{
  /* a plane is reproduced: Catmull-Rom with linear ghosts is exact on it */
  util::Vector<double> z;
  const uint32_t nx = 6, ny = 4;
  const double h = 4;
  for (uint32_t j = 0; j < ny; j++) {
    for (uint32_t i = 0; i < nx; i++) {
      z.append(3.0 + 0.25 * (i * h) - 0.5 * (j * h));
    }
  }
  Heightfield d;
  UT_CHECK(!Heightfield::make(0, 0, h, nx, ny, z, d));
  const HeightfieldView hv(&d);
  for (int t = 0; t < 2000; t++) {
    const double u = -h + unit() * (nx + 1) * h, v = -h + unit() * (ny + 1) * h;
    std::array<std::array<double, 4>, 4> P;
    hv.partials(u, v, 3, P);
    double err = 0;
    hv.height(u, v, &err);
    UT_CHECK(std::fabs(P[0][0] - (3.0 + 0.25 * u - 0.5 * v)) <= err + 1e-12);
    UT_CHECK(std::fabs(P[1][0] - 0.25) <= 1e-12 && std::fabs(P[0][1] + 0.5) <= 1e-12);
    UT_CHECK(std::fabs(P[2][0]) <= 1e-12 && std::fabs(P[1][1]) <= 1e-12 && std::fabs(P[0][2]) <= 1e-12);
  }
}

void test_c1()
{
  const Heightfield d = random_field(9, 9, 0, 0, 1.0, 0.0, 5.0);
  const HeightfieldView hv(&d);
  for (uint32_t i = 1; i + 1 < d.nx; i++) {
    for (int t = 0; t < 50; t++) {
      const double u = d.sx(i), v = unit() * (d.ny - 1);
      std::array<std::array<double, 4>, 4> L, R;
      hv.partials(u, v, 2, L, Side::Below);
      hv.partials(u, v, 2, R, Side::Above);
      UT_CHECK(std::fabs(L[0][0] - R[0][0]) <= 2 * hv.partial_error(0, 0));
      UT_CHECK(std::fabs(L[1][0] - R[1][0]) <= 2 * hv.partial_error(1, 0));
      UT_CHECK(std::fabs(L[0][1] - R[0][1]) <= 2 * hv.partial_error(0, 1));
    }
  }
  /* and the second derivative does jump somewhere (not smoother than C1) */
  double jump = 0;
  for (uint32_t i = 1; i + 1 < d.nx; i++) {
    std::array<std::array<double, 4>, 4> L, R;
    hv.partials(d.sx(i), 3.5, 2, L, Side::Below);
    hv.partials(d.sx(i), 3.5, 2, R, Side::Above);
    jump = std::max(jump, std::fabs(L[2][0] - R[2][0]));
  }
  UT_CHECK(jump > 1e-3);
}

/* one point on a known cell (ci, cj): the computed partials against the oracle */
void check_point(const Heightfield &d, const HeightfieldView &hv, double u, double v, Side su, Side sv,
                 double *worst)
{
  double a, b;
  const int ci = hv.cell_u(u, su, &a), cj = hv.cell_v(v, sv, &b);
  std::array<std::array<double, 4>, 4> P;
  hv.partials(u, v, 3, P, su, sv);
  for (int i = 0; i <= 3; i++) {
    for (int j = 0; j <= 3; j++) {
      const double o = oracle(d, ci, cj, u, v, i, j);
      const double e = std::fabs(P[i][j] - o);
      const double bound = hv.partial_error(i, j);
      UT_CHECK(e <= bound);
      if (bound > 0) {
        *worst = std::max(*worst, e / bound);
      }
    }
  }
}

void test_errors()
{
  double worst = 0;
  for (int g = 0; g < 6; g++) {
    const uint32_t nx = 2 + uint32_t(rng.below(9)), ny = 2 + uint32_t(rng.below(9));
    const double h = std::ldexp(1.0 + unit(), int(rng.below(8)) - 3);
    const double x0 = (unit() - 0.5) * 1000, y0 = (unit() - 0.5) * 1000;
    const Heightfield d = random_field(nx, ny, x0, y0, h, (unit() - 0.5) * 4000, 1 + unit() * 200);
    const HeightfieldView hv(&d);
    for (int t = 0; t < 3000; t++) {
      double u = x0 + unit() * (nx - 1) * h, v = y0 + unit() * (ny - 1) * h;
      const int mode = int(rng.below(4));
      if (mode == 1) {
        u = d.sx(uint32_t(rng.below(nx))); /* on a line, as computed */
      }
      else if (mode == 2) {
        u = std::nextafter(d.sx(uint32_t(rng.below(nx))), rng.below(2) ? INFINITY : -INFINITY);
      }
      else if (mode == 3) {
        v = d.sy(uint32_t(rng.below(ny)));
      }
      u = std::clamp(u, d.domain_u().lo, d.domain_u().hi);
      v = std::clamp(v, d.domain_v().lo, d.domain_v().hi);
      for (Side su : {Side::Below, Side::Above}) {
        check_point(d, hv, u, v, su, rng.below(2) ? Side::Above : Side::Below, &worst);
      }
    }
  }
  printf("heightfield: worst error / certified bound %.3g\n", worst);
}

void test_exact_cell()
{
  /* x0 + i h not representable: the cell follows the exact line, not q */
  const Heightfield d = random_field(12, 3, 0.1, 0, 0.3, 0, 1);
  const HeightfieldView hv(&d);
  for (uint32_t i = 1; i + 1 < d.nx; i++) {
    const double x = d.sx(i);
    for (double u : {std::nextafter(x, -INFINITY), x, std::nextafter(x, INFINITY)}) {
      double a;
      const int c = hv.cell_u(u, Side::Above, &a);
      /* the exact line in double-double: c is the cell with line c <= u < line c + 1 */
      const DD lc = DD{d.x0} + DD{double(c)} * DD{d.h}, lc1 = DD{d.x0} + DD{double(c + 1)} * DD{d.h};
      UT_CHECK(val(DD{u} - lc) >= 0 && val(DD{u} - lc1) < 0);
      UT_CHECK(a > -1e-9 && a < 1 + 1e-9);
    }
  }
}

void test_bounds()
{
  double slack = INFINITY;
  for (int g = 0; g < 5; g++) {
    const uint32_t nx = 3 + uint32_t(rng.below(10)), ny = 3 + uint32_t(rng.below(10));
    const double h = 0.5 + unit() * 4;
    const Heightfield d = random_field(nx, ny, 0, 0, h, 50, 30);
    const HeightfieldView hv(&d);
    for (int t = 0; t < 40; t++) {
      /* boxes anywhere, also into the margin */
      const double ua = -h + unit() * (nx + 1) * h, ub = -h + unit() * (nx + 1) * h;
      const double va = -h + unit() * (ny + 1) * h, vb = -h + unit() * (ny + 1) * h;
      const ParamBox box{{std::min(ua, ub), std::max(ua, ub)}, {std::min(va, vb), std::max(va, vb)}};
      double bnd[4][4];
      for (int i = 0; i <= 3; i++) {
        for (int j = 0; j <= 3; j++) {
          bnd[i][j] = hv.partial_bound(box, i, j);
        }
      }
      const double sb = hv.second_bound(box);
      for (int s = 0; s < 300; s++) {
        const double u = box.u.lo + unit() * (box.u.hi - box.u.lo), v = box.v.lo + unit() * (box.v.hi - box.v.lo);
        for (Side su : {Side::Below, Side::Above}) {
          double a, b;
          const int ci = hv.cell_u(u, su, &a), cj = hv.cell_v(v, su, &b);
          for (int i = 0; i <= 3; i++) {
            for (int j = 0; j <= 3; j++) {
              const double o = std::fabs(oracle(d, ci, cj, u, v, i, j));
              UT_CHECK(o <= bnd[i][j]);
              if (i + j == 2 && o > 0) {
                slack = std::min(slack, bnd[i][j] / o);
              }
            }
          }
          /* the second derivative along a random unit direction */
          const double th = unit() * 6.283185307179586;
          const double c = std::cos(th), sn = std::sin(th);
          const double dir = oracle(d, ci, cj, u, v, 2, 0) * c * c + 2 * oracle(d, ci, cj, u, v, 1, 1) * c * sn +
                             oracle(d, ci, cj, u, v, 0, 2) * sn * sn;
          UT_CHECK(std::fabs(dir) <= sb);
        }
      }
    }
  }
  printf("heightfield: tightest order-2 bound / sampled value %.3g\n", slack);
}

void test_samples_in()
{
  const Heightfield d = random_field(11, 8, 1.25, -2.0, 0.75, 0, 1);
  const HeightfieldView hv(&d);
  for (int t = 0; t < 500; t++) {
    const double ua = -2 + unit() * 12, ub = -2 + unit() * 12, va = -4 + unit() * 10, vb = -4 + unit() * 10;
    ParamBox box{{std::min(ua, ub), std::max(ua, ub)}, {std::min(va, vb), std::max(va, vb)}};
    if (t % 7 == 0) {
      box.u.lo = d.sx(uint32_t(rng.below(d.nx))); /* boundaries on samples */
      box.u.hi = std::max(box.u.lo, box.u.hi);
    }
    util::Vector<std::array<uint32_t, 2>> got;
    hv.samples_in(box, got);
    std::vector<std::array<uint32_t, 2>> want;
    for (uint32_t j = 0; j < d.ny; j++) {
      for (uint32_t i = 0; i < d.nx; i++) {
        if (d.sx(i) >= box.u.lo && d.sx(i) <= box.u.hi && d.sy(j) >= box.v.lo && d.sy(j) <= box.v.hi) {
          want.push_back({i, j});
        }
      }
    }
    UT_CHECK(size_t(got.size()) == want.size());
    for (size_t k = 0; k < want.size() && k < size_t(got.size()); k++) {
      UT_CHECK(got[int(k)] == want[k]);
    }
  }
}

void test_special_u()
{
  const Heightfield d = random_field(6, 3, 0, 0, 2, 0, 1);
  const HeightfieldView hv(&d);
  util::Vector<SpecialParam> sp;
  hv.special_u(-1, 100, sp);
  UT_CHECK(sp.size() == 4);
  for (int k = 0; k < sp.size(); k++) {
    UT_CHECK(sp[k].t == 2.0 * (k + 1) && sp[k].continuity == 1);
  }
  sp.clear();
  hv.special_u(3, 6, sp);
  UT_CHECK(sp.size() == 2 && sp[0].t == 4 && sp[1].t == 6);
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
  util::Vector<double> z4;
  for (double v : {1.0, 2.0, 3.0, 4.0}) {
    z4.append(v);
  }
  Heightfield d;
  UT_CHECK(!Heightfield::make(0, 0, 1, 2, 2, z4, d));
  UT_CHECK(d.zlo == -2 && d.zhi == 7); /* ghosts: 2 z0 - z1 along u, then v */
  UT_CHECK(Heightfield::make(0, 0, 0, 2, 2, z4, d) != nullptr);
  UT_CHECK(Heightfield::make(0, 0, -1, 2, 2, z4, d) != nullptr);
  UT_CHECK(Heightfield::make(0, 0, 1, 1, 4, z4, d) != nullptr);
  UT_CHECK(Heightfield::make(0, 0, 1, 2, 3, z4, d) != nullptr);
  UT_CHECK(Heightfield::make(NAN, 0, 1, 2, 2, z4, d) != nullptr);
  util::Vector<double> zn = z4;
  zn[2] = INFINITY;
  UT_CHECK(Heightfield::make(0, 0, 1, 2, 2, zn, d) != nullptr);
  util::Vector<double> zbig = z4;
  zbig[0] = 1.7e308;
  zbig[1] = -1.7e308;
  UT_CHECK(Heightfield::make(0, 0, 1, 2, 2, zbig, d) != nullptr); /* a ghost overflows */
  /* canonical: -0.0 becomes +0.0, and a stream holding -0.0 is refused */
  util::Vector<double> zm = z4;
  zm[1] = -0.0;
  UT_CHECK(!Heightfield::make(-0.0, 0, 1, 2, 2, zm, d));
  UT_CHECK(!std::signbit(d.x0) && !std::signbit(d.z[1]));
  UT_CHECK(round_trip(d));
  {
    io::ByteWriter w;
    d.write(w);
    std::vector<uint8_t> b(w.data(), w.data() + w.size());
    const uint64_t neg = std::bit_cast<uint64_t>(-0.0);
    std::memcpy(b.data(), &neg, 8); /* x0 = -0.0 */
    io::ByteReader r(b.data(), b.size());
    Heightfield back;
    UT_CHECK(!Heightfield::read(r, back, {}));
    /* truncated */
    io::ByteReader r2(w.data(), w.size() - 1);
    UT_CHECK(!Heightfield::read(r2, back, {}));
  }
  const Heightfield big = random_field(40, 30, 5, 6, 0.5, 10, 3);
  UT_CHECK(round_trip(big));
  Heightfield other = big;
  other.z[17] = std::nextafter(other.z[17], INFINITY);
  UT_CHECK(!other.equal(big));
}

void test_registration()
{
  UT_CHECK(pool_id(heightfield_kind()) == 10); /* appended after road3 */
  attr::PoolStore st;
  register_pools(st);
  const Heightfield d = random_field(4, 4, 0, 0, 1, 0, 1);
  const attr::PoolRef r = st.intern<HeightfieldPool>(pool_id(heightfield_kind()), Heightfield(d));
  UT_CHECK(surface_kind_of(st, r) == heightfield_kind().as_surface() && curve_dim(st, r) == 0);
  auto ev = surface(st, r);
  UT_CHECK(ev.get() != nullptr);
  Vec<3> out[6];
  ev->eval(1.5, 2.5, 2, out);
  UT_CHECK(out[0][0] == 1.5 && out[0][1] == 2.5 && out[1][0] == 1 && out[2][1] == 1);
  UT_CHECK(ev->domain_u().lo == 0 && ev->domain_u().hi == 3);
}

} // namespace

int main()
{
  test_through_samples();
  test_linear_field();
  test_c1();
  test_errors();
  test_exact_cell();
  test_bounds();
  test_samples_in();
  test_special_u();
  test_make_and_io();
  test_registration();
  return ut_test_end();
}
