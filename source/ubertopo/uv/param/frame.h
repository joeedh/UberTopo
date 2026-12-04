#pragma once

/* Chart frames (plan 2026-12-02-uv-generation §4.6, W10a): where a chart is
 * centred, how it is scaled, and each triangle's isometric 2-D frame and
 * shape. build_chart_set (uv/chart/chart_set.h) uses them for every chart,
 * and the triangle classes (classes.h) read the shapes.
 *
 * The centre moves with the chart. Per axis it is the midpoint of the chart's
 * box rounded to the nearest multiple of a power-of-two step G (ties up), with
 * G = 2^(e - 4) for the box's largest extent E in [2^(e - 1), 2^e): between
 * E/16 and E/8, so the centre is within E/16 of the midpoint. The rounding is
 * done exactly, on the box ends divided by G (integer and fractional parts),
 * so translating the chart by any multiple of G (any power of two >= G among
 * them) translates the centre by exactly that much, and the centred
 * positions p - c are the same, bit for bit (N1). The extent is translation
 * invariant too: (hi + t) - (lo + t) rounds the same exact difference. W3a's
 * centre, the mean, rounds differently once translated.
 *
 * Exception, documented rather than handled: if a box end is 2^50 or more
 * steps from 0 (a chart narrower than 2^-46 of its distance from the origin),
 * G grows until it isn't, so such a chart's step depends on where it is.
 *
 * The scale is 2^k, chosen so the mean length of the chart's unique edges
 * falls in [0.75, 1.5): multiplying by it is exact.
 *
 * Triangle frames come from dot and cross products of the edge vectors (W3a):
 * the same isometric frame as one from the three edge lengths by the law of
 * cosines, but accurate on needles. Areas for the classes use Kahan's stable
 * form of Heron's formula on the 3-D edge lengths (classes.h). */

#include <cstdint>

#include "litestl/math/vector.h"

namespace ubertopo::uv {

using litestl::math::double3;

/** A triangle's isometric 2-D frame: corner 0 at the origin, corner 1 at
 * (x1, 0) with x1 >= 0, corner 2 at (x2, y2) with y2 >= 0. In the chart's
 * scaled frame. All zero for a triangle whose first edge has zero length. */
struct TriFrame {
  double x1 = 0.0, x2 = 0.0, y2 = 0.0;
};

/** log2 of the centre's grid step for a box whose largest extent is
 * @p extent (see the header comment); 0 for a zero or non-finite extent. */
int32_t centre_grid_log2(double extent);

/** The centre of the box [@p lo, @p hi] (see the header comment). The box of
 * a single point is centred on it. */
double3 chart_centre(const double3 &lo, const double3 &hi);

/** The power of two that brings a mean edge length @p mean into [0.75, 1.5);
 * 0 for a zero or non-finite mean. */
int32_t scale_log2_for(double mean);

/** The isometric frame of the triangle (@p p0, @p p1, @p p2) (TriFrame). */
TriFrame tri_frame(const double3 &p0, const double3 &p1, const double3 &p2);

/** Twice the area of a triangle with edge lengths @p a, @p b, @p c, in any
 * order, by Kahan's form of Heron's formula ("Miscalculating Area and Angles
 * of a Needle-like Triangle", 2014): with a >= b >= c,
 *   2A = 1/2 sqrt((a + (b + c)) (c - (a - b)) (c + (a - b)) (a + (b - c))).
 * 0 if the lengths don't make a triangle (c - (a - b) <= 0, after rounding). */
double kahan_twice_area(double a, double b, double c);

/** A triangle's 3-D edge lengths, longest first, and twice its area. */
struct TriShape {
  double l1 = 0.0, l2 = 0.0, l3 = 0.0;
  double twice_area = 0.0;
};

/** The shape of the triangle (@p p0, @p p1, @p p2): lengths by sqrt of
 * summed squares, 2A by kahan_twice_area. */
TriShape tri_shape(const double3 &p0, const double3 &p1, const double3 &p2);

} // namespace ubertopo::uv
