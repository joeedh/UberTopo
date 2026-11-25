/* SideWinding and add_face_volume (plan 2026-11-24-bvh W4a)
 *  - windings about prisms over random polygons with holes, sheared by integer
 *    matrices, against an exact oracle on the integers: points in the planes
 *    of concave and holed faces, on faces, edges and vertices, beside and
 *    inside, on the quarter grid (scaled by 4), near the ends of the range;
 *  - sheets, faces without T(f), the empty set, range errors, threads;
 *  - volumes against sums over T(f). */

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

#include "litestl/util/task.h"
#include "support/splitmix64.h"
#include "support/tess_check.h"
#include "support/topo_fixtures.h"
#include "ubertopo/topo/face_volume.h"
#include "ubertopo/topo/side_winding.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::test::SplitMix64;
using test::I3;

namespace {

using UV = std::array<int64_t, 2>;

std::vector<UV> star(SplitMix64 &r, int n, int64_t cx, int64_t cy, int64_t lo, int64_t hi)
{
  std::vector<UV> out;
  for (int i = 0; i < n; i++) {
    const double a = 2 * std::numbers::pi * (i + 0.4 * double(r.below(1000)) / 1000) / n;
    const double rad = double(r.range(lo, hi));
    out.push_back({cx + std::lround(rad * std::cos(a)), cy + std::lround(rad * std::sin(a))});
  }
  return out;
}

/* a prism over a polygon with holes, loops counter-clockwise (holes
 * clockwise), z in [0, h], mapped by x -> M x + o */
struct Prism {
  std::vector<std::vector<UV>> loops;
  int64_t h = 0;
  int64_t m[3][3];
  I3 o{0, 0, 0};

  I3 map(int64_t x, int64_t y, int64_t z, int64_t k = 1) const
  {
    I3 r;
    for (int i = 0; i < 3; i++) {
      r[i] = m[i][0] * x + m[i][1] * y + m[i][2] * z + k * o[i];
    }
    return r;
  }
};

Prism random_prism(SplitMix64 &r, int64_t offset)
{
  Prism p;
  p.loops.push_back(star(r, int(r.range(5, 12)), 0, 0, 20, 30));
  const int holes = int(r.below(3));
  for (int h = 0; h < holes; h++) {
    auto l = star(r, int(r.range(3, 5)), h ? 5 : -5, 0, 3, 4);
    std::reverse(l.begin(), l.end());
    p.loops.push_back(l);
  }
  p.h = r.range(1, 12);
  for (;;) {
    for (auto &row : p.m) {
      for (int64_t &x : row) {
        x = r.range(-1, 2);
      }
    }
    const auto &m = p.m;
    const int64_t det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                        m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                        m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    if (det > 0) {
      break;
    }
  }
  for (int i = 0; i < 3; i++) {
    p.o[i] = offset + r.range(-5, 5);
  }
  return p;
}

/* where the point (x, y, z) / 4 is: 1 inside, 0 outside, -1 on the boundary */
int locate(const Prism &p, int64_t x, int64_t y, int64_t z)
{
  if (z < 0 || z > 4 * p.h) {
    return 0;
  }
  bool inside = false, edge = false;
  for (const auto &l : p.loops) {
    for (size_t i = 0; i < l.size(); i++) {
      const UV a = {4 * l[i][0], 4 * l[i][1]}, b = {4 * l[(i + 1) % l.size()][0], 4 * l[(i + 1) % l.size()][1]};
      const int64_t cr = (b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0]);
      edge = edge || (cr == 0 && std::min(a[0], b[0]) <= x && x <= std::max(a[0], b[0]) && std::min(a[1], b[1]) <= y &&
                      y <= std::max(a[1], b[1]));
      if ((a[1] <= y) != (b[1] <= y) && (b[1] > a[1] ? cr > 0 : cr < 0)) {
        inside = !inside;
      }
    }
  }
  if (edge) {
    return -1;
  }
  return !inside ? 0 : z == 0 || z == 4 * p.h ? -1 : 1;
}

