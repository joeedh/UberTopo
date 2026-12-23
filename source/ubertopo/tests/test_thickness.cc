/* Wall thickness (plan 2026-12-22-clearance-overlap-thickness, stage 2) and
 * nearest points (stage 0's nearest.h).
 *
 * Oracles:
 *  - convex solids (boxes, a knife-edge wedge, a hexagonal prism): the ball
 *    touching p with its centre on the inward normal n is inside every
 *    half-space, so its radius is the least over the other planes G (inward
 *    normal m, p's height h above G) of h / (1 - n.m), and its contact is on
 *    the plane that gives it, so the separation angle is acos(n.m). The ray
 *    leaves through the plane with the least h / (-n.m), n.m < 0. Every
 *    sample's bracket must hold the radius, and its class must agree, but
 *    near ties. The normals are taken toward the solid's centroid, not from
 *    the code's winding;
 *  - analytic values: a plate (w), a 2 x 1000 plate (no ball above 2), a
 *    box's largest ball (its least side), the largest ball of solids whose
 *    samples are corners or whose only walls are a fin's, a faceted tube (no thin reading on
 *    its creases), an L-bracket (its inner corner reads the leg), a V-notch
 *    under 60 degrees (the material above the apex is a wall, read thin), a
 *    web between two holes (the minimum is at or above the true one, within
 *    the spacing);
 *  - nearest(): every triangle by brute force.
 * Cases besides: the minimum is the least low (also with bisection capped at
 * two steps, which leaves samples unconverged); a uniform plate under a
 * larger target isn't refined; refinement stops at min_spacing and at
 * max_samples; every triangle gets a sample; ray against ball on the wedge;
 * the same result on one band; a similarity placement scales and moves the
 * result; a shear is refused; thickness_at, and its move off an edge;
 * Lattice and float. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <vector>

#include "litestl/util/task.h"
#include "support/locate_oracle.h"
#include "support/prisms.h"
#include "support/splitmix64.h"
#include "support/topo_fixtures.h"
#include "ubertopo/geom/tri_distance.h"
#include "ubertopo/topo/query/nearest.h"
#include "ubertopo/topo/query/placed.h"
#include "ubertopo/topo/query/thickness.h"
#include "ubertopo/topo/query/thickness_impl.h"
#include "ubertopo/topo/regions.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::math::double3;
using litestl::test::SplitMix64;
using test::I3;
using test::prisms::Prism;
using test::prisms::UV;

namespace {

constexpr double kU = 1.0 / 256; /* a grid unit of the double fixtures */

template <geom::CoordType C> struct Model {
  Complex<C> k;
  TessCache<C> tess;
  FaceBvh<C> bvh;
  SurfaceSet<C> set;

  Model(test::GridBuilder<C> &g, const I3 &inside) : Model(g, test::pt<C>(inside), 0) {}
  /* @p inside any point inside */
  Model(test::GridBuilder<C> &g, const geom::Point<C> &inside, int, const BuildPolicy &policy = {})
  {
    BuildReport br;
    UT_CHECK(g.b.build(k, br, policy));
    RegionReport rr;
    UT_CHECK(build_regions(k, rr));
    tess.build(k);
    bvh.build(k, tess);
    test::Oracle<C> o(k);
    const uint32_t r = o.region(inside);
    set = surface_of_solid(solid_of_region<C>(k, tess, RegionRef(r)));
    UT_CHECK(set.ok());
  }
};

template <geom::CoordType C> std::unique_ptr<Model<C>> box(const I3 &lo, const I3 &hi)
{
  test::GridBuilder<C> g;
  g.box(lo, hi);
  const I3 mid = {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2};
  /* the middle is a grid point inside for even sides; nudge it off any face */
  return std::make_unique<Model<C>>(g, mid);
}

/** A prism over @p loops (outer counter-clockwise, holes clockwise), z in
 * [0, h]; @p inside a grid point inside it. */
template <geom::CoordType C = double>
std::unique_ptr<Model<C>> prism(const std::vector<std::vector<UV>> &loops, int64_t h, const I3 &inside)
{
  Prism p;
  p.loops = loops;
  p.h = h;
  for (int i = 0; i < 3; i++) {
    for (int j = 0; j < 3; j++) {
      p.m[i][j] = i == j;
    }
  }
  test::GridBuilder<C> g;
  test::prisms::add_prism<C>(g, p);
  return std::make_unique<Model<C>>(g, inside);
}

ThicknessOptions opts(uint32_t n, bool keep = true)
{
  ThicknessOptions o;
  o.target_samples = n;
  o.keep_samples = keep;
  return o;
}

/* ---- the convex oracle ---- */

struct Plane {
  double3 g, m; /* a point and the unit inward normal */
};

