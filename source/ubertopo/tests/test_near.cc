/* FaceQuery::any_within (plan 2026-12-20-occupancy-at-point, "Near a face").
 *
 * The oracle is the Euclidean distance from p to every triangle of T(f), by
 * brute force. The cube of half-width eps holds the ball of radius eps and
 * lies in the ball of radius eps sqrt(3), so:
 *  - a triangle within eps: Near;
 *  - none within eps sqrt(3), with a little room: Clear (the margins are
 *    small, so the test isn't Near far beyond the cube);
 *  - between the two, either.
 * Points: on random triangles, pushed off them by multiples of eps, at random
 * in the model's box, and on grid points next to faces; eps over many scales.
 * Also faces without T(f), Stale and OutOfRange. */

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "gen/buildings.h"
#include "support/edit_fixture.h"
#include "support/locate_oracle.h"
#include "support/splitmix64.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/query/face_query.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::I3;
using test::Oracle;

namespace {

using D3 = std::array<double, 3>;

D3 sub(const D3 &a, const D3 &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}
double dot(const D3 &a, const D3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}
D3 axpy(const D3 &a, double t, const D3 &d)
{
  return {a[0] + t * d[0], a[1] + t * d[1], a[2] + t * d[2]};
}

/* the point of triangle abc nearest to p (Ericson, Real-Time Collision
 * Detection, 5.1.5) */
D3 closest_on_triangle(const D3 &p, const D3 &a, const D3 &b, const D3 &c)
{
  const D3 ab = sub(b, a), ac = sub(c, a), ap = sub(p, a);
  const double d1 = dot(ab, ap), d2 = dot(ac, ap);
  if (d1 <= 0 && d2 <= 0) {
    return a;
  }
  const D3 bp = sub(p, b);
  const double d3 = dot(ab, bp), d4 = dot(ac, bp);
  if (d3 >= 0 && d4 <= d3) {
    return b;
  }
  const double vc = d1 * d4 - d3 * d2;
  if (vc <= 0 && d1 >= 0 && d3 <= 0) {
    return axpy(a, d1 / (d1 - d3), ab);
  }
  const D3 cp = sub(p, c);
  const double d5 = dot(ab, cp), d6 = dot(ac, cp);
  if (d6 >= 0 && d5 <= d6) {
    return c;
  }
  const double vb = d5 * d2 - d1 * d6;
  if (vb <= 0 && d2 >= 0 && d6 <= 0) {
    return axpy(a, d2 / (d2 - d6), ac);
  }
  const double va = d3 * d6 - d5 * d4;
  if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
    return axpy(b, (d4 - d3) / ((d4 - d3) + (d5 - d6)), sub(c, b));
  }
  const double denom = 1 / (va + vb + vc);
  return axpy(axpy(a, vb * denom, ab), vc * denom, ac);
}

template <geom::CoordType C> D3 dbl(const geom::Point<C> &p)
{
  using T = geom::CoordTraits<C>;
  return {T::to_double(p[0]), T::to_double(p[1]), T::to_double(p[2])};
}

/* the distance from p to the nearest triangle of any face */
template <geom::CoordType C> double distance(const Oracle<C> &o, const D3 &p)
{
  double best = INFINITY;
  for (const auto &face : o.tris) {
    for (const auto &t : face) {
      const D3 q = closest_on_triangle(p, dbl<C>(t[0]), dbl<C>(t[1]), dbl<C>(t[2]));
      const D3 d = sub(p, q);
      best = std::min(best, std::sqrt(dot(d, d)));
    }
  }
  return best;
}

struct Counts {
  int bad = 0, near = 0, clear = 0, between = 0;
};

template <geom::CoordType C>
void check(const Oracle<C> &o, const FaceQuery<C> &fq, const geom::Point<C> &p, double eps, Counts &n)
{
  const NearStatus got = fq.any_within(p, eps);
  const double d = distance(o, dbl<C>(p));
  /* the oracle's own rounding, relative to the coordinates */
  const D3 pd = dbl<C>(p);
  const double slack = 0x1p-40 * (1 + std::max({std::abs(pd[0]), std::abs(pd[1]), std::abs(pd[2])}));
  bool ok = true;
  if (d <= eps - slack) {
    ok = got == NearStatus::Near;
    n.near++;
  }
  else if (d > eps * std::sqrt(3.0) * (1 + 1e-9) + slack) {
    ok = got == NearStatus::Clear;
    n.clear++;
  }
  else {
    ok = got == NearStatus::Near || got == NearStatus::Clear;
    n.between++;
  }
  if (!ok) {
    if (n.bad++ < 5) {
      fprintf(stderr, "  any_within(%.17g, %.17g, %.17g; eps %.17g) = %s, distance %.17g\n", pd[0], pd[1], pd[2], eps,
              near_status_name(got), d);
    }
  }
}

template <geom::CoordType C> geom::Point<C> point_of(const D3 &p)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    /* to the nearest lattice point, in the units to_double gives */
    const double u = test::unit<C>();
    return test::pt<C>({std::llround(p[0] / u), std::llround(p[1] / u), std::llround(p[2] / u)});
  }
  else {
    return geom::Point<C>(C(p[0]), C(p[1]), C(p[2]));
  }
}

