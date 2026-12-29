/* geom/segment_tri.h (plan 2026-11-24-bvh W2): perturbed crossings
 *  - against big integers with an explicit, tiny epsilon;
 *  - against the unperturbed ray_segment_winding where that isn't degenerate;
 *  - crossing sums over random voxel complexes, whose labels are known, for
 *    segments on the grid: through edges, vertices and planes;
 *  - exit_point.
 * LITESTL_TEST_SCALE_DIV divides the number of cases (sanitizer builds). */

#include "ubertopo/geom/coord.h"
#include "ubertopo/geom/predicates.h"
#include "ubertopo/geom/segment_tri.h"

#include "support/bigint_oracle.h"
#include "support/splitmix64.h"
#include "ut_test.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <span>
#include <vector>

using namespace ubertopo;
using namespace ubertopo::geom;
using litestl::test::BigInt;
using litestl::test::SplitMix64;

using I3 = std::array<int64_t, 3>;
using B3 = std::array<BigInt, 3>;

template <CoordType C> static Point<C> mk(const I3 &v)
{
  Point<C> p;
  for (int i = 0; i < 3; i++) {
    p[i] = CoordTraits<C>::from_int(v[i]);
  }
  return p;
}

/* ---------------------------------------------------------------------- */
/* the oracle: coordinates times 2^300, epsilon = 2^-100. Every determinant of
 * integers below 2^31 is below 2^96, so terms of different order in epsilon
 * can't outweigh each other. */

static B3 scaled(const I3 &v, bool perturb = false)
{
  B3 r;
  for (int i = 0; i < 3; i++) {
    r[i] = BigInt::from_i64(v[i]).shl(300);
    if (perturb) {
      r[i] += BigInt::from_u64(1).shl(300 - 100 * (i + 1));
    }
  }
  return r;
}

static int det_sign(const B3 &o, const B3 &a, const B3 &b, const B3 &c)
{
  std::vector<std::vector<BigInt>> m(3, std::vector<BigInt>(3));
  for (int i = 0; i < 3; i++) {
    m[0][i] = a[i] - o[i];
    m[1][i] = b[i] - o[i];
    m[2][i] = c[i] - o[i];
  }
  return BigInt::det(m).sign();
}

static int cross_sign(const I3 &a, const I3 &b, const I3 &c, int k)
{
  const int u = (k + 1) % 3, v = (k + 2) % 3;
  const auto d = [](int64_t x, int64_t y) { return BigInt::from_i64(x) - BigInt::from_i64(y); };
  return (d(b[u], a[u]) * d(c[v], a[v]) - d(b[v], a[v]) * d(c[u], a[u])).sign();
}

static bool degenerate(const I3 &a, const I3 &b, const I3 &c)
{
  return !cross_sign(a, b, c, 0) && !cross_sign(a, b, c, 1) && !cross_sign(a, b, c, 2);
}

static bool in_plane_triangle(const I3 &p, const I3 &a, const I3 &b, const I3 &c)
{
  bool neg = false, pos = false;
  for (int k = 0; k < 3; k++) {
    const int o = cross_sign(a, b, c, k);
    for (const int s : {cross_sign(a, b, p, k) * o, cross_sign(b, c, p, k) * o, cross_sign(c, a, p, k) * o}) {
      neg = neg || s < 0;
      pos = pos || s > 0;
    }
  }
  return !neg && pos;
}

static SegTri oracle(const I3 &p, const I3 &q, const I3 &a, const I3 &b, const I3 &c, bool &generic)
{
  SegTri r;
  const B3 P = scaled(p), Q = scaled(q, true), A = scaled(a), Bb = scaled(b), Cc = scaled(c);
  const int sp = det_sign(A, Bb, Cc, P);
  if (sp == 0) {
    r.kind = in_plane_triangle(p, a, b, c) ? SegTriKind::Boundary : SegTriKind::Miss;
    return r;
  }
  const int sq = det_sign(A, Bb, Cc, Q);
  const int e1 = det_sign(P, Q, A, Bb), e2 = det_sign(P, Q, Bb, Cc), e3 = det_sign(P, Q, Cc, A);
  generic = generic && sq && e1 && e2 && e3;
  if (sp != sq && e1 == e2 && e2 == e3) {
    r.kind = SegTriKind::Cross;
    r.sign = int8_t(sq);
    r.at_end = det_sign(A, Bb, Cc, scaled(q)) == 0;
  }
  return r;
}

