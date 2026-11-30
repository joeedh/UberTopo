/* T(f)'s interior points (plan P4c W3, §5.4, §5.5):
 *  - select_face_samples against a brute-force rule on random star-shaped
 *    faces, some with a hole: a kept sample is strictly inside and its cell
 *    touches no segment; an inside sample that was dropped has a cell that
 *    touches one (allowing the selection's relative 2^-20 growth). The
 *    same faces in Lattice, and scaled by 2^3, select the same samples;
 *  - cdt_proj with free points: every point used, the area is the face's,
 *    and the result doesn't depend on the insertion order; a quad with free
 *    points doesn't take the convex shortcut;
 *  - face_surface_gap on the terrain sheet holds at random points of every
 *    triangle;
 *  - set_face_surface on a terrain block: a change to or from a heightfield
 *    sets regions_dirty, the FaceBvh is no longer current, and T(f) loses
 *    or regains its interior points; a FaceBvh build (warm, freeze) reads
 *    every face's interior points without inserting. */

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "support/terrain_sheet.h"
#include "ubertopo/geom/cdt/cdt.h"
#include "ubertopo/topo/face_bvh.h"
#include "ubertopo/topo/face_samples.h"
#include "ubertopo/topo/face_surface_gap.h"
#include "ubertopo/topo/face_tess.h"
#include "ut_test.h"

using namespace ubertopo;
using namespace ubertopo::topo;
using litestl::attr::PoolRef;
using test::TerrainSheet;

