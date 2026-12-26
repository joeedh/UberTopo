/* deviation_bound() where the surface has joints (docs/debugging/numerics.md, "A straight line on a road over a
 * joint"):
 *  - a straight line on a road or a slope over a joint is accepted with a bound close to what samples show, and
 *    refused when the tolerance is below that, or when the edge lies elsewhere;
 *  - a jump of a slope's gradient, and a bump between two joints that are next to each other, are never missed;
 *  - curved edges (a graph2 on a slope, an implicit line on a heightfield) keep every bit of their bounds. The
 *    kept number was made before the proof was corrected. */

#include <bit>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <memory>
#include <vector>

#include "litestl/util/hash.h"
#include "ubertopo/curves/alignment.h"
#include "ubertopo/curves/cesaro.h"
#include "ubertopo/curves/deviation.h"
#include "ubertopo/curves/heightfield.h"
#include "ubertopo/curves/offset.h"
#include "ubertopo/curves/road.h"
#include "ubertopo/curves/slope.h"
#include "ubertopo/ident/id.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::curves;

namespace {

Poly poly(std::initializer_list<double> c)
{
  return Poly::exact(c);
}

/* x moved by k steps of the last bit */
double ulps(double x, int k)
{
  for (; k > 0; k--) {
    x = std::nextafter(x, 1e300);
  }
  for (; k < 0; k++) {
    x = std::nextafter(x, -1e300);
  }
  return x;
}

Fn1D function(const std::vector<double> &breaks, const std::vector<Poly> &pieces)
{
  util::Vector<double, 2> b;
  util::Vector<Poly, 1> p;
  for (const double x : breaks) {
    b.append(x);
  }
  for (const Poly &one : pieces) {
    p.append(one);
  }
  Fn1D out;
  UT_CHECK(Fn1D::make(b, p, out) == nullptr);
  return out;
}

/* A surface along a line. */
struct World {
  attr::PoolStore store;
  attr::PoolRef line;
  util::UniquePtr<SurfaceEval> surface_of;

  explicit World(const std::vector<CesaroSegment> &segments)
  {
    register_pools(store);
    util::Vector<CesaroSegment, 4> all;
    for (const CesaroSegment &s : segments) {
      all.append(s);
    }
    Cesaro2 c;
    UT_CHECK(Cesaro2::make(0, 0, 0, all, c) == nullptr);
    line = store.intern<Cesaro2Pool>(pool_id(cesaro2_kind()), std::move(c));
  }
  void road(const Fn1D &b0, const Fn1D &b1, const Fn1D &z0, const Fn1D &z1)
  {
    util::Vector<Fn1D, 2> b, z;
    b.append(b0);
    b.append(b1);
    z.append(z0);
    z.append(z1);
    Road3 r;
    UT_CHECK(Road3::make(store, line, b, z, r) == nullptr);
    surface_of = surface(store, store.intern<Road3Pool>(pool_id(road3_kind()), std::move(r)));
  }
  void slope(const Fn1D &b, const Fn1D &z, const Fn1D &g, double reach)
  {
    Slope3 r;
    UT_CHECK(Slope3::make(store, line, b, z, g, 1, reach, r) == nullptr);
    surface_of = surface(store, store.intern<Slope3Pool>(pool_id(slope3_kind()), std::move(r)));
  }
};

/* The straight edge between two points of the surface, and the straight line between them on it. */
struct Straight {
  const World &w;
  PcurveGeom on;
  DeviationEdge edge;