template <geom::CoordType C> bool build_prism(const Prism &p, Complex<C> &k)
{
  test::GridBuilder<C> g;
  std::vector<std::vector<I3>> top, bottom;
  for (const auto &l : p.loops) {
    top.emplace_back();
    bottom.emplace_back();
    for (const UV &q : l) {
      top.back().push_back(p.map(q[0], q[1], p.h));
      bottom.back().push_back(p.map(q[0], q[1], 0));
    }
    std::reverse(bottom.back().begin(), bottom.back().end());
    for (size_t i = 0; i < l.size(); i++) {
      const UV a = l[i], b = l[(i + 1) % l.size()];
      g.face({{p.map(a[0], a[1], 0), p.map(b[0], b[1], 0), p.map(b[0], b[1], p.h), p.map(a[0], a[1], p.h)}});
    }
  }
  g.face(top);
  g.face(bottom);
  BuildReport br;
  return g.b.build(k, br);
}

/* the sides facing the enclosed volume (fronts face out) */
template <geom::CoordType C> void add_backs(const Complex<C> &k, SideWinding<C> &w)
{
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  k.faces.for_each_live([&](uint32_t f) { w.add(k, 2 * f + 1, sk, tess); });
}

template <geom::CoordType C> void test_prisms(int64_t offset)
{
  SplitMix64 r(29);
  int bad = 0, in = 0, out = 0, on = 0, in_plane = 0;
  for (int t = 0; t < 60; t++) {
    const Prism p = random_prism(r, offset);
    Complex<C> k;
    if (!build_prism<C>(p, k)) {
      bad++;
      continue;
    }
    SideWinding<C> w;
    add_backs<C>(k, w);
    w.finish();
    /* the opposite sides: the winding is -1 inside */
    SideWinding<C> v;
    {
      Skeleton<C> sk(k);
      FaceTess<C> tess;
      k.faces.for_each_live([&](uint32_t f) { v.add(k, 2 * f, sk, tess); });
      v.finish();
    }
    for (int n = 0; n < 150; n++) {
      int64_t x = r.range(-132, 132), y = r.range(-132, 132), z = r.range(-4, 4 * p.h + 4);
      const auto &l = p.loops[r.below(p.loops.size())];
      const UV a = l[r.below(l.size())], b = l[r.below(l.size())];
      switch (r.below(6)) {
        case 0: /* in the plane of a cap */
          z = r.below(2) ? 0 : 4 * p.h;
          break;
        case 1: /* over a corner */
          x = 4 * a[0];
          y = 4 * a[1];
          break;
        case 2: /* between two corners: along edges, through notches and holes */
          x = 2 * (a[0] + b[0]);
          y = 2 * (a[1] + b[1]);
          z = r.below(2) ? 4 * p.h : z;
          break;
        case 3: /* near the middle: in holes */
          x = r.range(-40, 40);
          y = r.range(-16, 16);
          break;
        default:
          break;
      }
      const bool whole = x % 4 == 0 && y % 4 == 0 && z % 4 == 0;
      const int want = locate(p, x, y, z);
      in += want > 0;
      out += want == 0;
      on += want < 0;
      in_plane += want == 0 && (z == 0 || z == 4 * p.h);
      const auto check = [&](const geom::Point<C> &q, int scale) {
        const WindingResult a1 = w.winding(q, scale), a2 = v.winding(q, scale);
        const WindingStatus st = want < 0 ? WindingStatus::Boundary : WindingStatus::Ok;
        bad += a1.status != st || a1.winding != (want > 0 ? 1 : 0);
        bad += a2.status != st || a2.winding != (want > 0 ? -1 : 0);
      };
      check(test::pt<C>(p.map(x, y, z, 4)), 2);
      if (whole) {
        check(test::pt<C>(p.map(x / 4, y / 4, z / 4)), 0);
      }
    }
  }
  UT_CHECK(bad == 0);
  UT_CHECK(in > 300 && out > 1000 && on > 300 && in_plane > 100);
}