template <CoordType C> void test_oracle(int iterations)
{
  SplitMix64 r(31);
  const bool lattice = std::is_same_v<C, Lattice>;
  int bad = 0, cross = 0, boundary = 0, at_end = 0, degenerate_contacts = 0, unperturbed = 0, bad_unperturbed = 0;
  bool generic = true;
  for (int t = 0; t < iterations; t++) {
    /* a small grid, moved away and scaled up, so that it is as degenerate as
     * a small one but uses all the bits of the type */
    const int64_t mul = int64_t(1) << r.below(lattice ? 24 : 16);
    const int64_t off = lattice ? r.range(-(int64_t(1) << 28), int64_t(1) << 28) : r.range(-(1 << 18), 1 << 18);
    I3 x[5];
    for (auto &v : x) {
      for (auto &w : v) {
        w = off + mul * r.range(0, 4);
      }
    }
    I3 &p = x[0], &q = x[1], &a = x[2], &b = x[3], &c = x[4];
    switch (r.below(8)) {
      case 0: /* q far along the line */
        for (int i = 0; i < 3; i++) {
          const int64_t lim = int64_t(1) << (lattice ? 29 : 22);
          int64_t k = r.range(1, 16);
          while (std::abs(p[i] + k * (q[i] - p[i])) > lim && k > 1) {
            k--;
          }
          q[i] = p[i] + k * (q[i] - p[i]);
        }
        break;
      case 1: /* q at a vertex */
        q = r.below(2) ? a : c;
        break;
      case 2: /* q in the triangle's plane */
        for (int i = 0; i < 3; i++) {
          q[i] = a[i] + (b[i] - a[i]) + (c[i] - a[i]);
        }
        break;
      case 3: /* p = q */
        q = p;
        break;
      case 4: /* parallel to an axis */
        for (int i = 0, k = int(r.below(3)); i < 3; i++) {
          q[i] = i == k ? q[i] : p[i];
        }
        break;
      default:
        break;
    }
    if (degenerate(a, b, c)) {
      continue;
    }
    const Point<C> P = mk<C>(p), Q = mk<C>(q), A = mk<C>(a), Bb = mk<C>(b), Cc = mk<C>(c);
    const SegTri got = segment_tri<C>(P, Q, A, Bb, Cc), want = oracle(p, q, a, b, c, generic);
    bad += got.kind != want.kind || got.sign != want.sign || got.at_end != want.at_end;
    cross += want.kind == SegTriKind::Cross;
    boundary += want.kind == SegTriKind::Boundary;
    at_end += want.at_end;
    /* where the unperturbed test isn't degenerate it is the same */
    const Point<C> tri[3] = {A, Bb, Cc};
    int w = 0;
    const RayStatus st = ray_segment_winding<C>(P, Q, std::span<const Point<C>>(tri, 3), w);
    if (st == RayStatus::Degenerate) {
      degenerate_contacts++;
    }
    else {
      unperturbed++;
      bad_unperturbed += (st == RayStatus::Boundary) != (got.kind == SegTriKind::Boundary) ||
                         (st == RayStatus::Ok && w != (got.kind == SegTriKind::Cross ? got.sign : 0));
    }
    /* the winding order of the corners doesn't matter, the orientation does */
    const SegTri rot = segment_tri<C>(P, Q, Bb, Cc, A), rev = segment_tri<C>(P, Q, A, Cc, Bb);
    bad += rot.kind != got.kind || rot.sign != got.sign || rot.at_end != got.at_end;
    bad += rev.kind != got.kind || rev.sign != -got.sign || rev.at_end != got.at_end;
  }
  UT_CHECK(generic);
  UT_CHECK(bad == 0 && bad_unperturbed == 0);
  UT_CHECK(cross > iterations / 40 && boundary > iterations / 100 && at_end > iterations / 400 &&
           degenerate_contacts > iterations / 100 && unperturbed > iterations / 4);
}