template <geom::CoordType C> void test_city()
{
  test::gen::Model<C> m(ident::derive(ident::tag::TestOnly, std::string_view("near")));
  test::gen::random_city(m, 11, 6);
  Complex<C> k;
  BuildReport br;
  RegionReport rr;
  UT_CHECK(m.b.build(k, br, m.policy) && build_regions(k, rr));
  FaceBvh<C> bvh;
  bvh.build(k);
  UT_CHECK(bvh.bad_faces() == 0);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  const double u = test::unit<C>();
  SplitMix64 r(5);
  auto uni = [&](double a, double b) { return a + (b - a) * double(r.below(1u << 30)) / double(1u << 30); };
  std::vector<std::array<D3, 3>> all;
  for (const auto &face : o.tris) {
    for (const auto &t : face) {
      all.push_back({dbl<C>(t[0]), dbl<C>(t[1]), dbl<C>(t[2])});
    }
  }
  UT_CHECK(all.size() > 100);
  Counts n;
  for (int i = 0; i < 1500 && !all.empty(); i++) {
    const double eps = u * std::pow(10.0, uni(-6, 1));
    const auto &t = all[size_t(r.below(uint32_t(all.size())))];
    double a = uni(0, 1), b = uni(0, 1);
    if (a + b > 1) {
      a = 1 - a, b = 1 - b;
    }
    const D3 on = axpy(axpy(t[0], a, sub(t[1], t[0])), b, sub(t[2], t[0]));
    const D3 dir = {uni(-1, 1), uni(-1, 1), uni(-1, 1)};
    const double len = std::sqrt(dot(dir, dir));
    const double f[] = {0, 0.5, 0.99, 1.01, 1.5, 1.8, 3, 10};
    const D3 p = axpy(on, eps * f[r.below(8)] / std::max(len, 1e-9), dir);
    check<C>(o, fq, point_of<C>(p), eps, n);
  }
  /* at random in the box */
  for (int i = 0; i < 500; i++) {
    D3 p;
    for (int j = 0; j < 3; j++) {
      p[size_t(j)] = uni(double(o.lo[size_t(j)]) * u - 5 * u, double(o.hi[size_t(j)]) * u + 5 * u);
    }
    check<C>(o, fq, point_of<C>(p), u * std::pow(10.0, uni(-3, 2)), n);
  }
  /* grid points by vertices, with eps about a grid step */
  for (int i = 0; i < 500; i++) {
    I3 g;
    for (int j = 0; j < 3; j++) {
      g[size_t(j)] = o.lo[size_t(j)] + int64_t(r.below(uint32_t(o.hi[size_t(j)] - o.lo[size_t(j)] + 1)));
    }
    const double f[] = {0.5, 0.999, 1, 1.001, 1.732, 2};
    check<C>(o, fq, test::pt<C>(g), u * f[r.below(6)], n);
  }
  UT_CHECK(n.bad == 0);
  UT_CHECK(n.near > 300 && n.clear > 300 && n.between > 50);
  if (n.bad || n.near <= 300 || n.clear <= 300 || n.between <= 50) {
    fprintf(stderr, "  near %d, clear %d, between %d, bad %d\n", n.near, n.clear, n.between, n.bad);
  }
}

/* tetrahedra at random orientations, one per cell of a grid: faces at every
 * slant, so that the normal and the edge-by-axis axes decide */