/* a sheet's two sides cancel, but a point on it is still on the boundary */
template <geom::CoordType C> void test_sheet()
{
  test::GridBuilder<C> g;
  g.box({0, 0, 0}, {40, 40, 40});
  g.face({{{10, 10, 20}, {30, 10, 20}, {30, 30, 20}, {25, 15, 20}}}); /* concave at the last corner */
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  SideWinding<C> w;
  add_backs<C>(k, w);
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  /* the sheet is the face with a free edge */
  uint32_t sheet = NONE;
  for (uint32_t e = 0; e < k.edges.capacity(); e++) {
    const CoedgeRef c = k.edge_coedge(EdgeRef(e));
    if (k.radial_next(c) == c) {
      sheet = k.face_of(c).i;
    }
  }
  UT_CHECK(sheet != NONE);
  w.add(k, 2 * sheet, sk, tess);
  w.finish();
  UT_CHECK(w.triangle_count() == 12 + 4);
  const auto at = [&](const I3 &p) { return w.winding(test::pt<C>(p)); };
  UT_CHECK(at({27, 14, 20}).status == WindingStatus::Boundary && at({25, 15, 20}).status == WindingStatus::Boundary);
  UT_CHECK(at({20, 18, 20}).status == WindingStatus::Ok && at({20, 18, 20}).winding == 1); /* in its notch */
  UT_CHECK(at({27, 14, 21}).winding == 1 && at({27, 14, 19}).winding == 1 && at({50, 14, 20}).winding == 0);
}

/* a tube of walls with pentagrams as caps: the caps have no T(f) and are
 * added as fans; off the surface the winding is the ray test's over fans */
template <geom::CoordType C> void test_not_simple()
{
  /* the second corner is between its neighbours: from the first one, a fan
   * has a degenerate triangle */
  const std::vector<UV> star5 = {{59, -81}, {-18, -25}, {-95, 31}, {95, 31}, {-59, -81}, {0, 100}};
  test::GridBuilder<C> g;
  std::vector<I3> top, bottom;
  std::vector<std::vector<I3>> all;
  for (size_t i = 0; i < 6; i++) {
    const UV a = star5[i], b = star5[(i + 1) % 6];
    top.push_back({a[0], a[1], 40});
    bottom.insert(bottom.begin(), {a[0], a[1], 0});
    all.push_back({{a[0], a[1], 0}, {b[0], b[1], 0}, {b[0], b[1], 40}, {a[0], a[1], 40}});
  }
  all.push_back(top);
  all.push_back(bottom);
  std::vector<geom::Point<C>> fans;
  for (const auto &l : all) {
    g.face({l});
    for (size_t i = 1; i + 1 < l.size(); i++) {
      for (const I3 &p : {l[0], l[i], l[i + 1]}) {
        fans.push_back(test::pt<C>(p));
      }
    }
  }
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  SideWinding<C> w;
  add_backs<C>(k, w);
  w.finish();
  UT_CHECK(w.triangle_count() == 6 * 2 + 3 + 4);
  SideWinding<C> v;
  {
    Skeleton<C> sk(k);
    FaceTess<C> tess;
    k.faces.for_each_live([&](uint32_t f) { v.add(k, 2 * f, sk, tess); });
    v.finish();
  }
  SplitMix64 r(3);
  int bad = 0, seen[3] = {0, 0, 0};
  for (int t = 0; t < 2000; t++) {
    const auto p = test::pt<C>({r.range(-110, 110), r.range(-110, 110), r.range(-5, 45)});
    const geom::RayResult want = geom::ray_winding<C>(p, std::span<const geom::Point<C>>(fans));
    if (want.status != geom::RayStatus::Ok) {
      continue;
    }
    const WindingResult got = w.winding(p);
    bad += got.status != WindingStatus::Ok || got.winding != want.winding;
    bad += v.winding(p).status != WindingStatus::Ok || v.winding(p).winding != -want.winding;
    seen[std::min(2, std::abs(want.winding))]++;
  }
  UT_CHECK(bad == 0 && seen[0] > 300 && seen[1] > 100 && seen[2] > 100);
}

/* a projected face that doesn't triangulate adds nothing */
template <geom::CoordType C> void test_projected_failure()
{
  test::GridBuilder<C> g;
  g.face({{{0, 0, 0}, {40, 0, 0}, {40, 40, 0}, {0, 40, 0}}});
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  auto &flags = k.faces.template get<".f.flags">();
  flags.set(0, with_proj_axis(flags[0], 0)); /* edge on */
  Skeleton<C> sk(k);
  FaceTess<C> tess;
  SideWinding<C> w;
  w.add(k, 1, sk, tess);
  w.finish();
  UT_CHECK(w.triangle_count() == 0);
  SignedVolume<C> vol;
  BBox box;
  UT_CHECK(!add_face_volume<C>(k, FaceRef(0), sk, tess, vol, box));
  UT_CHECK(vol.sign() == 0 && box.hi[0] > box.lo[0] && box.hi[1] > box.lo[1]);
}