namespace {

struct Poly {
  std::vector<std::array<int64_t, 2>> pts; /* integer xy */
  std::vector<uint32_t> off;
};

/* a star-shaped loop about a random centre, counter-clockwise, with an
 * optional clockwise square hole (to_view refuses it if rounding made it
 * non-simple) */
Poly random_poly(std::mt19937_64 &rng)
{
  std::uniform_real_distribution<double> U(0, 1);
  Poly p;
  const double cx = 30 + 40 * U(rng), cy = 30 + 40 * U(rng);
  const int n = 5 + int(U(rng) * 20);
  std::vector<double> ang;
  for (int i = 0; i < n; i++) {
    ang.push_back(U(rng) * 6.283185307179586);
  }
  std::sort(ang.begin(), ang.end());
  p.off.push_back(0);
  for (double a : ang) {
    const double r = 6 + 22 * U(rng);
    p.pts.push_back({int64_t(std::round(cx + r * std::cos(a))), int64_t(std::round(cy + r * std::sin(a)))});
  }
  p.off.push_back(uint32_t(p.pts.size()));
  if (U(rng) < 0.4) {
    const int64_t s = 3, x = int64_t(std::round(cx)), y = int64_t(std::round(cy));
    p.pts.push_back({x - s, y - s});
    p.pts.push_back({x - s, y + s});
    p.pts.push_back({x + s, y + s});
    p.pts.push_back({x + s, y - s});
    p.off.push_back(uint32_t(p.pts.size()));
  }
  return p;
}

template <geom::CoordType C> geom::Point<C> pt(const std::array<int64_t, 2> &q)
{
  if constexpr (std::is_same_v<C, geom::Lattice>) {
    return geom::Point<C>(geom::Lattice(q[0]), geom::Lattice(q[1]), geom::Lattice(0));
  }
  else {
    return geom::Point<C>(C(q[0]), C(q[1]), C(0));
  }
}

/* the loops of p in C; false if a loop isn't simple, loops meet, or a hole
 * is outside */
template <geom::CoordType C> bool to_view(const Poly &p, std::vector<geom::Point<C>> &pts, geom::PolyView<C> &v)
{
  pts.clear();
  for (const auto &q : p.pts) {
    pts.push_back(pt<C>(q));
  }
  v = {std::span<const geom::Point<C>>(pts.data(), pts.size()), std::span<const uint32_t>(p.off.data(), p.off.size())};
  litestl::util::Vector<geom::Triangle> tris;
  return geom::cdt_proj<C>(v, 2, tris) == geom::CdtStatus::Ok;
}

/* the segment ab touches the closed square of half side s about c
 * (Liang-Barsky clipping) */
bool touches(double ax, double ay, double bx, double by, double cx, double cy, double s)
{
  double t0 = 0, t1 = 1;
  const double d[2] = {bx - ax, by - ay}, lo[2] = {cx - s - ax, cy - s - ay}, hi[2] = {cx + s - ax, cy + s - ay};
  for (int i = 0; i < 2; i++) {
    if (d[i] == 0) {
      if (lo[i] > 0 || hi[i] < 0) {
        return false;
      }
      continue;
    }
    double a = lo[i] / d[i], b = hi[i] / d[i];
    if (a > b) {
      std::swap(a, b);
    }
    t0 = std::max(t0, a);
    t1 = std::min(t1, b);
  }
  return t0 <= t1;
}

curves::Heightfield scaled_field(double sc)
{
  litestl::util::Vector<double> z;
  for (int j = 0; j < TerrainSheet::kSamples; j++) {
    for (int i = 0; i < TerrainSheet::kSamples; i++) {
      z.append(sc * TerrainSheet::sample(i, j));
    }
  }
  curves::Heightfield d;
  UT_CHECK(curves::Heightfield::make(0, 0, sc * TerrainSheet::kH, TerrainSheet::kSamples, TerrainSheet::kSamples, z, d) ==
           nullptr);
  return d;
}

void test_selection()
{
  const curves::Heightfield hf = TerrainSheet::heightfield();
  const curves::HeightfieldView hv(&hf);
  const curves::Heightfield h8 = scaled_field(8);
  const curves::HeightfieldView hv8(&h8);
  const double h = TerrainSheet::kH;
  std::mt19937_64 rng(7);
  int faces = 0, holes = 0, kept_total = 0, dropped_near = 0;
  for (int it = 0; it < 300; it++) {
    const Poly p = random_poly(rng);
    std::vector<geom::Point<double>> pd;
    geom::PolyView<double> vd;
    if (!to_view<double>(p, pd, vd)) {
      continue;
    }
    faces++;
    holes += p.off.size() > 2;
    litestl::util::Vector<geom::Point<double>> kept;
    select_face_samples<double>(vd, hv, kept);
    kept_total += int(kept.size());
    std::vector<std::pair<double, double>> ks;
    for (const auto &q : kept) {
      ks.push_back({q[0], q[1]});
      UT_CHECK(q[2] == hv.height(q[0], q[1]));
    }
    for (int j = 0; j < TerrainSheet::kSamples; j++) {
      for (int i = 0; i < TerrainSheet::kSamples; i++) {
        const double x = i * h, y = j * h;
        const bool k = std::find(ks.begin(), ks.end(), std::make_pair(x, y)) != ks.end();
        const bool inside =
            geom::point_in_poly_proj<double>(geom::Point<double>(x, y, 0), vd, 2) == geom::PointClass::Inside;
        bool near_lo = false, near_hi = false;
        for (uint32_t l = 0; l + 1 < p.off.size(); l++) {
          for (uint32_t a = p.off[l]; a < p.off[l + 1]; a++) {
            const uint32_t b = a + 1 < p.off[l + 1] ? a + 1 : p.off[l];
            const auto &A = p.pts[a], &B = p.pts[b];
            const double ax = double(A[0]), ay = double(A[1]), bx = double(B[0]), by = double(B[1]);
            near_lo = near_lo || touches(ax, ay, bx, by, x, y, 0.5 * h * (1 - 1e-12));
            near_hi = near_hi || touches(ax, ay, bx, by, x, y, 0.5 * h * (1 + 1e-5));
          }
        }
        if (k) {
          UT_CHECK(inside && !near_lo);
        }
        else if (inside) {
          UT_CHECK(near_hi);
          dropped_near++;
        }
      }
    }
    /* the same in Lattice (xy are integers, so they don't round) */
    std::vector<geom::Point<geom::Lattice>> pl;
    geom::PolyView<geom::Lattice> vl;
    UT_CHECK(to_view<geom::Lattice>(p, pl, vl));
    litestl::util::Vector<geom::Point<geom::Lattice>> kl;
    select_face_samples<geom::Lattice>(vl, hv, kl);
    UT_CHECK(kl.size() == kept.size());
    for (int s = 0; s < kl.size() && s < kept.size(); s++) {
      UT_CHECK(double(kl[s][0].raw) == kept[s][0] && double(kl[s][1].raw) == kept[s][1]);
    }
    /* and scaled by 2^3, with the field */
    Poly p8 = p;
    for (auto &q : p8.pts) {
      q = {q[0] * 8, q[1] * 8};
    }
    std::vector<geom::Point<double>> pd8;
    geom::PolyView<double> vd8;
    UT_CHECK(to_view<double>(p8, pd8, vd8));
    litestl::util::Vector<geom::Point<double>> k8;
    select_face_samples<double>(vd8, hv8, k8);
    UT_CHECK(k8.size() == kept.size());
    for (int s = 0; s < k8.size() && s < kept.size(); s++) {
      UT_CHECK(k8[s][0] == 8 * kept[s][0] && k8[s][1] == 8 * kept[s][1]);
    }
  }
  printf("selection: %d faces (%d with a hole), %d kept, %d inside but near the boundary\n", faces, holes, kept_total,
         dropped_near);
  UT_CHECK(faces > 150 && holes > 30 && kept_total > 1000 && dropped_near > 500);
}

double tri_area(const geom::Point<double> &a, const geom::Point<double> &b, const geom::Point<double> &c)
{
  return 0.5 * ((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]));
}