template <geom::CoordType C> void test_tetrahedra()
{
  test::GridBuilder<C> g;
  SplitMix64 r(29);
  int made = 0;
  for (int cx = 0; cx < 4; cx++) {
    for (int cy = 0; cy < 4; cy++) {
      for (int cz = 0; cz < 3; cz++) {
        I3 v[4];
        for (;;) {
          for (auto &q : v) {
            q = {cx * 1000 + int64_t(r.below(800)), cy * 1000 + int64_t(r.below(800)), cz * 1000 + int64_t(r.below(800))};
          }
          const auto d = [&](int i, int c) { return double(v[i][size_t(c)] - v[0][size_t(c)]); };
          const double vol = d(1, 0) * (d(2, 1) * d(3, 2) - d(2, 2) * d(3, 1)) -
                             d(1, 1) * (d(2, 0) * d(3, 2) - d(2, 2) * d(3, 0)) +
                             d(1, 2) * (d(2, 0) * d(3, 1) - d(2, 1) * d(3, 0));
          if (std::abs(vol) > 1e7) {
            break;
          }
        }
        g.face({{v[0], v[1], v[2]}});
        g.face({{v[0], v[3], v[1]}});
        g.face({{v[1], v[3], v[2]}});
        g.face({{v[2], v[3], v[0]}});
        made++;
      }
    }
  }
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  FaceBvh<C> bvh;
  bvh.build(k);
  UT_CHECK(bvh.bad_faces() == 0);
  const Oracle<C> o(k);
  const FaceQuery<C> fq(k, bvh);
  const double u = test::unit<C>();
  auto uni = [&](double a, double b) { return a + (b - a) * double(r.below(1u << 30)) / double(1u << 30); };
  std::vector<std::array<D3, 3>> all;
  for (const auto &face : o.tris) {
    for (const auto &t : face) {
      all.push_back({dbl<C>(t[0]), dbl<C>(t[1]), dbl<C>(t[2])});
    }
  }
  UT_CHECK(all.size() == size_t(4 * made));
  Counts n;
  for (int i = 0; i < 3000; i++) {
    const double eps = u * std::pow(10.0, uni(0, 2.5));
    const auto &t = all[size_t(r.below(uint32_t(all.size())))];
    double a = uni(0, 1), b = uni(0, 1);
    if (a + b > 1) {
      a = 1 - a, b = 1 - b;
    }
    const D3 on = axpy(axpy(t[0], a, sub(t[1], t[0])), b, sub(t[2], t[0]));
    /* off the face along its normal mostly: there a box test alone says Near */
    const D3 e1 = sub(t[1], t[0]), e2 = sub(t[2], t[0]);
    D3 nrm = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
    if (r.below(4) == 0) {
      nrm = {uni(-1, 1), uni(-1, 1), uni(-1, 1)};
    }
    const double len = std::sqrt(dot(nrm, nrm));
    const double f[] = {0.5, 0.99, 1.01, 1.8, 2, 3, 5};
    const D3 p = axpy(on, eps * f[r.below(7)] * (r.below(2) ? 1 : -1) / std::max(len, 1e-300), nrm);
    check<C>(o, fq, point_of<C>(p), eps, n);
  }
  UT_CHECK(n.bad == 0);
  UT_CHECK(n.near > 300 && n.clear > 600);
  if (n.bad || n.near <= 300 || n.clear <= 600) {
    fprintf(stderr, "  tetrahedra: near %d, clear %d, between %d, bad %d\n", n.near, n.clear, n.between, n.bad);
  }
}

/* a face without T(f) (a star whose loop crosses itself) */
template <geom::CoordType C> void test_incomplete()
{
  test::GridBuilder<C> g;
  g.face({{{59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}, {0, 100, 0}}});
  g.box({200, 0, 0}, {300, 100, 100});
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  RegionReport rr;
  (void)build_regions(k, rr);
  FaceBvh<C> bvh;
  bvh.build(k);
  UT_CHECK(bvh.bad_faces() == 1);
  const FaceQuery<C> fq(k, bvh);
  const double u = test::unit<C>();
  UT_CHECK(fq.any_within(test::pt<C>({0, 0, 0}), u) == NearStatus::Incomplete);
  UT_CHECK(fq.any_within(test::pt<C>({0, 0, 50}), u) == NearStatus::Clear);
  /* the box's face is nearer than the star's box: Near wins */
  UT_CHECK(fq.any_within(test::pt<C>({200, 50, 50}), 200 * u) == NearStatus::Near);
  UT_CHECK(fq.any_within(test::pt<C>({250, 50, 50}), u) == NearStatus::Clear);
  UT_CHECK(fq.any_within(test::pt<C>({250, 50, 50}), 60 * u) == NearStatus::Near);
}

template <geom::CoordType C> void test_status()
{
  test::Fixture<C> fx;
  UT_CHECK(fx.box({0, 0, 0}, {4, 4, 4}));
  Complex<C> &k = fx.k;
  FaceBvh<C> bvh;
  bvh.build(k);
  const double u = test::unit<C>();
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 2}), u) == NearStatus::Clear);
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 2}), 2 * u) == NearStatus::Near);
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 2}), -1) == NearStatus::OutOfRange);
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 2}), NAN) == NearStatus::OutOfRange);
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 2}), INFINITY) == NearStatus::OutOfRange);
  /* eps 0: only a point on a face */
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 4}), 0) == NearStatus::Near);
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 3}), 0) == NearStatus::Clear);
  Editor<C> ed(k, &fx.j);
  ed.options().validate = ValidateMode::None;
  EXPECT_EDIT(ed, ed.make_vertex(test::pt<C>({9, 9, 9}), test::pid(9100)), EditCode::Ok);
  UT_CHECK(FaceQuery<C>(k, bvh).any_within(test::pt<C>({2, 2, 2}), u) == NearStatus::Stale);
  /* no faces */
  Complex<C> empty;
  RegionReport rr;
  UT_CHECK(build_regions(empty, rr));
  FaceBvh<C> none;
  none.build(empty);
  UT_CHECK(FaceQuery<C>(empty, none).any_within(test::pt<C>({1, 2, 3}), 100 * u) == NearStatus::Clear);
}

} // namespace

int main()
{
  topo::register_column_types();
  test_city<double>();
  test_city<float>();
  test_city<geom::Lattice>();
  test_tetrahedra<double>();
  test_tetrahedra<float>();
  test_tetrahedra<geom::Lattice>();
  test_incomplete<double>();
  test_incomplete<geom::Lattice>();
  test_status<double>();
  test_status<float>();
  test_status<geom::Lattice>();
  return ut_test_end();
}