void test_range()
{
  SideWinding<geom::Lattice> empty;
  empty.finish();
  UT_CHECK(empty.winding(test::pt<geom::Lattice>({1, 2, 3})).status == WindingStatus::Ok);
  test::GridBuilder<geom::Lattice> g;
  const int64_t big = int64_t(1) << 26;
  g.box({-big, -big, -big}, {big, big, big});
  Complex<geom::Lattice> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  SideWinding<geom::Lattice> w;
  add_backs<geom::Lattice>(k, w);
  w.finish();
  const auto p = test::pt<geom::Lattice>({1, 2, 3});
  UT_CHECK(w.winding(p).winding == 1);
  UT_CHECK(w.winding(p, 2).status == WindingStatus::Ok && w.winding(p, 2).winding == 1);
  UT_CHECK(w.winding(p, 5).status == WindingStatus::OutOfRange); /* 2^31 */
  UT_CHECK(w.winding(test::pt<geom::Lattice>({big, 2, 3})).status == WindingStatus::Boundary);
  UT_CHECK(w.winding(test::pt<geom::Lattice>({4 * big, 2, 3}), 2).status == WindingStatus::Boundary);
  UT_CHECK(w.winding(test::pt<geom::Lattice>({4 * big - 1, 2, 3}), 2).winding == 1);
  UT_CHECK(w.winding(test::pt<geom::Lattice>({int64_t(1) << 31, 2, 3}), 2).status == WindingStatus::OutOfRange);
}

/* more than a block of triangles, in a number that isn't a multiple of 8 */
template <geom::CoordType C> void test_many()
{
  test::GridBuilder<C> g;
  for (int i = 0; i < 85; i++) {
    const int64_t x = 10 * (i % 9), y = 10 * (i / 9);
    g.box({x, y, 0}, {x + 6, y + 6, 6});
  }
  Complex<C> k;
  BuildReport br;
  UT_CHECK(g.b.build(k, br));
  SideWinding<C> w;
  add_backs<C>(k, w);
  w.finish();
  UT_CHECK(w.triangle_count() == 85 * 12);
  SplitMix64 r(51);
  int bad = 0, in = 0, on = 0;
  for (int t = 0; t < 5000; t++) {
    const int64_t x = r.range(-2, 92), y = r.range(-2, 102), z = r.range(-1, 7);
    const bool box = x >= 0 && y >= 0 && y / 10 * 9 + x / 10 < 85 && x < 90 && y < 100 && z >= 0 && z <= 6 &&
                     x % 10 <= 6 && y % 10 <= 6;
    const bool strict = box && x % 10 > 0 && x % 10 < 6 && y % 10 > 0 && y % 10 < 6 && z > 0 && z < 6;
    const WindingResult got = w.winding(test::pt<C>({x, y, z}));
    bad += got.status != (box && !strict ? WindingStatus::Boundary : WindingStatus::Ok) || got.winding != int(strict);
    in += strict;
    on += box && !strict;
  }
  UT_CHECK(bad == 0 && in > 300 && on > 300);
}

/* faces much smaller than a step between floats are still found */
void test_float_boxes()
{
  SplitMix64 r(41);
  int bad = 0;
  for (int t = 0; t < 2000; t++) {
    const auto c = [&] { return 1000 + std::ldexp(double(r.below(uint64_t(1) << 40)), -50); };
    const double x0 = c(), y0 = c(), z0 = c(), s = std::ldexp(1.0, -30);
    Builder<double> b;
    uint32_t v[8];
    for (int i = 0; i < 8; i++) {
      v[i] = b.vertex(test::pid(uint64_t(i) + 1), {x0 + (i & 1 ? s : 0), y0 + (i & 2 ? s : 0), z0 + (i & 4 ? s : 0)});
    }
    const uint32_t q[6][4] = {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}};
    for (int i = 0; i < 6; i++) {
      const uint32_t size = 4;
      b.face(test::pid(uint64_t(i) + 100), std::span<const uint32_t>(q[i], 4), std::span<const uint32_t>(&size, 1));
    }
    Complex<double> k;
    BuildReport br;
    if (!b.build(k, br)) {
      bad++;
      continue;
    }
    SideWinding<double> w;
    add_backs<double>(k, w);
    w.finish();
    const geom::Point<double> in{x0 + s / 2, y0 + s / 2, z0 + s / 2}, on{x0 + s, y0 + s / 4, z0 + s / 2},
        off{x0 + s / 2, y0 + 2 * s, z0};
    bad += w.winding(in).status != WindingStatus::Ok || w.winding(in).winding != 1;
    bad += w.winding(on).status != WindingStatus::Boundary;
    bad += w.winding(off).status != WindingStatus::Ok || w.winding(off).winding != 0;
  }
  UT_CHECK(bad == 0);
}

