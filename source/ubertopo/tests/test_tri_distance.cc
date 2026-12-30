/* geom/tri_distance.h (plan 2026-12-22-clearance-overlap-thickness, stage 0).
 *
 * Oracle: exact squared distances of disjoint triangles with double corners,
 * as rationals (support/tri_oracle.h). The interval [lo, hi] must hold the
 * distance, and the witnesses' distance d must lie in it. On well-shaped
 * triangles the interval must also be narrow (a few thousand units in the
 * last place of the local magnitude); on slivers only valid.
 *
 * Cases: random triangles separated along a random axis, near the origin and
 * far from it; slivers; long thin triangles far from the origin; nearly
 * parallel edges; parallel faces close together; degenerate triangles
 * (collinear corners, repeated corners); meeting triangles (lo = 0); points
 * and segments.
 *
 * Usage: test_tri_distance [--long] (more random cases) */

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "support/splitmix64.h"
#include "support/tri_oracle.h"
#include "ubertopo/geom/tri_distance.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::double3;
using litestl::test::SplitMix64;
using test::D3a;

namespace {

double unit(SplitMix64 &r)
{
  return double(r.next() >> 11) * 0x1p-53;
}
double sym(SplitMix64 &r)
{
  return 2 * unit(r) - 1;
}

double3 d3(const D3a &a)
{
  return double3(a[0], a[1], a[2]);
}

int checked = 0, narrow_fails = 0;

/** Checks the interval against the oracle; @p width: the widest interval
 * allowed, relative to the local magnitude (0: don't check). */
void check(const D3a a[3], const D3a b[3], double width, const char *what)
{
  const double3 da[3] = {d3(a[0]), d3(a[1]), d3(a[2])}, db[3] = {d3(b[0]), d3(b[1]), d3(b[2])};
  const geom::ClosestPair cp = geom::triangle_triangle(da, db);
  const test::ExactTris x(a, b, {cp.lo, cp.hi, cp.d});
  const test::Rat d2 = x.dist2();
  checked++;
  const bool ok = test::in_interval(x, d2, cp.lo, cp.hi);
  UT_CHECK(ok);
  UT_CHECK(cp.lo <= cp.d && cp.d <= cp.hi);
  UT_CHECK(cp.lo >= 0);
  if (!ok) {
    fprintf(stderr, "  %s: lo %.17g hi %.17g d %.17g\n", what, cp.lo, cp.hi, cp.d);
  }
  if (width > 0) {
    double m = 0;
    for (int i = 0; i < 3; i++) {
      for (int c = 0; c < 3; c++) {
        m = std::max({m, std::fabs(a[i][c] - a[0][c]), std::fabs(b[i][c] - a[0][c])});
      }
    }
    if (!(cp.hi - cp.lo <= width * m)) {
      narrow_fails++;
      fprintf(stderr, "  %s: wide, %.3g of %.3g\n", what, cp.hi - cp.lo, m);
    }
  }
}

/** Triangles a and b on either side of a random plane through c, at least
 * gap apart along its normal; sizes s. */
void random_pair(SplitMix64 &r, const D3a &c, double s, double gap, D3a a[3], D3a b[3])
{
  double n[3] = {sym(r), sym(r), sym(r)};
  const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  for (double &v : n) {
    v /= l;
  }
  for (;;) {
    for (int i = 0; i < 3; i++) {
      for (int k = 0; k < 3; k++) {
        a[i][k] = c[k] + s * sym(r);
        b[i][k] = c[k] + s * sym(r);
      }
    }
    double amax = -INFINITY, bmin = INFINITY;
    for (int i = 0; i < 3; i++) {
      double pa = 0, pb = 0;
      for (int k = 0; k < 3; k++) {
        pa += n[k] * (a[i][k] - c[k]);
        pb += n[k] * (b[i][k] - c[k]);
      }
      amax = std::max(amax, pa);
      bmin = std::min(bmin, pb);
    }
    /* shift b along n so the projections are gap apart */
    const double shift = gap - (bmin - amax);
    for (int i = 0; i < 3; i++) {
      for (int k = 0; k < 3; k++) {
        b[i][k] += shift * n[k];
      }
    }
    /* the shift rounds: keep pairs that stay well separated */
    double amax2 = -INFINITY, bmin2 = INFINITY;
    for (int i = 0; i < 3; i++) {
      double pa = 0, pb = 0;
      for (int k = 0; k < 3; k++) {
        pa += n[k] * (a[i][k] - c[k]);
        pb += n[k] * (b[i][k] - c[k]);
      }
      amax2 = std::max(amax2, pa);
      bmin2 = std::min(bmin2, pb);
    }
    if (bmin2 - amax2 > 0.5 * gap) {
      return;
    }
  }
}

void random_cases(int n)
{
  SplitMix64 r(0x7d15);
  for (int t = 0; t < n; t++) {
    D3a a[3], b[3];
    const double far = t % 3 == 0 ? 0 : std::ldexp(1.0, int(r.range(0, 30)));
    const D3a c = {far * sym(r), far * sym(r), far * sym(r)};
    const double s = std::ldexp(1.0, int(r.range(-20, 10)));
    const double gap = s * std::ldexp(1.0, -int(r.range(0, 30)));
    random_pair(r, c, s, gap, a, b);
    check(a, b, 0x1p-40, "random");
  }
}

/* a triangle with its third corner within h of the first edge's midpoint */
void sliver_cases(int n)
{
  SplitMix64 r(0x511e);
  for (int t = 0; t < n; t++) {
    const double far = std::ldexp(1.0, int(r.range(0, 24)));
    const D3a c = {far * sym(r), far * sym(r), far * sym(r)};
    const double s = std::ldexp(1.0, int(r.range(-6, 6)));
    D3a a[3], b[3];
    random_pair(r, c, s, s * std::ldexp(1.0, -int(r.range(0, 20))), a, b);
    const double h = std::ldexp(1.0, -int(r.range(20, 60)));
    D3a *tri = t % 2 ? a : b;
    for (int k = 0; k < 3; k++) {
      tri[2][k] = 0.5 * (tri[0][k] + tri[1][k]) + h * s * sym(r);
    }
    /* the sliver moved: keep only pairs still apart along some axis, as the
     * oracle needs disjoint triangles */
    const double3 da[3] = {d3(a[0]), d3(a[1]), d3(a[2])}, db[3] = {d3(b[0]), d3(b[1]), d3(b[2])};
    if (geom::triangle_triangle(da, db).lo > 0) {
      check(a, b, 0, "sliver");
    }
  }
}

/* long thin triangles far from the origin, and nearly parallel edges */
void thin_cases()
{
  for (int e = 3; e <= 30; e += 3) {
    const double far = std::ldexp(1.0, e);
    for (int g = 1; g <= 40; g += 6) {
      const double gap = std::ldexp(1.0, -g);
      if (far + gap == far || far + gap + 1e-3 == far + gap) {
        continue; /* the gap rounds away: they would meet */
      }
      for (int ang = 10; ang <= 50; ang += 10) {
        const double eps = std::ldexp(1.0, -ang);
        /* two long edges, nearly parallel, a gap apart in z */
        const D3a a[3] = {{far, far, far}, {far + 1000, far, far}, {far + 500, far + 1e-3, far}};
        const D3a b[3] = {{far, far + eps, far + gap}, {far + 1000, far - eps, far + gap},
                          {far + 500, far - 1e-3, far + gap + 1e-3}};
        check(a, b, 0, "thin");
        /* parallel faces close together */
        const D3a c[3] = {{far, far, far}, {far + 1, far, far}, {far, far + 1, far}};
        const D3a d[3] = {{far + 0.25, far + 0.25, far + gap}, {far + 2, far, far + gap},
                          {far, far + 2, far + gap}};
        check(c, d, 0x1p-40, "parallel");
      }
    }
  }
}

/* degenerate triangles: collinear corners, repeated corners, a point */
void degenerate_cases()
{
  SplitMix64 r(0xde6e);
  for (int t = 0; t < 400; t++) {
    D3a a[3], b[3];
    random_pair(r, {0, 0, 0}, 1, std::ldexp(1.0, -int(r.range(0, 30))), a, b);
    D3a *tri = t % 2 ? a : b;
    switch (t % 3) {
      case 0: /* collinear: the third corner on the line, by a power of two */
        for (int k = 0; k < 3; k++) {
          tri[2][k] = tri[0][k] + (tri[1][k] - tri[0][k]) * 0.5;
        }
        break;
      case 1: tri[2] = tri[1]; break;
      default: tri[1] = tri[2] = tri[0]; break;
    }
    const double3 da[3] = {d3(a[0]), d3(a[1]), d3(a[2])}, db[3] = {d3(b[0]), d3(b[1]), d3(b[2])};
    if (geom::triangle_triangle(da, db).lo > 0) {
      check(a, b, 0, "degenerate");
    }
  }
}

/* meeting triangles: lo is 0 */
void meeting_cases()
{
  const double3 a[3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
  const double3 pierce[3] = {{0.2, 0.2, -1}, {0.3, 0.2, 1}, {0.2, 0.3, 1}};
  UT_CHECK(geom::triangle_triangle(a, pierce).lo == 0);
  const double3 touch[3] = {{1, 0, 0}, {2, 0, 0}, {1, 0, 1}}; /* at a corner */
  UT_CHECK(geom::triangle_triangle(a, touch).lo == 0);
  UT_CHECK(geom::triangle_triangle(a, touch).hi <= 1e-12);
  const double3 same[3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
  UT_CHECK(geom::triangle_triangle(a, same).lo == 0);
}

void point_segment_cases()
{
  const double3 a(0, 0, 0), b(4, 0, 0), c(0, 4, 0);
  const geom::ClosestPair p = geom::point_triangle(double3(1, 1, 3), a, b, c);
  UT_CHECK(p.lo <= 3 && 3 <= p.hi && p.hi - p.lo < 1e-12);
  const geom::ClosestPair q = geom::point_triangle(double3(-3, -4, 0), a, b, c);
  UT_CHECK(q.lo <= 5 && 5 <= q.hi && q.hi - q.lo < 1e-12);
  const geom::ClosestPair s = geom::segment_segment(double3(0, 0, 0), double3(2, 0, 0), double3(1, -1, 2),
                                                    double3(1, 1, 2));
  UT_CHECK(s.lo <= 2 && 2 <= s.hi && s.hi - s.lo < 1e-12);
  /* a point segment */
  const geom::ClosestPair z = geom::segment_segment(double3(0, 0, 0), double3(0, 0, 0), double3(3, 4, 0),
                                                    double3(3, 4, 0));
  UT_CHECK(z.lo <= 5 && 5 <= z.hi);
}

} // namespace

/* a NaN or an infinity anywhere: nothing certified */
void non_finite_cases()
{
  for (const double bad : {double(NAN), double(INFINITY)}) {
    for (int k = 0; k < 6; k++) {
      litestl::math::double3 a[3] = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, b[3] = {{0, 0, 1}, {1, 0, 1}, {0, 1, 1}};
      litestl::math::double3 &p = k < 3 ? a[k] : b[k - 3];
      p = litestl::math::double3(bad, p[1], p[2]);
      const geom::ClosestPair c = geom::triangle_triangle(a, b);
      UT_CHECK(c.lo == 0 && c.hi == INFINITY);
    }
  }
}

int main(int argc, char **argv)
{
  if (argc == 3 && std::string_view(argv[1]) == "--random") {
    random_cases(atoi(argv[2]));
    sliver_cases(atoi(argv[2]) / 4);
    UT_CHECK(narrow_fails == 0);
    return ut_test_end();
  }
  bool heavy = false;
  for (int i = 1; i < argc; i++) {
    heavy |= std::string_view(argv[i]) == "--long";
  }
  random_cases(heavy ? 200000 : 3000);
  sliver_cases(heavy ? 50000 : 1500);
  thin_cases();
  degenerate_cases();
  meeting_cases();
  point_segment_cases();
  non_finite_cases();
  UT_CHECK(narrow_fails == 0);
  printf("test_tri_distance: %d pairs against the oracle\n", checked);
  return ut_test_end();
}
