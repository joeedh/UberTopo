#include "ubertopo/implicit/eval/shapes.h"

#include <algorithm>

namespace ubertopo::implicit {

Cone make_cone(const double (&a)[3], double ra, const double (&b)[3], double rb)
{
  const double dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
  const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
  const double slope = length > 0 ? (ra - rb) / length : 1;
  const double flat2 = (1 - slope) * (1 + slope);
  if (!(flat2 > 0)) {
    const double(&center)[3] = ra > rb ? a : b;
    const double r = ra > rb ? ra : rb;
    return {center[0], center[1], center[2], 0, 0, 0, 0, r, r, 0, 1};
  }
  return {a[0], a[1], a[2], dx / length, dy / length, dz / length, length, ra, rb, slope, std::sqrt(flat2)};
}

Edge make_edge(double ax, double ay, double bx, double by)
{
  const double ex = bx - ax, ey = by - ay;
  return {ax, ay, ex, ey, by, 1 / (ex * ex + ey * ey)};
}

namespace {

constexpr int kLanes = 8;
constexpr int kMostSteps = 40; /* a few are enough except next to the edge of the middle plane, where s is tiny */
constexpr double kLeastS = 1e-300;

/** The nearest point of the surface is r_i^2 y_i / w_i with w_i = t + r_i^2, for the t at which it lies on the ellipsoid.
 * Axis 0 is the shortest, and all y are positive.
 *
 * - The unknown is s = w_0. Near the middle plane it is tiny and t is close to -r_0^2, so t would lose its digits.
 * - Newton's method starts left of the root of a falling convex function, so it never goes past it. The error after a
 *   step is less than the square of its size relative to s.
 * - The squared distance is t (sum of y_i^2 / w_i - 1). As a function of s that has its maximum at the root, so an error
 *   of s hardly matters. It also holds inside at the middle plane, where s = 0 and the function has no root. */
void ellipsoid_lanes(const double (&r)[3], const double (&y)[3][kLanes], double *__restrict out)
{
  const double r02 = r[0] * r[0];
  const double more1 = (r[1] - r[0]) * (r[1] + r[0]), more2 = (r[2] - r[0]) * (r[2] + r[0]); /* w_i - s */

  double s[kLanes], active[kLanes];
  for (int j = 0; j < kLanes; j++) {
    s[j] = larger(larger(larger(r[0] * y[0][j], r[1] * y[1][j] - more1), r[2] * y[2][j] - more2), kLeastS);
    active[j] = 1;
  }
  for (int step = 0; step < kMostSteps; step++) {
    double left = 0;
    for (int j = 0; j < kLanes; j++) {
      const double w0 = s[j], w1 = s[j] + more1, w2 = s[j] + more2;
      const double a0 = r[0] * y[0][j] / w0, a1 = r[1] * y[1][j] / w1, a2 = r[2] * y[2][j] / w2;
      const double q0 = a0 * a0, q1 = a1 * a1, q2 = a2 * a2;
      const double g = q0 + q1 + q2 - 1;
      const double slope = 2 * (q0 / w0 + q1 / w1 + q2 / w2);
      const double move = (g > 0 ? g / slope : 0) * active[j];
      active[j] = move > 1e-9 * s[j] ? 1.0 : 0.0;
      s[j] += move;
      left += active[j];
    }
    if (left == 0) {
      break;
    }
  }
  for (int j = 0; j < kLanes; j++) {
    const double t = s[j] - r02;
    const double sum = y[0][j] * y[0][j] / s[j] + y[1][j] * y[1][j] / (s[j] + more1) + y[2][j] * y[2][j] / (s[j] + more2);
    const double d = std::sqrt(larger(t * (sum - 1), 0));
    out[j] = t < 0 ? -d : d;
  }
}

} // namespace

void ellipsoid_distances(const double (&half_axes)[5], const double *x, const double *y, const double *z, double *out,
                         int count)
{
  const double *p[3] = {x, y, z};
  double r[3] = {half_axes[0], half_axes[1], half_axes[2]};
  const int shortest = r[1] < r[0] ? (r[2] < r[1] ? 2 : 1) : (r[2] < r[0] ? 2 : 0);
  std::swap(p[0], p[shortest]);
  std::swap(r[0], r[shortest]);
  for (int first = 0; first < count; first += kLanes) {
    const int n = std::min(count - first, kLanes);
    double lanes[3][kLanes], d[kLanes];
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < kLanes; j++) {
        lanes[i][j] = std::fabs(p[i][first + std::min(j, n - 1)]);
      }
    }
    ellipsoid_lanes(r, lanes, d);
    std::copy(d, d + n, out + first);
  }
}

} // namespace ubertopo::implicit