/* ---------------------------------------------------------------------- */
/* Voxel labels */

/* the crossing sums of segments over the faces between voxels of different
 * labels (and some between equal ones, which are sheets) end at the label of
 * the perturbed q. Coordinates of points are in units of 1 / scale voxels. */
template <CoordType C> void test_voxels(int scale, int64_t offset, int models)
{
  constexpr int N = 4;
  SplitMix64 r(uint64_t(scale) * 7 + 5);
  int bad = 0, boundary = 0, checked = 0;
  struct Tri {
    Point<C> a, b, c;
    int front, back;
  };
  for (int m = 0; m < models; m++) {
    int lab[N][N][N];
    for (auto &plane : lab) {
      for (auto &row : plane) {
        for (int &v : row) {
          v = int(r.below(4));
        }
      }
    }
    const auto label = [&](int64_t x, int64_t y, int64_t z) {
      return x < 0 || y < 0 || z < 0 || x >= N || y >= N || z >= N ? 0 : lab[x][y][z];
    };
    std::vector<Tri> tris;
    for (int axis = 0; axis < 3; axis++) {
      for (int i = 0; i <= N; i++) {
        for (int j = 0; j < N; j++) {
          for (int l = 0; l < N; l++) {
            int hi[3], lo[3];
            hi[axis] = lo[axis] = i;
            hi[(axis + 1) % 3] = lo[(axis + 1) % 3] = j;
            hi[(axis + 2) % 3] = lo[(axis + 2) % 3] = l;
            lo[axis]--;
            const int front = label(hi[0], hi[1], hi[2]), back = label(lo[0], lo[1], lo[2]);
            if (front == back && r.below(4)) {
              continue;
            }
            const auto v = [&](int du, int dv) {
              I3 w = {hi[0], hi[1], hi[2]};
              w[(axis + 1) % 3] += du;
              w[(axis + 2) % 3] += dv;
              return mk<C>({offset + scale * w[0], offset + scale * w[1], offset + scale * w[2]});
            };
            /* counter-clockwise seen from +axis, either diagonal, either way round */
            const Point<C> c[4] = {v(0, 0), v(1, 0), v(1, 1), v(0, 1)};
            const int d = int(r.below(2));
            const bool flip = r.below(2) != 0;
            for (int h = 0; h < 2; h++) {
              Tri t{c[d], c[(d + 1 + h) % 4], c[(d + 2 + h) % 4], front, back};
              if (flip) {
                std::swap(t.b, t.c);
                std::swap(t.front, t.back);
              }
              tris.push_back(t);
            }
          }
        }
      }
    }
    const auto voxel = [&](const I3 &p) {
      const auto fl = [&](int64_t a) { return a >= 0 ? a / scale : -((-a + scale - 1) / scale); };
      return label(fl(p[0]), fl(p[1]), fl(p[2])); /* of p + (e, e^2, e^3) */
    };
    for (int s = 0; s < 500; s++) {
      I3 p, q;
      for (int i = 0; i < 3; i++) {
        p[i] = r.range(-scale, (N + 1) * scale);
        q[i] = r.range(-scale, (N + 1) * scale);
      }
      if (r.below(8) == 0) {
        q[0] = p[0];
      }
      if (r.below(8) == 0) {
        q[1] = p[1];
      }
      if (r.below(40) == 0) {
        q = p;
      }
      const Point<C> P = mk<C>({offset + p[0], offset + p[1], offset + p[2]});
      const Point<C> Q = mk<C>({offset + q[0], offset + q[1], offset + q[2]});
      std::map<int, int> sum; /* label at q minus label at p */
      bool on = false;
      for (const Tri &t : tris) {
        const SegTri x = segment_tri<C>(P, Q, t.a, t.b, t.c);
        on = on || x.kind == SegTriKind::Boundary;
        if (x.kind == SegTriKind::Cross) {
          sum[x.sign > 0 ? t.front : t.back]++;
          sum[x.sign > 0 ? t.back : t.front]--;
        }
      }
      if (on) {
        boundary++;
        continue;
      }
      checked++;
      sum[voxel(p)]++;
      sum[voxel(q)]--;
      for (const auto &[l, n] : sum) {
        if (n) {
          bad++;
          break;
        }
      }
    }
  }
  UT_CHECK(bad == 0);
  UT_CHECK(checked > models * 100 && boundary > models * 20);
}

