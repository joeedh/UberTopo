/* FaceTess (plan 2026-11-24-bvh W3): the contract of T(f) (tess_check.h) on
 * random faces, planar in any direction and projected, with holes; the same
 * triangles for every loop head and loop order, and as classify_face made;
 * faces that don't triangulate; slivers that are degenerate along the
 * dominant axis; vertices in a projected face. Faces with curved edges are in
 * test_face_skeleton. */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <set>
#include <span>
#include <vector>

#include "support/splitmix64.h"
#include "support/tess_check.h"
#include "support/topo_fixtures.h"
#include "ubertopo/topo/face_geom.h"
#include "ubertopo/topo/validate.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::I3;

namespace {

using Loops = std::vector<std::vector<I3>>;

/* a star-shaped loop about (cx, cy), counter-clockwise, in integers */
std::vector<std::array<int64_t, 2>> star(SplitMix64 &r, int n, int64_t cx, int64_t cy, int64_t lo, int64_t hi)
{
  std::vector<std::array<int64_t, 2>> out;
  for (int i = 0; i < n; i++) {
    const double a = 2 * std::numbers::pi * (i + 0.4 * double(r.below(1000)) / 1000) / n;
    const double rad = double(r.range(lo, hi));
    out.push_back({cx + std::lround(rad * std::cos(a)), cy + std::lround(rad * std::sin(a))});
  }
  return out;
}

/* a random face: an outer loop and up to two holes, in the plane through a
 * random origin along random integer vectors; with heights, along a random
 * axis and no longer planar */
Loops random_face(SplitMix64 &r, bool projected)
{
  std::vector<std::vector<std::array<int64_t, 2>>> uv;
  uv.push_back(star(r, int(r.range(5, 16)), 0, 0, 40, 90));
  const int holes = int(r.below(3));
  for (int h = 0; h < holes; h++) {
    auto l = star(r, int(r.range(3, 7)), h ? 10 : -10, 0, 4, 7);
    std::reverse(l.begin(), l.end());
    uv.push_back(l);
  }
  I3 o, a, b;
  const int axis = int(r.below(3));
  for (;;) {
    for (int i = 0; i < 3; i++) {
      o[i] = r.range(-500, 500);
      a[i] = projected ? int64_t(i == (axis + 1) % 3) : r.range(-3, 3);
      b[i] = projected ? int64_t(i == (axis + 2) % 3) : r.range(-3, 3);
    }
    if (a[0] * b[1] != a[1] * b[0] || a[1] * b[2] != a[2] * b[1] || a[2] * b[0] != a[0] * b[2]) {
      break;
    }
  }
  const bool flip = r.below(2) != 0;
  Loops out;
  for (auto &l : uv) {
    if (flip) {
      std::reverse(l.begin(), l.end());
    }
    out.emplace_back();
    for (const auto &p : l) {
      I3 x;
      for (int i = 0; i < 3; i++) {
        x[i] = o[i] + p[0] * a[i] + p[1] * b[i] + (projected && i == axis ? r.range(0, 12) : 0);
      }
      out.back().push_back(x);
    }
  }
  return out;
}

template <geom::CoordType C> bool build_face(const Loops &loops, Complex<C> &k, bool projectable)
{
  test::GridBuilder<C> g;
  g.face(loops);
  BuildPolicy opt;
  opt.allow_projectable_faces = projectable;
  BuildReport rep;
  return g.b.build(k, rep, opt) && k.faces.live_count() == 1;
}

/* the triangles as point triples, each from its smallest point */
template <geom::CoordType C> using Triples = std::set<std::array<std::array<double, 3>, 3>>;
template <geom::CoordType C> Triples<C> triples(const FaceTess<C> &t)
{
  Triples<C> out;
  for (const geom::Triangle &x : t.triangles()) {
    std::array<std::array<double, 3>, 3> p;
    for (int i = 0; i < 3; i++) {
      const auto d = geom::to_double3<C>(t.corner(x, i));
      p[i] = {d[0], d[1], d[2]};
    }
    std::rotate(p.begin(), std::min_element(p.begin(), p.end()), p.end());
    out.insert(p);
  }
  return out;
}

template <geom::CoordType C> void test_random()
{
  SplitMix64 r(71);
  int bad = 0, heads = 0, classified = 0, built = 0, projected = 0;
  for (int t = 0; t < 400; t++) {
    const bool proj = t % 2 != 0;
    Loops loops = random_face(r, proj);
    Complex<C> k;
    if (!build_face<C>(loops, k, proj)) {
      bad++;
      continue;
    }
    built++;
    Skeleton<C> sk(k);
    bad += test::check_tess<C>(k, FaceRef(0), sk);
    FaceTess<C> tess;
    tess.build(k, FaceRef(0), sk);
    const auto want = triples<C>(tess);
    /* the builder's triangles */
    if (k.face_proj_axis(FaceRef(0)) >= 0) {
      projected++;
      int8_t axis;
      litestl::util::Vector<geom::Triangle> tris;
      const auto v = tess.points().view();
      classified += classify_face<C>(v, true, axis, tris) != FaceGeom::Ok || axis != tess.axis() ||
                    !std::equal(tris.begin(), tris.end(), tess.triangles().begin(), tess.triangles().end());
    }
    /* other loop heads, another loop order, and a second face in the same
     * FaceTess */
    for (int n = 0; n < 3; n++) {
      for (auto &l : loops) {
        std::rotate(l.begin(), l.begin() + long(r.below(l.size())), l.end());
      }
      if (loops.size() > 1) {
        std::swap(loops[0], loops[1 + r.below(loops.size() - 1)]);
      }
      Complex<C> k2;
      if (!build_face<C>(loops, k2, proj)) {
        bad++;
        continue;
      }
      Skeleton<C> sk2(k2);
      heads += tess.build(k2, FaceRef(0), sk2) != topo::TessStatus::Ok || triples<C>(tess) != want;
    }
  }
  UT_CHECK(bad == 0);
  UT_CHECK(heads == 0);
  UT_CHECK(classified == 0);
  UT_CHECK(built == 400 && projected > 150);
}

/* planar faces the builder accepts although their loops cross or touch */
template <geom::CoordType C> void test_not_simple()
{
  const auto check = [](const Loops &loops) {
    Complex<C> k;
    if (!build_face<C>(loops, k, false)) {
      return false;
    }
    Skeleton<C> sk(k);
    FaceTess<C> tess;
    return tess.build(k, FaceRef(0), sk) != topo::TessStatus::Ok && tess.triangles().empty() &&
           size_t(tess.points().pts.size()) == k.verts.live_count() && tess.axis() >= 0;
  };
  /* a pentagram: five strict turns of one sign */
  UT_CHECK(check({{{0, 100, 0}, {59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}}}));
  /* a hole crossing the outer loop */
  UT_CHECK(check({{{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}}, {{50, 50, 0}, {50, 60, 0}, {120, 55, 0}}}));
  /* a hole touching the outer loop with a corner */
  UT_CHECK(check({{{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}}, {{50, 50, 0}, {50, 60, 0}, {100, 55, 0}}}));
  /* a hole outside */
  UT_CHECK(
      check({{{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}}, {{150, 50, 0}, {150, 60, 0}, {160, 55, 0}}}));
  /* a hole in a hole: no loops meet and both are in the outer loop, so only
   * the triangulation finds it */
  const Loops nested = {{{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}},
                        {{20, 20, 0}, {20, 80, 0}, {80, 80, 0}, {80, 20, 0}},
                        {{40, 40, 0}, {40, 60, 0}, {60, 60, 0}, {60, 40, 0}}};
  UT_CHECK(check(nested));
  {
    Complex<C> k;
    UT_CHECK(build_face<C>(nested, k, false));
    ValidationReport rep;
    validate_global(k, rep);
    UT_CHECK(rep.total == 1 && rep.issues[0].code == ValidateCode::LoopIntersection);
  }
  /* a failing face leaves nothing behind from the one before */
  Complex<C> good, bad;
  UT_CHECK(build_face<C>({{{0, 0, 0}, {9, 0, 0}, {9, 9, 0}, {0, 9, 0}}}, good, false));
  UT_CHECK(build_face<C>({{{0, 100, 0}, {59, -81, 0}, {-95, 31, 0}, {95, 31, 0}, {-59, -81, 0}}}, bad, false));
  Skeleton<C> sg(good), sb(bad);
  FaceTess<C> tess;
  UT_CHECK(tess.build(good, FaceRef(0), sg) == topo::TessStatus::Ok && tess.triangles().size() == 2);
  UT_CHECK(tess.build(bad, FaceRef(0), sb) != topo::TessStatus::Ok && tess.triangles().empty());
}

/* gather() leaves no triangles of the face before */
void test_gather()
{
  SplitMix64 r(19);
  Complex<double> k;
  UT_CHECK(build_face<double>(random_face(r, false), k, false));
  Skeleton<double> sk(k);
  FaceTess<double> tess;
  UT_CHECK(tess.build(k, FaceRef(0), sk) == topo::TessStatus::Ok && !tess.triangles().empty() && tess.axis() >= 0);
  const size_t n = tess.points().pts.size();
  UT_CHECK(tess.gather(k, FaceRef(0), sk) && tess.triangles().empty() && tess.axis() < 0);
  UT_CHECK(tess.points().pts.size() == n);
}

/* face_interior_points: strictly inside a triangle of T(f), for every loop
 * head; three tries per triangle */
template <geom::CoordType C> void test_interior_points()
{
  SplitMix64 r(13);
  int bad = 0, calls = 0;
  for (int t = 0; t < 100; t++) {
    Loops loops = random_face(r, t % 2 != 0);
    for (auto &l : loops) {
      std::rotate(l.begin(), l.begin() + long(r.below(l.size())), l.end());
    }
    Complex<C> k;
    if (!build_face<C>(loops, k, t % 2 != 0)) {
      bad++;
      continue;
    }
    Skeleton<C> sk(k);
    FaceTess<C> tess;
    bad += tess.build(k, FaceRef(0), sk) != topo::TessStatus::Ok;
    int n = 0;
    const bool stopped = face_interior_points<C>(tess, [&](const geom::Point<C> &p) {
      n++;
      bool in = false;
      for (const geom::Triangle &x : tess.triangles()) {
        geom::Point<C> c[3];
        for (int i = 0; i < 3; i++) {
          c[i] = tess.corner(x, i);
          bad += !geom::detail::scale_pow2<C>(c[i], 2);
        }
        bool strict = geom::vol3_ext<C>(c[0], c[1], c[2], p) == 0;
        const int o = geom::orient2d_proj_ext<C>(c[0], c[1], c[2], tess.axis());
        for (int i = 0; i < 3; i++) {
          strict = strict && geom::orient2d_proj_ext<C>(c[i], c[(i + 1) % 3], p, tess.axis()) == o;
        }
        in = in || strict;
      }
      bad += !in;
      return false;
    });
    bad += stopped || n != 3 * int(tess.triangles().size()); /* the grid's points are all exact */
    calls += n;
    n = 0;
    bad += !face_interior_points<C>(tess, [&](const geom::Point<C> &) { return ++n == 2; }) || n != 2;
  }
  UT_CHECK(bad == 0 && calls > 1000);
}

/* the container check of a vertex in a projected face reads T(f): a point of
 * one of its triangles is in the face, and one unit above isn't */
template <geom::CoordType C> void test_container()
{
  const std::vector<I3> quad = {{0, 0, 0}, {100, 0, 8}, {120, 100, 0}, {0, 100, 24}};
  Complex<C> plain;
  UT_CHECK(build_face<C>({quad}, plain, true) && plain.face_proj_axis(FaceRef(0)) == 2);
  Skeleton<C> sk(plain);
  FaceTess<C> tess;
  UT_CHECK(tess.build(plain, FaceRef(0), sk) == topo::TessStatus::Ok && tess.triangles().size() == 2);
  for (const geom::Triangle &t : tess.triangles()) {
    /* (a + b + 2c) / 4 in grid units: every coordinate is divisible by 4 */
    I3 p{0, 0, 0};
    for (int j = 0; j < 3; j++) {
      const auto d = geom::to_double3<C>(tess.corner(t, j));
      const double u = geom::CoordTraits<C>::to_double(test::pt<C>({1, 0, 0})[0]);
      for (int i = 0; i < 3; i++) {
        p[i] += std::llround(d[i] / u) * (j == 2 ? 2 : 1) / 4;
      }
    }
    for (const int64_t above : {0, 1}) {
      test::GridBuilder<C> g;
      const uint32_t f = g.face({quad});
      g.b.vertex(test::pid(77), test::pt<C>({p[0], p[1], p[2] + above}), ContainerHint::in_face(f));
      BuildPolicy opt;
      opt.allow_projectable_faces = true;
      BuildReport br;
      Complex<C> k;
      UT_CHECK(g.b.build(k, br, opt));
      ValidationReport rep;
      validate_embedding(k, rep);
      UT_CHECK(rep.ok() == (above == 0));
      UT_CHECK(above == 0 || (rep.total == 1 && rep.issues[0].code == ValidateCode::ContainerGeometry));
    }
    /* in the triangle's plane, but beside it: a + 2 (b - a) + 2 (c - a) */
    I3 q;
    for (int i = 0; i < 3; i++) {
      const auto at = [&](int j) {
        return std::llround(geom::to_double3<C>(tess.corner(t, j))[i] /
                            geom::CoordTraits<C>::to_double(test::pt<C>({1, 0, 0})[0]));
      };
      q[size_t(i)] = -3 * at(0) + 2 * at(1) + 2 * at(2);
    }
    const geom::Point<C> a = tess.corner(t, 0), b = tess.corner(t, 1), c = tess.corner(t, 2);
    UT_CHECK(geom::vol3<C>(a, b, c, test::pt<C>(q)) == 0);
    UT_CHECK(!point_on_face<C>(plain, FaceRef(0), test::pt<C>(q), sk) && point_on_face<C>(plain, FaceRef(0), a, sk));
  }
}

/* the base triple skips equal points and points on a line */
template <geom::CoordType C> void test_base_triple()
{
  using P = geom::Point<C>;
  const auto check = [](const std::vector<I3> &at, const std::vector<size_t> &want, bool planar) {
    std::vector<P> pts;
    for (const I3 &p : at) {
      pts.push_back(test::pt<C>(p));
    }
    const uint32_t off[2] = {0, uint32_t(pts.size())};
    const geom::PolyView<C> v{std::span<const P>(pts), std::span<const uint32_t>(off)};
    P t[3];
    bool degenerate = false;
    UT_CHECK(face_points_planar<C>(v, &degenerate) == planar && degenerate == want.empty());
    UT_CHECK(face_points_planar<C>(v) == planar);
    if (face_base_triple<C>(v, t) != !want.empty()) {
      UT_CHECK(false);
      return;
    }
    for (size_t i = 0; i < want.size(); i++) {
      UT_CHECK(geom::lex_compare<C>(t[i], pts[want[i]]) == 0);
    }
  };
  check({{0, 0, 0}, {0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {2, 2, 0}, {3, 0, 0}}, {0, 2, 4}, true);
  check({{0, 0, 0}, {0, 0, 0}, {1, 0, 0}, {2, 0, 0}, {2, 2, 0}, {3, 0, 1}}, {0, 2, 4}, false);
  check({{0, 0, 0}, {2, 2, 2}, {1, 1, 1}, {0, 0, 0}}, {}, false);
  check({{4, 4, 4}, {4, 4, 4}}, {}, false);
  check({}, {}, false);
}

/* triangles so thin that rounding decides which axis is dominant, and one
 * projection is exactly degenerate */
void test_slivers()
{
  using P = geom::Point<double>;
  SplitMix64 r(5);
  int no_axis = 0, flat = 0, bad = 0; /* no dominant axis; degenerate along it */
  for (int t = 0; t < 3000000 && (no_axis < 20 || flat < 20); t++) {
    P p[3];
    const auto unit = [&] { return double(r.below(uint64_t(1) << 52)) * std::ldexp(1.0, -52); };
    for (int i = 0; i < 3; i++) {
      p[0][i] = 100 + unit();
      p[1][i] = 100 + unit();
    }
    const double s = unit();
    for (int i = 0; i < 3; i++) {
      p[2][i] = p[0][i] + s * (p[1][i] - p[0][i]) + double(r.range(-1, 1)) * std::ldexp(1.0, -45);
    }
    if (t % 2) {
      /* exactly collinear along z, where rounding of the sum over the corners
       * exceeds the true normal, which is about 2^-50 */
      for (auto &q : p) {
        q[0] = q[1] = 100 + unit();
        q[2] = std::ldexp(unit(), -50);
      }
    }
    const uint32_t off[2] = {0, 3};
    const geom::PolyView<double> v{std::span<const P>(p, 3), std::span<const uint32_t>(off, 2)};
    const int dom = geom::project_axis_canonical<double>(v), other = geom::project_axis<double>(v);
    if (other < 0 || geom::face_front_sign<double>(v, other) == 0 ||
        (dom >= 0 && geom::face_front_sign<double>(v, dom) != 0) || (dom < 0 && no_axis >= 20))
    {
      continue;
    }
    (dom < 0 ? no_axis : flat)++;
    Builder<double> b;
    uint32_t keys[3];
    for (int i = 0; i < 3; i++) {
      keys[i] = b.vertex(test::pid(uint64_t(i) + 1), p[i]);
    }
    const uint32_t sizes[1] = {3};
    b.face(test::pid(9), std::span<const uint32_t>(keys, 3), std::span<const uint32_t>(sizes, 1));
    Complex<double> k;
    BuildReport rep;
    if (!b.build(k, rep)) {
      bad++;
      continue;
    }
    Skeleton<double> sk(k);
    bad += test::check_tess<double>(k, FaceRef(0), sk);
  }
  UT_CHECK(bad == 0 && no_axis >= 20 && flat >= 20);
}

template <geom::CoordType C> void all()
{
  test_random<C>();
  test_not_simple<C>();
  test_container<C>();
  test_base_triple<C>();
  test_interior_points<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  all<double>();
  all<float>();
  all<geom::Lattice>();
  test_slivers();
  test_gather();
  return ut_test_end();
}
