/* Chart frames (frame.h): the centre, the scale, triangle frames and shapes. */

#include "ubertopo/uv/param/frame.h"

#include <algorithm>
#include <cmath>

namespace ubertopo::uv {

int32_t centre_grid_log2(double extent)
{
  if (!(extent > 0.0) || !std::isfinite(extent)) {
    return 0;
  }
  int e = 0;
  std::frexp(extent, &e); /* extent in [2^(e-1), 2^e) */
  return e - 4;
}

namespace {

/* box ends within this many steps of 0, so that n_lo + n_hi + 1 is exact */
constexpr double kMaxSteps = 0x1p50;

/* the multiple of 2^g nearest the midpoint of [lo, hi], ties up; exact */
double snap_midpoint(double lo, double hi, int32_t g)
{
  const double x = std::ldexp(lo, -g), y = std::ldexp(hi, -g); /* exact */
  const double nx = std::floor(x), ny = std::floor(y);
  const double fx = x - nx, fy = y - ny; /* exact: the bits below the binary point */
  /* the midpoint in steps is (x + y) / 2; rounded to nearest, ties up, that
   * is floor((nx + ny + 1 + fx + fy) / 2) = floor(N / 2) + (N odd and
   * fx + fy >= 1), with N = nx + ny + 1 an integer below 2^51 */
  const double n = nx + ny + 1.0;
  const double half = std::floor(0.5 * n);
  const bool odd = n != 2.0 * half;
  const double steps = half + ((odd && fx + fy >= 1.0) ? 1.0 : 0.0);
  return std::ldexp(steps, g);
}

double length(const double3 &a, const double3 &b)
{
  const double x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2];
  return std::sqrt(x * x + y * y + z * z);
}

} // namespace

double3 chart_centre(const double3 &lo, const double3 &hi)
{
  double extent = 0.0, big = 0.0;
  for (int i = 0; i < 3; i++) {
    extent = std::max(extent, hi[i] - lo[i]);
    big = std::max(big, std::max(std::fabs(lo[i]), std::fabs(hi[i])));
  }
  if (!(extent > 0.0) || !std::isfinite(extent) || !std::isfinite(big)) {
    return lo;
  }
  int32_t g = centre_grid_log2(extent);
  if (std::ldexp(big, -g) >= kMaxSteps) {
    int eb = 0;
    std::frexp(big, &eb); /* big < 2^eb */
    g = eb - 50;
  }
  return double3(snap_midpoint(lo[0], hi[0], g), snap_midpoint(lo[1], hi[1], g), snap_midpoint(lo[2], hi[2], g));
}

int32_t scale_log2_for(double mean)
{
  if (!(mean > 0.0) || !std::isfinite(mean)) {
    return 0;
  }
  int e = 0;
  const double m = std::frexp(mean, &e); /* mean = m * 2^e, m in [0.5, 1) */
  return m >= 0.75 ? -e : 1 - e;
}

TriFrame tri_frame(const double3 &p0, const double3 &p1, const double3 &p2)
{
  const double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
  const double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
  const double l = std::sqrt(ax * ax + ay * ay + az * az);
  if (!(l > 0.0)) {
    return TriFrame();
  }
  const double cx = ay * bz - az * by, cy = az * bx - ax * bz, cz = ax * by - ay * bx;
  TriFrame t;
  t.x1 = l;
  t.x2 = (ax * bx + ay * by + az * bz) / l;
  t.y2 = std::sqrt(cx * cx + cy * cy + cz * cz) / l;
  return t;
}

double kahan_twice_area(double a, double b, double c)
{
  /* a >= b >= c */
  if (a < b) {
    std::swap(a, b);
  }
  if (b < c) {
    std::swap(b, c);
  }
  if (a < b) {
    std::swap(a, b);
  }
  const double d = c - (a - b);
  if (!(c >= 0.0) || !(d > 0.0)) {
    return 0.0; /* not a triangle after rounding, or NaN */
  }
  const double p = (a + (b + c)) * d * (c + (a - b)) * (a + (b - c));
  return 0.5 * std::sqrt(p);
}

TriShape tri_shape(const double3 &p0, const double3 &p1, const double3 &p2)
{
  double l[3] = {length(p0, p1), length(p1, p2), length(p2, p0)};
  std::sort(l, l + 3, [](double x, double y) { return x > y; });
  TriShape s;
  s.l1 = l[0];
  s.l2 = l[1];
  s.l3 = l[2];
  s.twice_area = kahan_twice_area(l[0], l[1], l[2]);
  return s;
}

} // namespace ubertopo::uv