void test_threads()
{
  SplitMix64 r(7);
  const Prism p = random_prism(r, 0);
  Complex<double> k;
  UT_CHECK(build_prism<double>(p, k));
  SideWinding<double> w;
  add_backs<double>(k, w);
  w.finish();
  const int n = 4000;
  std::vector<I3> at;
  std::vector<int> got(n), want(n);
  for (int i = 0; i < n; i++) {
    const I3 q = {r.range(-132, 132), r.range(-132, 132), r.range(-4, 4 * p.h + 4)};
    at.push_back(p.map(q[0], q[1], q[2], 4));
    want[i] = locate(p, q[0], q[1], q[2]);
  }
  litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, n), 16, [&](int, litestl::util::IndexRange rg) {
    for (int i : rg) {
      const WindingResult x = w.winding(test::pt<double>(at[i]), 2);
      got[i] = x.status == WindingStatus::Boundary ? -1 : x.winding;
    }
  });
  UT_CHECK(got == want);
}

/* volumes are T(f)'s: exactly in Lattice, and the prism's is 6 A h det */
template <geom::CoordType C> void test_volumes()
{
  SplitMix64 r(77);
  int bad = 0;
  for (int t = 0; t < 60; t++) {
    const Prism p = random_prism(r, t % 2 ? 1000 : 0);
    Complex<C> k;
    if (!build_prism<C>(p, k)) {
      bad++;
      continue;
    }
    Skeleton<C> sk(k);
    FaceTess<C> tess;
    SignedVolume<C> sum;
    k.faces.for_each_live([&](uint32_t f) {
      SignedVolume<C> vol;
      BBox box;
      bad += !add_face_volume<C>(k, FaceRef(f), sk, tess, vol, box);
      sum.add(vol, 1);
      for (const auto &x : tess.points().pts) {
        const auto d = geom::to_double3<C>(x);
        BBox b;
        b.add(d);
        bad += !box.contains(b);
      }
    });
    bad += test::check_volumes<C>(k);
    const auto &m = p.m;
    const int64_t det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                        m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                        m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    int64_t area2 = 0;
    for (const auto &l : p.loops) {
      for (size_t i = 0; i < l.size(); i++) {
        const UV a = l[i], b = l[(i + 1) % l.size()];
        area2 += a[0] * b[1] - a[1] * b[0];
      }
    }
    const int64_t want = 3 * area2 * p.h * det;
    bad += sum.sign() != 1;
    if constexpr (std::is_same_v<C, geom::Lattice>) {
      bad += !(sum.exact - litestl::math::Int128::from(want)).is_zero();
    }
    else {
      bad += std::abs(std::ldexp(sum.approx, 24) - double(want)) > 1e-6 * double(want);
    }
  }
  UT_CHECK(bad == 0);
}

template <geom::CoordType C> void all()
{
  test_prisms<C>(0);
  test_sheet<C>();
  test_not_simple<C>();
  test_projected_failure<C>();
  test_many<C>();
  test_volumes<C>();
}

} // namespace

int main()
{
  topo::register_column_types();
  all<double>();
  all<float>();
  all<geom::Lattice>();
  test_prisms<double>(int64_t(1) << 40);
  test_prisms<float>(int64_t(1) << 18);
  test_prisms<geom::Lattice>((int64_t(1) << 26) - 1000);
  test_prisms<geom::Lattice>(1000 - (int64_t(1) << 26));
  test_range();
  test_float_boxes();
  test_threads();
  return ut_test_end();
}
