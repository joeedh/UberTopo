#pragma once

/* Forward error bounds for evaluators built from a few + - * / steps
 * (road3, slope3). Internal to the curve kinds. */

#include <cmath>

#include "ubertopo/curves/poly.h"

namespace ubertopo::curves::detail {

/* A magnitude bound m on an exact quantity and a bound e on the error of
 * its computed value; each operation mirrors one step of an evaluator
 * (road3, slope3) and adds its own rounding. Bounds are rounded up. */
struct EB {
  double m = 0, e = 0;
};
inline EB eb_add(EB a, EB b)
{
  const double m = a.m + b.m;
  return {up(m), up(a.e + b.e + kUnit * (m + a.e + b.e))};
}
inline EB eb_mul(EB a, EB b)
{
  const double m = a.m * b.m;
  const double e = a.m * b.e + b.m * a.e + a.e * b.e;
  return {up(m), up(e + kUnit * (a.m + a.e) * (b.m + b.e))};
}
/* a / d, where the exact |d| >= dl > d.e */
inline EB eb_div(EB a, EB d, double dl)
{
  if (!(dl > d.e)) {
    return {INFINITY, INFINITY};
  }
  const double m = a.m / dl;
  const double e = (a.e + m * d.e) / (dl - d.e);
  return {up(m), up(e + kUnit * (m + e))};
}
/* a value with error bound e and magnitude m, as given */
inline EB eb(double m, double e)
{
  return {m, e};
}

} // namespace ubertopo::curves::detail