  Straight(const World &world, double u0, double v0, double u1, double v1) : w(world)
  {
    on.chord = std::make_unique<Segment2>();
    UT_CHECK(Segment2::make(u0, v0, u1, v1, *on.chord) == nullptr);
    on.segment = on.chord.get();
    on.eval = on.chord->evaluator();
    on.pe = on.eval->eval_error();
    const Side first = u1 > u0 ? Side::Above : Side::Below, last = u1 > u0 ? Side::Below : Side::Above;
    w.surface_of->eval_piece(u0, v0, 0, &edge.p0, 0, first);
    w.surface_of->eval_piece(u1, v1, 0, &edge.p1, 0, last);
  }
  double bound(double tol) const
  {
    return deviation_bound(edge, on, *w.surface_of, 0, 0, 1, tol);
  }
  /* the largest distance that samples find */
  double seen() const
  {
    double most = 0;
    for (int i = 0; i <= 4000; i++) {
      const double at = i / 4000.0;
      Vec<2> q;
      on.eval->eval(at, 0, &q, Side::Above);
      Vec<3> s;
      w.surface_of->eval_piece(q[0], q[1], 0, &s, 0);
      const Vec<3> p = edge.point(at, Side::Above);
      const double x = p[0] - s[0], y = p[1] - s[1], z = p[2] - s[2];
      most = std::max(most, std::sqrt(x * x + y * y + z * z));
    }
    return most;
  }
};

/* Accepted with a bound within 2% of what samples show, and refused 1% below that and when it is moved up. */
void check_straight(const char *what, const World &w, double u0, double v0, double u1, double v1)
{
  Straight e(w, u0, v0, u1, v1);
  const double seen = e.seen(), bound = e.bound(std::max(1.02 * seen, 1e-9));
  const bool accepted = std::isfinite(bound) && bound >= 0.999 * seen;
  const bool refused = seen < 1e-6 || !std::isfinite(e.bound(0.99 * seen));
  e.edge.p0[2] += 0.01;
  e.edge.p1[2] += 0.01;
  const bool moved_refused = !std::isfinite(e.bound(0.0099));
  if (!accepted || !refused || !moved_refused) {
    printf("%s: seen %.9g, bound %.9g, refused when too small %d, when moved %d\n", what, seen, bound, int(refused),
           int(moved_refused));
  }
  UT_CHECK(accepted);
  UT_CHECK(refused);
  UT_CHECK(moved_refused);
}

/* A line, a transition, an arc, a transition and a line. Joints at 100, 130, 190 and 220. */
void test_road_joints()
{
  const double bend = 1.0 / 100, rate = 1.0 / (100 * 30), length = 320;
  World w({{100, poly({0})}, {30, poly({0, rate})}, {60, poly({bend})}, {30, poly({bend, -rate})}, {100, poly({0})}});
  w.road(Fn1D::constant(-4, 0, length), Fn1D::constant(4, 0, length), Fn1D::constant(0, 0, length),
         Fn1D::constant(0.2, 0, length));
  check_straight("across line|transition", w, 98.3, -3, 101.9, 3);
  check_straight("the same, backwards", w, 101.9, 3, 98.3, -3);
  check_straight("the joint at the middle", w, 98, -3, 102, 3);
  check_straight("starts at transition|arc", w, 130, -3, 133, 2);
  check_straight("ends at the joint", w, 127, -3, 130, 2);
  check_straight("ends one step past the joint", w, 127, -3, ulps(130, 1), 2);
  check_straight("over two joints", w, 97, -3, 133, 3);
  check_straight("along the road", w, 126, 2, 136, 2);
  check_straight("across, u moves three steps around the joint", w, ulps(130, -1), -4, ulps(130, 2), 4);
  check_straight("across, at the joint", w, 130, -4, 130, 4);

  World sharp({{100, poly({0})}, {100, poly({bend})}});
  sharp.road(Fn1D::constant(-4, 0, 200), Fn1D::constant(4, 0, 200), Fn1D::constant(0, 0, 200),
             Fn1D::constant(0, 0, 200));
  check_straight("line|arc without a transition", sharp, 98.1, -3, 102.7, 3);
}

/* The gradient of a slope jumps at @p joint from -0.5 to 0.5. The edge lies in the upper plane, so just before the
 * joint it is as far above the lower one as it is from the hinge. */
bool misses_jump(double joint, double u0, double u1)
{
  World w({{4000, poly({0})}});
  w.slope(Fn1D::constant(0, 0, 4000), Fn1D::constant(0, 0, 4000),
          function({0, joint, 4000}, {poly({-0.5}), poly({0.5})}), 20);
  const double real = 10 * (joint - u0) / (u1 - u0);
  return std::isfinite(Straight(w, u0, 0, u1, 10).bound(0.5 * real));
}

void test_slope_jump()
{
  UT_CHECK(!misses_jump(306.57952649999999, 2.7400000000000002, 1208.5495265));
  int wrong = 0;
  for (int i = 0; i < 2000; i++) {
    const double joint = 300 + i * 0.7310585;
    wrong += misses_jump(joint, 1.37 * (i % 7), joint + 101.13 + 200.21 * (i % 5));
  }
  UT_CHECK(wrong == 0);
}

/* A bump one metre high between two joints that are one or two steps of the last bit apart. */
void test_thin_bump()
{
  int wrong = 0;
  for (const int width : {1, 2}) {
    for (int i = 0; i < 500; i++) {
      const double x = 1100 + i * 1.7310585, end = ulps(x, width), d = end - x;
      World w({{4000, poly({0})}});
      const Fn1D z = function({0, x, end, 4000}, {poly({0}), poly({0, 4 / d, -4 / d / d}), poly({0})});
      w.road(Fn1D::constant(-4, 0, 4000), Fn1D::constant(4, 0, 4000), z, z);
      wrong += std::isfinite(Straight(w, 0.3 + 0.01 * i, -1, 1990.7 + i, 1).bound(0.01));
    }
  }
  UT_CHECK(wrong == 0);
}

/* The same numbers with every compiler. */
struct Random {
  uint64_t state;
  double between(double a, double b)
  {
    uint64_t z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return a + (b - a) * (double((z ^ (z >> 31)) >> 11) * 0x1p-53);
  }
};

struct CurvedBounds {
  ident::Hasher128 hash{ident::DomainTag::Content};
  int calls = 0, finite = 0;

