#pragma once

/** \file
 * The library shapes: prepared constants, and the distance at one point. The loops over batches and the intervals call
 * the same functions, so they get the same bits.
 *
 * Each is a true distance, or the largest of several, so it changes by at most the distance between two points. */

#include <cmath>
#include <cstdint>

#include "ubertopo/implicit/eval/op.h"

namespace ubertopo::implicit {

struct Shape {
  Op op = Op::sphere;
  double number[5] = {}; /* those of a shape without parts, or the height of an extrude */
  double size = 0;       /* its largest constant, for the allowance for rounding */
  int32_t first_part = 0;
  int32_t part_count = 0; /* cones, or edges */
};

/** The hull of two balls. If one ball holds the other, it has length 0 and stands for the larger. */
struct Cone {
  double ax, ay, az; /* center of the first ball */
  double ux, uy, uz; /* direction to the second */
  double length;
  double ra, rb;
  double slope; /* (ra - rb) / length */
  double flat;  /* sqrt(1 - slope^2) */
};
Cone make_cone(const double (&a)[3], double ra, const double (&b)[3], double rb);

/** From vertex a of an outline to the vertex before it, b. */
struct Edge {
  double ax, ay;
  double ex, ey; /* b - a */
  double by;
  double inverse; /* 1 / |b - a|^2 */
};
Edge make_edge(double ax, double ay, double bx, double by);

inline double larger(double a, double b)
{
  return a > b ? a : b;
}
inline double smaller(double a, double b)
{
  return a < b ? a : b;
}

inline double sphere_distance(double r, double x, double y, double z)
{
  return std::sqrt(x * x + y * y + z * z) - r;
}

/** @p q, @p w: signed distances from perpendicular sides, plus `round`. */
inline double edge2(double q, double w, double round)
{
  const double a = larger(q, 0), b = larger(w, 0);
  return std::sqrt(a * a + b * b) + smaller(larger(q, w), 0) - round;
}
inline double edge3(double q, double w, double v, double round)
{
  const double a = larger(q, 0), b = larger(w, 0), c = larger(v, 0);
  return std::sqrt(a * a + b * b + c * c) + smaller(larger(larger(q, w), v), 0) - round;
}
inline constexpr double kSqrt2 = 0x1.6a09e667f3bcdp+0;

inline double box_distance(const double (&n)[5], double x, double y, double z)
{
  const double qx = std::fabs(x) - n[0] / 2 + n[3], qy = std::fabs(y) - n[1] / 2 + n[3],
               qz = std::fabs(z) - n[2] / 2 + n[3];
  const double d = edge3(qx, qy, qz, n[3]);
  if (n[4] == 0) {
    return d;
  }
  const double sum = larger(larger(qx + qy, qx + qz), qy + qz);
  return larger(d, (sum + n[4]) / kSqrt2);
}

inline double cylinder_distance(const double (&n)[5], double x, double y, double z)
{
  const double q = std::sqrt(x * x + y * y) - n[0] + n[2], w = std::fabs(z) - n[1] / 2 + n[2];
  const double d = edge2(q, w, n[2]);
  return n[3] == 0 ? d : larger(d, (q + w + n[3]) / kSqrt2);
}

inline double cone_distance(const Cone &c, double x, double y, double z)
{
  const double px = x - c.ax, py = y - c.ay, pz = z - c.az;
  const double along = px * c.ux + py * c.uy + pz * c.uz;
  const double dx = px - along * c.ux, dy = py - along * c.uy, dz = pz - along * c.uz;
  const double across2 = dx * dx + dy * dy + dz * dz;
  const double across = std::sqrt(across2);
  const bool at_a = along * c.flat < across * c.slope;
  const bool at_b = (along - c.length) * c.flat > across * c.slope;
  const double from_end = at_a ? along : along - c.length;
  const double ball = std::sqrt(from_end * from_end + across2) - (at_a ? c.ra : c.rb);
  const double side = across * c.flat + along * c.slope - c.ra;
  return at_a || at_b ? ball : side;
}

/** Squared distance from the edge. */
inline double edge_distance2(const Edge &e, double x, double y)
{
  const double wx = x - e.ax, wy = y - e.ay;
  const double t = smaller(larger((wx * e.ex + wy * e.ey) * e.inverse, 0), 1);
  const double dx = wx - t * e.ex, dy = wy - t * e.ey;
  return dx * dx + dy * dy;
}

/** Whether a ray from the point crosses the edge. Never, unless one end of the edge is above y and the other isn't. */
inline bool crosses(const Edge &e, double x, double y)
{
  const bool above_a = y >= e.ay, below_b = y < e.by;
  const bool left = e.ex * (y - e.ay) > e.ey * (x - e.ax);
  return above_a == below_b && below_b == left;
}

/** @p side: 1 outside the outline, -1 inside. */
inline double extrude_distance(double distance2, double side, double z, double height)
{
  return edge2(side * std::sqrt(distance2), std::fabs(z - height / 2) - height / 2, 0);
}

/** For @p count points. Each is iterated on its own, so its value doesn't depend on the others. */
void ellipsoid_distances(const double (&half_axes)[5], const double *x, const double *y, const double *z, double *out,
                         int count);

} // namespace ubertopo::implicit
