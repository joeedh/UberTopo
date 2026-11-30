#pragma once

/* A double-double oracle for the heightfield kind's cell polynomials (plan
 * P4c §7), shared by the heightfield and drape tests. About 106 bits: enough
 * to measure errors of a few units in the last place of a double. */

#include <cmath>

#include "ubertopo/curves/heightfield.h"

namespace ubertopo::test::hf {

namespace curves = ubertopo::curves;

/* ---- double-double, the oracle's arithmetic ---- */

struct DD {
  double hi = 0, lo = 0;
};
inline DD two_sum(double a, double b)
{
  const double s = a + b, bv = s - a;
  return {s, (a - (s - bv)) + (b - bv)};
}
inline DD quick(double s, double e)
{
  const double t = s + e;
  return {t, e - (t - s)};
}
inline DD operator+(DD x, DD y)
{
  DD s = two_sum(x.hi, y.hi);
  return quick(s.hi, s.lo + x.lo + y.lo);
}
inline DD operator-(DD x)
{
  return {-x.hi, -x.lo};
}
inline DD operator-(DD x, DD y)
{
  return x + (-y);
}
inline DD operator*(DD x, DD y)
{
  const double p = x.hi * y.hi;
  const double e = std::fma(x.hi, y.hi, -p);
  return quick(p, e + x.hi * y.lo + x.lo * y.hi);
}
inline DD operator/(DD x, DD y)
{
  const double q1 = x.hi / y.hi;
  const DD r = x - DD{q1} * y;
  const double q2 = r.hi / y.hi;
  const DD r2 = r - DD{q2} * y;
  return DD{q1} + DD{q2} + DD{r2.hi / y.hi};
}
inline double val(DD x)
{
  return x.hi + x.lo;
}

inline constexpr double kM[4][4] = {
    {0, 1, 0, 0},
    {-0.5, 0, 0.5, 0},
    {1, -2.5, 2, -0.5},
    {-0.5, 1.5, -1.5, 0.5},
};
inline double ffo(int k, int m)
{
  double r = 1;
  for (int i = 0; i < m; i++) {
    r *= double(k - i);
  }
  return m > k ? 0 : r;
}

/* the oracle: d^(i+j) H / du^i dv^j at (u, v) on cell (ci, cj), in
 * double-double from the exact local coordinates */
inline DD oracle_dd(const curves::Heightfield &d, int ci, int cj, DD u, DD v, int i, int j)
{
  const DD a = (u - DD{d.x0}) / DD{d.h} - DD{double(ci)};
  const DD b = (v - DD{d.y0}) / DD{d.h} - DD{double(cj)};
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
  return s;
}

inline double oracle(const curves::Heightfield &d, int ci, int cj, double u, double v, int i, int j)
{
  return val(oracle_dd(d, ci, cj, DD{u}, DD{v}, i, j));
}

} // namespace ubertopo::test::hf