void test_cdt_free_points()
{
  std::mt19937_64 rng(11);
  std::uniform_int_distribution<int> U(1, 99);
  for (int it = 0; it < 50; it++) {
    std::vector<geom::Point<double>> pts = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
    const int m = 1 + it % 12;
    while (int(pts.size()) < 4 + m) {
      const geom::Point<double> q(U(rng), U(rng), 0);
      bool dup = false;
      for (const auto &r : pts) {
        dup = dup || (r[0] == q[0] && r[1] == q[1]);
      }
      if (!dup) {
        pts.push_back(q);
      }
    }
    const uint32_t off[2] = {0, 4};
    const geom::PolyView<double> v{std::span<const geom::Point<double>>(pts.data(), pts.size()),
                                   std::span<const uint32_t>(off, 2)};
    litestl::util::Vector<geom::Triangle> a, b;
    UT_CHECK(geom::triangulate_poly<double>(v, 2, a) == geom::CdtStatus::Ok);
    /* Euler: 2 + 2 m triangles for a convex square with m free points inside */
    UT_CHECK(a.size() == size_t(2 + 2 * m));
    std::vector<uint8_t> used(pts.size(), 0);
    double area = 0;
    for (const auto &t : a) {
      UT_CHECK(tri_area(pts[t[0]], pts[t[1]], pts[t[2]]) > 0);
      area += tri_area(pts[t[0]], pts[t[1]], pts[t[2]]);
      used[t[0]] = used[t[1]] = used[t[2]] = 1;
    }
    UT_CHECK(area == 10000);
    for (uint8_t u : used) {
      UT_CHECK(u);
    }
    std::vector<uint32_t> order;
    for (uint32_t i = 0; i < pts.size(); i++) {
      order.push_back(i);
    }
    std::shuffle(order.begin(), order.end(), rng);
    UT_CHECK(geom::cdt::detail::cdt_proj_ordered<double>(v, 2, std::span<const uint32_t>(order.data(), order.size()), {},
                                                        b) == geom::CdtStatus::Ok);
    UT_CHECK(a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin()));
  }
}