/* exit_point leaves the box on its nearest side, not far outside it */
template <CoordType C> void test_exit()
{
  SplitMix64 r(8);
  int bad = 0;
  for (int t = 0; t < 4000; t++) {
    const bool lattice = std::is_same_v<C, Lattice>;
    const int64_t off = lattice ? r.range(-(int64_t(1) << 27), int64_t(1) << 27) : r.range(-(1 << 22), 1 << 22);
    I3 lo, hi, p;
    for (int i = 0; i < 3; i++) {
      lo[i] = off + r.range(0, 9);
      hi[i] = lo[i] + (r.below(5) ? r.range(0, int64_t(1) << r.below(lattice ? 27 : 20)) : 0);
      p[i] = r.below(4) ? r.range(lo[i], hi[i]) : (r.below(2) ? lo[i] : hi[i]);
    }
    Point<C> q;
    if (!exit_point<C>(mk<C>(p), mk<C>(lo), mk<C>(hi), q)) {
      bad++;
      continue;
    }
    int64_t nearest = INT64_MAX, span = 0;
    bool outside = false;
    double out = 0, side = 0;
    for (int i = 0; i < 3; i++) {
      nearest = std::min({nearest, hi[i] - p[i], p[i] - lo[i]});
      span = std::max(span, hi[i] - lo[i]);
      const double v = CoordTraits<C>::to_double(q[i]);
      const bool beyond = v > double(hi[i]) || v < double(lo[i]);
      const double d = std::abs(v - double(p[i]));
      outside = outside || beyond;
      out = std::max(out, d);
      side += d;
    }
    /* as far as the nearest side and a little; the skew is much smaller */
    const double ulp = lattice ? 1 : std::abs(double(off) + double(span)) * 1e-6 + 1;
    bad += !outside || out > double(nearest) + double(span) / 15 + 2 * ulp || side - out > out / 100 + 2 * ulp;
  }
  UT_CHECK(bad == 0);
  /* a box without extent, at a coordinate with a coarse step */
  Point<double> o{1e17, -1e17, 0}, e;
  UT_CHECK(exit_point<double>(o, o, o, e) && (e[0] > 1e17 || e[0] < 1e17 || e[1] != -1e17 || e[2] != 0));
}

int main()
{
  test_exit<double>();
  test_exit<float>();
  test_exit<Lattice>();
  const char *div = getenv("LITESTL_TEST_SCALE_DIV");
  const int d = std::max(1, div ? atoi(div) : 1);
  test_oracle<double>(8000 / d);
  test_oracle<float>(8000 / d);
  test_oracle<Lattice>(8000 / d);
  for (const int scale : {1, 2, 4}) {
    const int models = std::max(4, 24 / d);
    test_voxels<Lattice>(scale, 0, models);
    test_voxels<Lattice>(scale, (int64_t(1) << 30) - 8 * scale, models);
    test_voxels<double>(scale, 0, models);
    test_voxels<double>(scale, (int64_t(1) << 45) - 8 * scale, models);
    test_voxels<float>(scale, 1 << 20, models);
  }
  return ut_test_end();
}