double dot(const double3 &a, const double3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/** Per face row: its plane, the normal toward the centroid of every corner. */
template <geom::CoordType C> std::vector<Plane> planes(const Model<C> &m)
{
  double3 cen(0, 0, 0);
  int n = 0;
  for (const uint32_t s : m.set.sides) {
    const TessFace<C> e = m.tess.face(s / 2);
    for (uint32_t i = 0; i < e.pts.size(); i++) {
      cen = cen + to_metres<C>(m.k, e.pts[i]);
      n++;
    }
  }
  cen = cen * (1.0 / n);
  std::vector<Plane> out(m.k.faces.capacity());
  for (const uint32_t s : m.set.sides) {
    const TessFace<C> e = m.tess.face(s / 2);
    const double3 a = to_metres<C>(m.k, e.pts[e.tris[0][0]]), b = to_metres<C>(m.k, e.pts[e.tris[0][1]]),
                  c = to_metres<C>(m.k, e.pts[e.tris[0][2]]);
    const double3 d1 = b - a, d2 = c - a;
    double3 nn(d1[1] * d2[2] - d1[2] * d2[1], d1[2] * d2[0] - d1[0] * d2[2], d1[0] * d2[1] - d1[1] * d2[0]);
    nn = nn * (1 / std::sqrt(dot(nn, nn)));
    if (dot(cen - a, nn) < 0) {
      nn = nn * -1.0;
    }
    out[s / 2] = {a, nn};
  }
  return out;
}

struct Truth {
  double r = INFINITY;   /* the ball's radius */
  double second = INFINITY;
  double cos_sep = -1;   /* n.m of the limiting plane */
  double ray = INFINITY; /* the ray's length */
};

Truth truth(const std::vector<Plane> &pl, const std::vector<uint32_t> &faces, uint32_t own, const double3 &p)
{
  Truth t;
  const double3 n = pl[own].m;
  for (const uint32_t f : faces) {
    if (f == own) {
      continue;
    }
    const double nm = dot(n, pl[f].m);
    const double h = dot(p - pl[f].g, pl[f].m);
    if (1 - nm > 1e-12) {
      const double r = h / (1 - nm);
      if (r < t.r) {
        t.second = t.r;
        t.r = r;
        t.cos_sep = nm;
      }
      else {
        t.second = std::min(t.second, r);
      }
    }
    if (nm < -1e-12) {
      t.ray = std::min(t.ray, h / -nm);
    }
  }
  return t;
}

template <geom::CoordType C> std::vector<uint32_t> faces_of(const Model<C> &m)
{
  std::vector<uint32_t> f;
  for (const uint32_t s : m.set.sides) {
    f.push_back(s / 2);
  }
  return f;
}

/** Every sample of @p r against the convex oracle; returns how many were
 * checked for their class. */
template <geom::CoordType C> int check_convex(const Model<C> &m, const Thickness &r, bool ray, const char *what)
{
  const std::vector<Plane> pl = planes(m);
  const std::vector<uint32_t> fs = faces_of(m);
  int bad = 0, classed = 0;
  for (const ThicknessSample &s : r.samples) {
    const Truth t = truth(pl, fs, s.side / 2, s.point);
    const double want = ray ? t.ray : 2 * t.r;
    /* the oracle's own rounding, a few u of the answer: far below the fit
     * test's slack (2^-42 of the local magnitude), so a low that leaves out
     * the slack shows */
    const double tol = 1e-15 * want;
    const bool ok0 = s.low <= want + tol && s.high >= want - tol;
    bool ok = ok0;
    if (!ray && s.converged && t.second > 1.02 * t.r && std::fabs(t.cos_sep + 0.5) > 0.01) {
      classed++;
      ok = ok && s.wall == (t.cos_sep < -0.5);
    }
    if (!ok && bad++ < 5) {
      fprintf(stderr, "  %s: face %u at (%g, %g, %g): [%.17g, %.17g] %s, want %.17g %s (cos %g)\n", what,
              s.side / 2, s.point[0] / kU, s.point[1] / kU, s.point[2] / kU, s.low, s.high, s.wall ? "wall" : "corner",
              want, t.cos_sep < -0.5 ? "wall" : "corner", t.cos_sep);
    }
  }
  UT_CHECK(bad == 0);
  return classed;
}

/** The minimum is the least low of the samples that count. */
void check_min(const Thickness &r, bool corners_as_zero = false)
{
  double least = INFINITY;
  for (const ThicknessSample &s : r.samples) {
    if (s.wall || corners_as_zero) {
      least = std::min(least, s.wall ? s.low : 0.0);
    }
  }
  UT_CHECK(r.has_min == (least < INFINITY));
  UT_CHECK(!r.has_min || r.min.low == least);
}

bool near_rel(double a, double b, double rel)
{
  return std::fabs(a - b) <= rel * std::fabs(b);
}

/* ---- cases ---- */

void plate()
{
  const double w = 4 * kU;
  const auto m = box<double>({0, 0, 0}, {64, 64, 4});
  const Thickness r = thickness<double>(m->set, Placement(), opts(600), &m->bvh);
  UT_CHECK(r.status == ThicknessStatus::Ok && r.has_min && r.has_max && r.corners > 0 && r.walls > 0);
  UT_CHECK(r.min.low <= w && r.min.low >= 0.98 * w && r.min.wall);
  UT_CHECK(r.max.low <= w && r.max.high >= w);
  UT_CHECK(r.has_ball && r.ball_diameter <= w && r.ball_diameter >= 0.98 * w);
  UT_CHECK(r.unconverged == 0 && r.gap_known);
  check_convex(*m, r, false, "plate");
  check_min(r);
  /* corners as zero: the minimum is a corner */
  ThicknessOptions o = opts(600);
  o.corners_as_zero = true;
  const Thickness z = thickness<double>(m->set, Placement(), o, &m->bvh);
  UT_CHECK(z.has_min && z.min.low == 0 && !z.min.wall);
  check_min(z, true);
  /* a uniform plate under a larger target isn't refined */
  o = opts(600);
  o.target = 1.5 * w;
  const Thickness t = thickness<double>(m->set, Placement(), o, &m->bvh);
  UT_CHECK(t.rounds == 0 && t.sample_count == r.sample_count && t.thin_faces.size() >= 2);
  /* under a smaller one, nothing is thin */
  o.target = 0.5 * w;
  UT_CHECK(thickness<double>(m->set, Placement(), o, &m->bvh).thin_faces.isEmpty());
}

/* 2 x 1000: no ball above 2 */
void long_plate()
{
  const auto m = box<double>({0, 0, 0}, {1000, 1000, 2});
  const Thickness r = thickness<double>(m->set, Placement(), opts(2000, false), &m->bvh);
  UT_CHECK(r.has_max && r.max.low <= 2 * kU && r.ball_diameter <= 2 * kU && r.min.low >= 0.98 * 2 * kU);
  /* thickness_at on a triangle 700 times the wall: its size is in the fit
   * test's slack, as in thickness() */
  const ThicknessAt a = thickness_at<double>(m->set, Placement(), double3(2 * kU, 2 * kU, 3 * kU), NONE, {}, &m->bvh);
  UT_CHECK(a.status == ThicknessStatus::Ok && a.sample.wall && a.sample.converged && a.sample.low <= 2 * kU &&
           a.sample.low >= 0.98 * 2 * kU && a.sample.high >= 2 * kU);
}

void box_ball()
{
  const auto m = box<double>({0, 0, 0}, {8, 12, 20});
  const Thickness r = thickness<double>(m->set, Placement(), opts(800), &m->bvh);
  UT_CHECK(r.has_ball && r.ball_diameter <= 8 * kU && r.ball_diameter >= 0.98 * 8 * kU);
  check_convex(*m, r, false, "box");
  check_min(r);
}

/* the largest ball lies in the solid: its centre is inside, and no triangle is
 * nearer than its radius */
void check_ball(const Model<double> &m, const Thickness &r, double least, double most, const char *what)
{
  UT_CHECK(r.status == ThicknessStatus::Ok && r.has_ball);
  double near = INFINITY;
  for (const uint32_t sd : m.set.sides) {
    const TessFace<double> e = m.tess.face(sd / 2);
    for (const auto &t : e.tris) {
      near = std::min(near, geom::point_triangle(r.ball_centre, e.pts[t[0]], e.pts[t[1]], e.pts[t[2]]).d);
    }
  }
  const uint32_t region = test::Oracle<double>(m.k).region(r.ball_centre);
  const bool inside = region != NONE && region != 0 && r.ball_diameter / 2 <= near * (1 + 1e-12);
  const bool ok = inside && r.ball_diameter >= least && r.ball_diameter <= most;
  UT_CHECK(ok);
  if (!ok) {
    fprintf(stderr, "  %s: a ball of %g units, %g from the boundary, %u walls\n", what, r.ball_diameter / kU, near / kU,
            r.walls);
  }
}

/* The largest ball needs no wall. Whether these solids have walls depends on
 * where the samples fall, so target_samples is fixed. */
void ball_without_walls()
{
  /* 4 x 3 x 3 */
  const auto block = box<double>({0, 0, 0}, {128, 96, 96});
  Thickness r = thickness<double>(block->set, Placement(), opts(2000, false), &block->bvh);
  UT_CHECK(r.walls == 0 && r.corners == r.sample_count && !r.has_min && !r.has_max);
  check_ball(*block, r, 0.967 * 96 * kU, 96 * kU, "block");
  /* a corner counts as 0 in the minimum; the ball is the same */
  ThicknessOptions o = opts(2000, false);
  o.corners_as_zero = true;
  const Thickness z = thickness<double>(block->set, Placement(), o, &block->bvh);
  UT_CHECK(z.has_min && z.min.low == 0 && !z.has_max && z.ball_diameter == r.ball_diameter);
  /* the ray method measures it, and has no ball */
  o = opts(2000, false);
  o.method = ThicknessMethod::Ray;
  const Thickness ray = thickness<double>(block->set, Placement(), o, &block->bvh);
  UT_CHECK(ray.has_min && near_rel(ray.min.low, 96 * kU, 1e-12) && !ray.has_ball);
  /* a square bar */
  const auto bar = box<double>({0, 0, 0}, {320, 32, 32});
  check_ball(*bar, thickness<double>(bar->set, Placement(), opts(2000, false), &bar->bvh), 0.96 * 32 * kU, 32 * kU, "bar");
  /* a block with a thin fin: the only walls are the fin's */
  const auto fin = prism({{{0, 0}, {96, 0}, {96, 40}, {160, 40}, {160, 46}, {96, 46}, {96, 96}, {0, 96}}}, 96, {30, 30, 30});
  r = thickness<double>(fin->set, Placement(), opts(2000, false), &fin->bvh);
  UT_CHECK(r.has_max && r.max.low < 10 * kU);
  check_ball(*fin, r, 0.9 * 96 * kU, 96 * kU, "fin");
}

/* a knife-edge wedge: a tip of about 19.5 degrees, the separation about 160 */
std::unique_ptr<Model<double>> wedge()
{
  return prism({{{0, 0}, {64, -11}, {64, 11}}}, 64, {40, 0, 32});
}

void knife_edge()
{
  const auto m = wedge();
  const Thickness r = thickness<double>(m->set, Placement(), opts(1500), &m->bvh);
  const int classed = check_convex(*m, r, false, "wedge");
  UT_CHECK(classed > 100);
  check_min(r);
  /* walls along the slanted faces, thin near the tip */
  UT_CHECK(r.has_min && r.min.wall && r.min.low < 4 * kU);
  int near_tip_walls = 0;
  for (const ThicknessSample &s : r.samples) {
    near_tip_walls += s.wall && s.point[0] < 16 * kU && std::fabs(s.point[2] - 32 * kU) < 24 * kU;
  }
  UT_CHECK(near_tip_walls > 10);
  /* the ray: s tan(theta) against the ball's 2 s tan(theta / 2) */
  ThicknessOptions o = opts(400);
  o.method = ThicknessMethod::Ray;
  const Thickness y = thickness<double>(m->set, Placement(), o, &m->bvh);
  check_convex(*m, y, true, "wedge, ray");
  UT_CHECK(y.has_min && y.min.low < r.min.high * 4);
}

void hexagon()
{
  const auto m = prism({{{20, 0}, {10, 17}, {-10, 17}, {-20, 0}, {-10, -17}, {10, -17}}}, 30, {0, 0, 15});
  const Thickness r = thickness<double>(m->set, Placement(), opts(1500), &m->bvh);
  check_convex(*m, r, false, "hexagon");
  check_min(r);
}

/* the material above a V-notch's apex is a wall: the top face's samples
 * there read about 4, and their contact is the apex edge, whose normals
 * differ by under 120 degrees */
void v_notch()
{
  const auto m = prism({{{0, 0}, {15, 0}, {32, 48}, {49, 0}, {64, 0}, {64, 52}, {0, 52}}}, 64, {4, 40, 32});
  const Thickness r = thickness<double>(m->set, Placement(), opts(2000), &m->bvh);
  check_min(r);
  UT_CHECK(r.has_min && r.min.wall && r.min.low >= 0.98 * 4 * kU && r.min.low <= 5.5 * kU);
  if (r.has_min) {
    fprintf(stderr, "  v-notch: min %.4g at (%.3g, %.3g, %.3g), %u samples, %d rounds\n", r.min.low / kU,
            r.min.point[0] / kU, r.min.point[1] / kU, r.min.point[2] / kU, r.sample_count, r.rounds);
  }
}

/* a 16-gon tube: walls about R cos(pi / 16) - r, no thin reading at creases */
void tube()
{
  const int n = 16;
  std::vector<UV> outer, inner;
  for (int i = 0; i < n; i++) {
    const double a = 2 * std::numbers::pi * i / n;
    outer.push_back({std::lround(64 * std::cos(a)), std::lround(64 * std::sin(a))});
    inner.push_back({std::lround(48 * std::cos(-a)), std::lround(48 * std::sin(-a))});
  }
  const auto m = prism({outer, inner}, 96, {56, 0, 48});
  const Thickness r = thickness<double>(m->set, Placement(), opts(3000), &m->bvh);
  check_min(r);
  const double wall = 64 * std::cos(std::numbers::pi / n) - 48;
  UT_CHECK(r.has_min && r.min.low >= 0.85 * wall * kU && r.min.low <= 16.5 * kU);
}

/* an L-bracket: its inner corner reads the leg, 8 */
void l_bracket()
{
  const auto m = prism({{{0, 0}, {48, 0}, {48, 8}, {8, 8}, {8, 48}, {0, 48}}}, 48, {4, 4, 24});
  const Thickness r = thickness<double>(m->set, Placement(), opts(2000), &m->bvh);
  check_min(r);
  UT_CHECK(r.has_min && r.min.low >= 0.98 * 8 * kU && r.min.low <= 8 * kU);
  int inner = 0, inner_walls = 0;
  for (const ThicknessSample &s : r.samples) {
    const double x = s.point[0] / kU, y = s.point[1] / kU, z = s.point[2] / kU;
    if (z > 12 && z < 36 && ((std::fabs(y - 8) < 1e-9 && x > 8 && x < 10) || (std::fabs(x - 8) < 1e-9 && y > 8 && y < 10))) {
      inner++;
      inner_walls += s.wall;
    }
  }
  UT_CHECK(inner > 0 && inner_walls == inner);
}

/* a web of 4 between two octagonal holes, thinnest at their vertices */
void web()
{
  const auto oct = [](int64_t cx, int64_t cy) {
    std::vector<UV> l;
    const int64_t v[8][2] = {{10, 0}, {7, -7}, {0, -10}, {-7, -7}, {-10, 0}, {-7, 7}, {0, 10}, {7, 7}}; /* clockwise */
    for (const auto &p : v) {
      l.push_back({cx + p[0], cy + p[1]});
    }
    return l;
  };
  const auto m = prism({{{0, 0}, {64, 0}, {64, 32}, {0, 32}}, oct(20, 16), oct(44, 16)}, 64, {2, 2, 32});
  const Thickness r = thickness<double>(m->set, Placement(), opts(3000), &m->bvh);
  check_min(r);
  UT_CHECK(r.has_min && r.min.low >= 0.98 * 4 * kU && r.min.low <= 4 * kU + 2 * r.spacing);
  fprintf(stderr, "  web: min %.4g, finest spacing %.3g, %u samples, %d rounds\n", r.min.low / kU,
          r.finest_spacing / kU, r.sample_count, r.rounds);
  /* every triangle gets a sample */
  std::vector<std::vector<bool>> seen(m->k.faces.capacity());
  for (const uint32_t s : m->set.sides) {
    seen[s / 2].assign(m->tess.face(s / 2).tris.size(), false);
  }
  for (const ThicknessSample &s : r.samples) {
    seen[s.side / 2][s.tri] = true;
  }
  int missing = 0;
  for (const auto &v : seen) {
    for (const bool b : v) {
      missing += !b;
    }
  }
  UT_CHECK(missing == 0);
  /* the same on one band */
  {
    litestl::task::ScopedBandCount one(1);
    const Thickness q = thickness<double>(m->set, Placement(), opts(3000), &m->bvh);
    bool same = q.samples.size() == r.samples.size() && q.min.low == r.min.low && q.max.low == r.max.low &&
                q.ball_diameter == r.ball_diameter;
    for (int i = 0; same && i < q.samples.size(); i++) {
      same = q.samples[i].low == r.samples[i].low && q.samples[i].high == r.samples[i].high &&
             q.samples[i].wall == r.samples[i].wall && q.samples[i].point == r.samples[i].point;
    }
    UT_CHECK(same);
  }
  /* refinement stops at min_spacing, and at max_samples */
  ThicknessOptions o = opts(3000, false);
  o.min_spacing = r.spacing / 2;
  const Thickness s = thickness<double>(m->set, Placement(), o, &m->bvh);
  UT_CHECK(s.finest_spacing >= o.min_spacing);
  o = opts(3000, false);
  o.max_samples = r.sample_count / 2 + 1;
  const Thickness c = thickness<double>(m->set, Placement(), o, &m->bvh);
  UT_CHECK(c.sample_count <= o.max_samples || c.rounds == 0);
}

/* bisection capped at two steps: unconverged samples, the minimum still the
 * least low */
void capped()
{
  const auto m = wedge();
  ThicknessOptions o = opts(400);
  o.max_steps = 2;
  const Thickness r = thickness<double>(m->set, Placement(), o, &m->bvh);
  UT_CHECK(r.unconverged > 0);
  check_min(r);
  check_convex(*m, r, false, "wedge, capped");
}

/* a similarity scales and moves; a shear is refused */
void placements()
{
  const auto m = box<double>({0, 0, 0}, {64, 64, 4});
  Placement p;
  /* twice a quarter turn about z, then a move */
  p.m[0][0] = 0, p.m[0][1] = -2, p.m[1][0] = 2, p.m[1][1] = 0, p.m[2][2] = 2;
  p.m[0][3] = 5, p.m[1][3] = -3, p.m[2][3] = 1;
  const Thickness r = thickness<double>(m->set, p, opts(400), &m->bvh);
  UT_CHECK(r.status == ThicknessStatus::Ok && r.min.low <= 8 * kU && r.min.low >= 0.98 * 8 * kU);
  /* the minimum's point lies on the placed plate: z in {1, 1 + 8 kU} or inside */
  UT_CHECK(r.min.point[2] >= 1 - 1e-12 && r.min.point[2] <= 1 + 8 * kU + 1e-12);
  Placement sh;
  sh.m[0][1] = 0.5;
  UT_CHECK(thickness<double>(m->set, sh, opts(400), &m->bvh).status == ThicknessStatus::NotSimilar);
  /* not a solid */
  const SurfaceSet<double> open = surface_of_complex<double>(m->k, m->tess);
  UT_CHECK(thickness<double>(open, Placement(), opts(400), &m->bvh).status == ThicknessStatus::NotSolid);
  /* a face to sample that isn't on the boundary */
  const uint32_t bad[1] = {9999};
  ThicknessOptions o = opts(400);
  o.faces = std::span<const uint32_t>(bad, 1);
  UT_CHECK(thickness<double>(m->set, Placement(), o, &m->bvh).status == ThicknessStatus::BadFaces);
  /* only the top face sampled: still w, the whole solid blocking */
  const std::vector<Plane> pl = planes(*m);
  uint32_t top = NONE;
  for (const uint32_t s : m->set.sides) {
    if (pl[s / 2].m[2] < -0.5) {
      top = s / 2;
    }
  }
  const uint32_t one[1] = {top};
  o.faces = std::span<const uint32_t>(one, 1);
  const Thickness t = thickness<double>(m->set, Placement(), o, &m->bvh);
  bool only = t.sample_count > 0;
  for (const ThicknessSample &s : t.samples) {
    only = only && s.side / 2 == top;
  }
  UT_CHECK(t.status == ThicknessStatus::Ok && only && t.min.low <= 4 * kU && t.min.low >= 0.98 * 4 * kU);
}

void at_a_point()
{
  const auto m = box<double>({0, 0, 0}, {64, 64, 4});
  const double w = 4 * kU;
  ThicknessAt a = thickness_at<double>(m->set, Placement(), double3(30 * kU, 31 * kU, 9 * kU), NONE, {}, &m->bvh);
  UT_CHECK(a.status == ThicknessStatus::Ok && a.sample.low <= w && a.sample.high >= w && a.sample.wall && !a.moved);
  UT_CHECK(std::fabs(a.sample.point[2] - w) < 1e-12 && a.sample.has_opposite && std::fabs(a.sample.opposite[2]) < 1e-9);
  UT_CHECK(std::fabs(a.centre[2] - w / 2) < 0.01 * w);
  /* beyond the top's corner: projected onto it, moved inside */
  a = thickness_at<double>(m->set, Placement(), double3(-5 * kU, -5 * kU, 9 * kU), NONE, {}, &m->bvh);
  UT_CHECK(a.status == ThicknessStatus::Ok && a.moved && a.sample.low >= 0 && !a.sample.wall);
  /* a face that isn't the set's; a point that isn't finite */
  UT_CHECK(thickness_at<double>(m->set, Placement(), double3(0, 0, 0), 9999, {}, &m->bvh).status ==
           ThicknessStatus::BadPoint);
  UT_CHECK(thickness_at<double>(m->set, Placement(), double3(NAN, 0, 0), NONE, {}, &m->bvh).status ==
           ThicknessStatus::BadPoint);
}

/* a plate tilted by 45 degrees (between z = x and z = x + 2, so sqrt(2)
 * thick) whose top is a 16 m face with a hole of one unit at the frame's
 * origin, filled by a second, coplanar face. thickness_at at the small
 * face's corner moves 10^-6 of its triangle's size (6 nm) inside: there the
 * big face's point-triangle bound has an error (about 2^-46 of 16 m) above
 * the small triangle's slack (2^-42 of a few mm), and the tilted triangle's
 * box doesn't prune it, so only leaving the tangent plane's triangles out
 * lets the ball fit */
void coplanar_neighbour()
{
  test::GridBuilder<double> g;
  const int64_t L = 2048;
  const auto at = [](int64_t x, int64_t y, bool top) { return I3{x, y, x + (top ? 2 : 0)}; };
  g.face({{at(-L, -L, 1), at(L, -L, 1), at(L, L, 1), at(-L, L, 1)}, {at(0, 0, 1), at(0, 1, 1), at(1, 1, 1), at(1, 0, 1)}});
  g.face({{at(0, 0, 1), at(1, 0, 1), at(1, 1, 1), at(0, 1, 1)}});
  g.face({{at(-L, -L, 0), at(-L, L, 0), at(L, L, 0), at(L, -L, 0)}});
  g.face({{at(-L, -L, 0), at(L, -L, 0), at(L, -L, 1), at(-L, -L, 1)}});
  g.face({{at(-L, L, 0), at(-L, L, 1), at(L, L, 1), at(L, L, 0)}});
  g.face({{at(-L, -L, 0), at(-L, -L, 1), at(-L, L, 1), at(-L, L, 0)}});
  g.face({{at(L, -L, 0), at(L, L, 0), at(L, L, 1), at(L, -L, 1)}});
  Model<double> m(g, {5, 5, 6});
  const double w = std::sqrt(2.0) * kU;
  uint32_t small = NONE;
  for (const uint32_t sd : m.set.sides) {
    const TessFace<double> e = m.tess.face(sd / 2);
    if (e.box_max[0] - e.box_min[0] == kU && e.box_max[1] - e.box_min[1] == kU) {
      small = sd / 2;
    }
  }
  UT_CHECK(small != NONE);
  const ThicknessAt a = thickness_at<double>(m.set, Placement(), double3(0.5 * kU, 0, 3.5 * kU), small, {}, &m.bvh);
  UT_CHECK(a.status == ThicknessStatus::Ok && a.moved && a.sample.low <= w * (1 + 1e-12) && a.sample.low >= 0.98 * w &&
           a.sample.wall);
}

void other_types()
{
  {
    const auto m = box<geom::Lattice>({0, 0, 0}, {64, 64, 4});
    const double q = m->k.frame.quantum();
    const Thickness r = thickness<geom::Lattice>(m->set, Placement(), opts(400), &m->bvh);
    UT_CHECK(r.status == ThicknessStatus::Ok && r.min.low <= 4 * q && r.min.low >= 0.98 * 4 * q);
    check_convex(*m, r, false, "lattice");
  }
  {
    const auto m = box<float>({0, 0, 0}, {64, 64, 4});
    const Thickness r = thickness<float>(m->set, Placement(), opts(400), &m->bvh);
    UT_CHECK(r.status == ThicknessStatus::Ok && r.min.low <= 4 * kU && r.min.low >= 0.98 * 4 * kU);
  }
  /* the knife-edge wedge in both */
  {
    const auto m = prism<geom::Lattice>({{{0, 0}, {64, -11}, {64, 11}}}, 64, {40, 0, 32});
    const Thickness r = thickness<geom::Lattice>(m->set, Placement(), opts(600), &m->bvh);
    UT_CHECK(r.status == ThicknessStatus::Ok && check_convex(*m, r, false, "lattice wedge") > 50);
  }
  {
    const auto m = prism<float>({{{0, 0}, {64, -11}, {64, 11}}}, 64, {40, 0, 32});
    const Thickness r = thickness<float>(m->set, Placement(), opts(600), &m->bvh);
    UT_CHECK(r.status == ThicknessStatus::Ok && check_convex(*m, r, false, "float wedge") > 50);
  }
}

/* no two samples at one point, even where a face's edges lie on the
 * lattice's lines */
void distinct_samples()
{
  for (const uint32_t n : {96u, 100u, 384u, 1536u}) {
    const auto m = box<double>({0, 0, 0}, {64, 64, 4});
    const Thickness r = thickness<double>(m->set, Placement(), opts(n), &m->bvh);
    std::vector<std::array<double, 3>> ps;
    for (const ThicknessSample &s : r.samples) {
      ps.push_back({s.point[0], s.point[1], s.point[2]});
    }
    std::sort(ps.begin(), ps.end());
    UT_CHECK(std::adjacent_find(ps.begin(), ps.end()) == ps.end());
  }
}

/* nearest() against every triangle */
void nearest_brute()
{
  SplitMix64 rng(7);
  const auto m = prism({{{0, 0}, {40, -9}, {64, 5}, {30, 30}, {-6, 20}}, {{10, 8}, {12, 14}, {20, 10}}}, 12, {2, 2, 6});
  PlacedTree pt;
  Placement turn;
  const double c = 0.6, s = 0.8;
  turn.m[0][0] = c, turn.m[0][1] = -s, turn.m[1][0] = s, turn.m[1][1] = c, turn.m[0][3] = 0.25;
  placed_triangles<double>(m->set, PlaceMap::common(turn), pt);
  int bad = 0;
  for (int it = 0; it < 300; it++) {
    const double3 x((double(rng.below(1000)) / 1000 * 90 - 15) * kU, (double(rng.below(1000)) / 1000 * 60 - 15) * kU,
                    (double(rng.below(1000)) / 1000 * 30 - 9) * kU);
    double best = INFINITY;
    for (const uint32_t sd : m->set.sides) {
      const TessFace<double> e = m->tess.face(sd / 2);
      for (const auto &t : e.tris) {
        best = std::min(best, geom::point_triangle(x, e.pts[t[0]], e.pts[t[1]], e.pts[t[2]]).d);
      }
    }
    const NearestPoint a = nearest<double>(m->set, m->bvh, x);
    const NearestPoint b = nearest<double>(m->set, pt, turn.apply(x));
    /* the rounding level of these magnitudes (under a metre) */
    const double tol = 0x1p-48;
    const bool ok = a.found && b.found && a.low <= best && best <= a.high && b.low <= best + tol &&
                    best <= b.high + tol && a.high - a.low < 0x1p-46 && std::fabs(a.distance - best) < tol;
    if (!ok && bad++ < 3) {
      fprintf(stderr, "  nearest: %.17g [%.17g, %.17g] placed [%.17g, %.17g]\n", best, a.low, a.high, b.low, b.high);
    }
    /* within a max_distance below it: not found, and low says so */
    const NearestPoint z = nearest<double>(m->set, m->bvh, x, best * 0.5);
    UT_CHECK(!z.found && z.low <= best && z.low >= best * 0.5 - tol);
  }
  UT_CHECK(bad == 0);
}

/* sliver triangles in the wedge's slanted face, evaluated directly with a
 * tight bracket. A triangle with an angle of about 10^-6 may have a normal
 * off by eps_n, about 10^-8, so the ball's centre leaves the exact normal
 * line by that much of r, and the opposite face, at 160 degrees, moves at
 * first order. These corners are exact, so their computed normal isn't off:
 * it is set off by 0.9 eps_n, in a random direction across the face, the
 * worst the bound allows. The low must still be below the oracle's and the
 * high above it */
void sliver()
{
  namespace d = thickness_detail;
  const auto m = wedge();
  const std::vector<Plane> pl = planes(*m);
  const std::vector<uint32_t> fs = faces_of(*m);
  uint32_t own = NONE, own_side = 0;
  for (const uint32_t sd : m->set.sides) {
    if (pl[sd / 2].m[1] > 0.5) {
      own = sd / 2;
      own_side = sd;
    }
  }
  UT_CHECK(own != NONE);
  const sides::BvhSide<double> side(m->set, m->bvh);
  d::Ctx cx;
  cx.opt.rel_width = 1e-13;
  cx.opt.max_steps = 400;
  cx.r_max = 11 * kU;
  SplitMix64 rng(11);
  int bad = 0;
  /* a point (64 s, -11 s, z) units is exactly on the face */
  const auto at = [](double s_, double z_) { return double3(64 * s_ * kU, -11 * s_ * kU, z_ * kU); };
  for (int it = 0; it < 40; it++) {
    const double sa = 0.125 + double(rng.below(64)) / 128;
    const double za = 8 + double(rng.below(48));
    const double eps = (rng.below(2) ? 1 : -1) * std::ldexp(1.0, -14 - int(rng.below(4)));
    double3 q[3] = {at(sa, za), at(sa + 0.25, za), at(sa + 0.25, za + eps)};
    if (rng.below(2)) {
      std::swap(q[1], q[2]);
    }
    d::BTri b = d::make_btri(q, own_side, 0);
    if (d::dot(b.n, pl[own].m) < 0) {
      b = d::make_btri(q, own_side ^ 1, 0);
    }
    {
      const double3 t1 = double3(64, -11, 0) * (1 / std::sqrt(64.0 * 64 + 11 * 11)), t2(0, 0, 1);
      const double a = double(rng.below(1 << 20)) / (1 << 20) * 2 * std::numbers::pi;
      const double3 off = (t1 * std::cos(a) + t2 * std::sin(a)) * (0.9 * b.eps_n);
      b.n = b.n + off;
      b.n = b.n * (1 / d::norm(b.n));
    }
    const double3 p = (q[0] + q[1] + q[2]) * (1.0 / 3);
    const Truth t = truth(pl, fs, own, p);
    const d::Eval ev = d::evaluate(side, cx, b, p);
    /* a ball just under the truth can't fail certifiably, however its
     * centre is off */
    const d::FitResult f = d::fit(side, b, p, t.r * (1 - 1e-12));
    const bool ok = ev.lo <= t.r * (1 + 1e-15) && ev.hi >= t.r * (1 - 1e-15) && ev.lo >= t.r * (1 - 1e-6) && !f.fails;
    if (!ok && bad++ < 3) {
      fprintf(stderr, "  sliver: [%.17g, %.17g] want %.17g (eps_n %g)\n", ev.lo, ev.hi, t.r, b.eps_n);
    }
  }
  UT_CHECK(bad == 0);
  /* a ray out of the solid misses: no value, not a wall */
  {
    const auto bx = box<double>({0, 0, 0}, {8, 8, 8});
    const sides::BvhSide<double> bs(bx->set, bx->bvh);
    const double3 c3[3] = {double3(0, 0, 8 * kU), double3(8 * kU, 0, 8 * kU), double3(0, 8 * kU, 8 * kU)};
    d::BTri tb = d::make_btri(c3, 0, 0);
    tb.n = double3(0, 0, 1); /* up, out of the box */
    d::Ctx rc;
    rc.opt.method = ThicknessMethod::Ray;
    rc.r_max = 4 * kU;
    const d::Eval ev = d::evaluate(bs, rc, tb, double3(2 * kU, 2 * kU, 8 * kU));
    UT_CHECK(!ev.wall && !ev.converged && !ev.contact.has);
  }
}

/* coplanar_neighbour turned by 0.3 rad about z, its corners rounded: the big
 * face is no longer exactly in the small one's plane, and its point-triangle
 * bound's error (about 12 u of 16 m) is above the small triangle's slack, so
 * only the plane's bound, whose error is relative to the distance, lets the
 * ball fit */
void rotated_neighbour()
{
  test::GridBuilder<double> g;
  const int64_t L = 2048;
  const double cs = std::cos(0.3), sn = std::sin(0.3);
  const auto rot = [&](const double3 &x) { return double3(cs * x[0] - sn * x[1], sn * x[0] + cs * x[1], x[2]); };
  const auto at = [&](int64_t x, int64_t y, bool top) {
    const I3 k{x, y, x + (top ? 2 : 0)};
    if (!g.vkeys.count(k)) {
      const double3 v = rot(double3(double(k[0]) * kU, double(k[1]) * kU, double(k[2]) * kU));
      g.vkeys[k] = g.b.vertex(ident::derive_generator(g.root, "v", k[0], k[1], k[2]), geom::Point<double>(v[0], v[1], v[2]));
    }
    return k;
  };
  g.face({{at(-L, -L, 1), at(L, -L, 1), at(L, L, 1), at(-L, L, 1)}, {at(0, 0, 1), at(0, 1, 1), at(1, 1, 1), at(1, 0, 1)}});
  g.face({{at(0, 0, 1), at(1, 0, 1), at(1, 1, 1), at(0, 1, 1)}});
  g.face({{at(-L, -L, 0), at(-L, L, 0), at(L, L, 0), at(L, -L, 0)}});
  g.face({{at(-L, -L, 0), at(L, -L, 0), at(L, -L, 1), at(-L, -L, 1)}});
  g.face({{at(-L, L, 0), at(-L, L, 1), at(L, L, 1), at(L, L, 0)}});
  g.face({{at(-L, -L, 0), at(-L, -L, 1), at(-L, L, 1), at(-L, L, 0)}});
  g.face({{at(L, -L, 0), at(L, L, 0), at(L, L, 1), at(L, -L, 1)}});
  BuildPolicy pol;
  pol.allow_projectable_faces = true; /* the rounded corners aren't exactly planar */
  Model<double> m(g, rot(double3(5 * kU, 5 * kU, 6 * kU)), 0, pol);
  uint32_t small = NONE;
  double least = INFINITY;
  for (const uint32_t sd : m.set.sides) {
    const TessFace<double> e = m.tess.face(sd / 2);
    const double size = e.box_max[0] - e.box_min[0];
    if (size < least) {
      least = size;
      small = sd / 2;
    }
  }
  const double w = std::sqrt(2.0) * kU;
  const ThicknessAt a = thickness_at<double>(m.set, Placement(), rot(double3(0.5 * kU, 0, 3.5 * kU)), small, {}, &m.bvh);
  UT_CHECK(a.status == ThicknessStatus::Ok && a.sample.low <= w * (1 + 1e-12) && a.sample.low >= 0.98 * w &&
           a.sample.wall);
  if (!(a.sample.low >= 0.98 * w)) {
    fprintf(stderr, "  rotated: [%.17g, %.17g] want %.17g\n", a.sample.low, a.sample.high, w);
  }
}

} // namespace

int main()
{
  nearest_brute();
  plate();
  long_plate();
  box_ball();
  ball_without_walls();
  knife_edge();
  hexagon();
  v_notch();
  tube();
  l_bracket();
  web();
  capped();
  placements();
  at_a_point();
  coplanar_neighbour();
  other_types();
  distinct_samples();
  sliver();
  rotated_neighbour();
  return ut_test_end();
}