  void add(double bound)
  {
    calls++;
    finite += std::isfinite(bound);
    hash.u64(std::bit_cast<uint64_t>(bound));
  }
};

/* One edge along a slope's outer border, against the slope and against rough ground. */
void add_curved(Random &r, CurvedBounds &out)
{
  World w({{r.between(20, 60), poly({0})},
           {30, poly({0, r.between(-1, 1) / 6000})},
           {r.between(20, 60), poly({r.between(-1, 1) / 200})},
           {30, poly({0})}});
  const double length = w.store.try_get<Cesaro2Pool>(w.line)->length();
  const double x = r.between(0.2, 0.5) * length, y = r.between(0.5, 0.8) * length, g = r.between(-1, 1);
  const Fn1D z = function({0, y, length}, {poly({0, 0.01}), poly({0.01 * y, -0.02})});
  const double after = r.between(0, 1) < 0.5 ? g : g + 0.1;
  w.slope(Fn1D::constant(4, 0, length), z, function({0, x, length}, {poly({g}), poly({after})}), 20);

  const Fn1D t = function({0, x, length}, {poly({5, 0.01, 1e-4}), poly({5 + 0.01 * x + 1e-4 * x * x, 0.02})});
  Offset2 offset;
  UT_CHECK(Offset2::make(w.store, w.line, t, offset) == nullptr);
  const attr::PoolRef border = w.store.intern<Offset2Pool>(pool_id(offset2_kind()), std::move(offset));
  Fn1D beyond, height;
  Fn1D::add(t, Fn1D::constant(-4, 0, length), beyond);
  Fn1D::mul(beyond, Fn1D::constant(g, 0, length), beyond);
  Fn1D::add(beyond, z, height);
  if (r.between(0, 1) < 0.5) {
    Fn1D::add(height, function({0, length}, {poly({r.between(-1, 1) * 1e-3, 1e-5})}), height);
  }
  Alignment3 path;
  UT_CHECK(Alignment3::make(w.store, border, height, path) == nullptr);
  const attr::PoolRef curve = w.store.intern<Alignment3Pool>(pool_id(alignment3_kind()), std::move(path));
  const util::UniquePtr<Curve3> carrier = curve3(w.store, curve);
  DeviationEdge edge;
  edge.carrier = carrier.get();

  Graph2 graph;
  Graph2::make(t, graph);
  PcurveGeom on_slope;
  on_slope.eval = graph.evaluator();
  on_slope.graph = &graph;
  on_slope.pe = on_slope.eval->eval_error();

  Heightfield ground;
  util::Vector<double> heights;
  for (int i = 0; i < 80 * 80; i++) {
    heights.append(r.between(-0.01, 0.01));
  }
  UT_CHECK(Heightfield::make(-100, -200, 5, 80, 80, heights, ground) == nullptr);
  const HeightfieldView view(&ground);
  PcurveGeom on_ground;
  on_ground.eval =
      util::UniquePtr<Curve2>(litestl::alloc::New<XYOfCurve>("xy", curve3(w.store, curve).release()));
  on_ground.implicit = true;
  on_ground.pe = on_ground.eval->eval_error();

  for (int i = 0; i < 8; i++) {
    double from = r.between(0, length), to = r.between(0, length);
    from = r.between(0, 1) < 0.3 ? x : from;
    if (from > to) {
      std::swap(from, to);
    }
    const int exponent = int(r.between(-20, 5)); /* first: compilers call a call's arguments in different orders */
    const double tol = std::ldexp(r.between(1, 2), exponent);
    out.add(deviation_bound(edge, on_slope, *w.surface_of, 0, from, to, tol));
    out.add(deviation_bound(edge, on_ground, view, 0, from, to, tol));
  }
}

void test_curved_edges_kept()
{
  Random r{5};
  CurvedBounds all;
  for (int i = 0; i < 150; i++) {
    add_curved(r, all);
  }
  const ident::PersistentId hash = all.hash.finish();
  constexpr uint64_t kLo = 0x6560f10c877a273aull, kHi = 0xbcce22890e4b2d60ull;
  constexpr int kFinite = 1072;
  if (hash.lo != kLo || hash.hi != kHi || all.finite != kFinite) {
    printf("curved edges: %d calls, %d finite, 0x%016llx 0x%016llx\n", all.calls, all.finite,
           (unsigned long long)hash.lo, (unsigned long long)hash.hi);
  }
  UT_CHECK(hash.lo == kLo && hash.hi == kHi && all.finite == kFinite);
}

} // namespace

int main()
{
  test_road_joints();
  test_slope_jump();
  test_thin_bump();
  test_curved_edges_kept();
  return ut_test_end();
}