void test_gap()
{
  TerrainSheet ts;
  UT_CHECK(build_terrain(ts));
  Complex<double> &k = ts.k();
  const curves::Heightfield hf = TerrainSheet::heightfield();
  const curves::HeightfieldView hv(&hf);
  Skeleton<double> sk(k);
  std::mt19937_64 rng(3);
  std::uniform_real_distribution<double> U(0, 1);
  double worst_ratio = 0, worst_bound = 0;
  for (int i = 0; i < TerrainSheet::kBlocks; i++) {
    for (int j = 0; j < TerrainSheet::kBlocks; j++) {
      const FaceRef f = ts.f[i][j];
      const double g = face_surface_gap<double>(k, f, sk);
      UT_CHECK(g > 0 && g < 1);
      worst_bound = std::max(worst_bound, g);
      FaceTess<double> tess;
      UT_CHECK(tess.build(k, f, sk));
      double seen = 0;
      for (const geom::Triangle &t : tess.triangles()) {
        const auto &p = tess.corner(t, 0), &q = tess.corner(t, 1), &r = tess.corner(t, 2);
        for (int s = 0; s < 64; s++) {
          double a = U(rng), b = U(rng);
          if (a + b > 1) {
            a = 1 - a;
            b = 1 - b;
          }
          const double x = p[0] + a * (q[0] - p[0]) + b * (r[0] - p[0]);
          const double y = p[1] + a * (q[1] - p[1]) + b * (r[1] - p[1]);
          const double z = p[2] + a * (q[2] - p[2]) + b * (r[2] - p[2]);
          seen = std::max(seen, std::fabs(z - hv.height(x, y)));
        }
      }
      UT_CHECK(seen <= g);
      worst_ratio = std::max(worst_ratio, seen / g);
    }
  }
  printf("gap: bound up to %.3g m, worst seen / bound %.3g\n", worst_bound, worst_ratio);
  /* a face without a heightfield has no gap */
  Editor<double> ed(k, &ts.fx.j);
  UT_CHECK(ed.begin() == EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_face_surface(ts.f[0][0], PoolRef(), false), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
  Skeleton<double> sk2(k);
  UT_CHECK(face_surface_gap<double>(k, ts.f[0][0], sk2) == -1);
}

uint32_t interior_count(Complex<double> &k, FaceRef f)
{
  Skeleton<double> sk(k);
  FaceTess<double> tess;
  UT_CHECK(tess.build(k, f, sk));
  return uint32_t(tess.points().pts.size()) - tess.points().loop_end();
}

void set_surface(TerrainSheet &ts, FaceRef f, PoolRef r)
{
  Editor<double> ed(ts.k(), &ts.fx.j);
  UT_CHECK(ed.begin() == EditCode::Ok);
  EXPECT_EDIT(ed, ed.set_face_surface(f, r, false), EditCode::Ok);
  EXPECT_EDIT(ed, ed.commit(), EditCode::Ok);
}

void test_editor()
{
  TerrainSheet ts;
  UT_CHECK(build_terrain(ts));
  Complex<double> &k = ts.k();
  RegionReport rr;
  UT_CHECK(build_regions(k, rr));
  FaceBvh<double> bvh;
  bvh.build(k); /* warm() and freeze(): every face's points read without inserting */
  UT_CHECK(bvh.current(k));
  const FaceRef f = ts.f[1][2];
  UT_CHECK(interior_count(k, f) == 16);
  /* to no surface: T(f) loses its interior points */
  set_surface(ts, f, PoolRef());
  UT_CHECK(k.regions_dirty && !bvh.current(k));
  UT_CHECK(interior_count(k, f) == 0);
  UT_CHECK(build_regions(k, rr));
  bvh.build(k);
  /* back to the heightfield */
  set_surface(ts, f, ts.field);
  UT_CHECK(k.regions_dirty && !bvh.current(k));
  UT_CHECK(interior_count(k, f) == 16);
  UT_CHECK(build_regions(k, rr));
  UT_CHECK(validate(k, ValidateLevel::Global).issues.size() == 0);
  /* the same surface again changes nothing */
  set_surface(ts, f, ts.field);
  UT_CHECK(!k.regions_dirty);
}

} // namespace

int main()
{
  test_selection();
  test_cdt_free_points();
  test_gap();
  test_editor();
  return ut_test_end();
}
