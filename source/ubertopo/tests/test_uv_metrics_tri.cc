/* Per-triangle metrics (plan 2026-12-02-uv-generation §5.1, W3), on single
 * triangles:
 *  - affine maps with known singular values (identity, uniform and
 *    anisotropic scale, shear, rotation, reflection), raw and at a chart
 *    scale, and the metric formulas on them;
 *  - sigma2 doesn't cancel when sigma2 << sigma1, against a careful closed
 *    form, while the naive Q - R does; needle 3-D frames;
 *  - uv_area2: the exact sign, and the exact value where it is
 *    representable, on near-collinear floats;
 *  - unset and faulty UVs, degenerate 3-D frames, UVs zero in area and
 *    overflow are flagged, never NaN. */

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>

#include "litestl/math/predicates.h"
#include "support/splitmix64.h"
#include "ubertopo/uv/metrics/tri_metrics.h"
#include "ut_test.h"

using namespace ubertopo;
using litestl::math::float2;
using litestl::test::SplitMix64;
using uv::Metric;
using uv::TriFrame;
using uv::TriMeasure;

namespace {

namespace tf = uv::tri_flag;

constexpr float kInf = std::numeric_limits<float>::infinity();

/* the frame used by the affine tests: p0 = (0, 0), p1 = (1, 0),
 * p2 = (0.25, 0.75); every coordinate is a float, so A p is exact in float
 * for A with dyadic entries */
const TriFrame kFrame{1.0, 0.25, 0.75};

std::array<float2, 3> map(const TriFrame &f, double a, double b, double c, double d, double tx = 0, double ty = 0)
{
  auto ap = [&](double x, double y) { return float2(float(a * x + b * y + tx), float(c * x + d * y + ty)); };
  return {ap(0, 0), ap(f.x1, 0), ap(f.x2, f.y2)};
}

struct Want {
  double s1, s2;
};

bool close(double a, double b, double tol = 1e-14)
{
  return std::fabs(a - b) <= tol * (std::fabs(a) + std::fabs(b) + 1e-300);
}

std::array<double, uv::kMetricCount> values(const TriMeasure &m, uint16_t &mask)
{
  std::array<double, uv::kMetricCount> v{};
  const double e = (std::max)((std::max)(m.corner_err[0], m.corner_err[1]), m.corner_err[2]);
  mask = uv::metric_values(m.sigma1, m.sigma2, e, !(m.flags & tf::BadCorner), v);
  return v;
}

void test_affine()
{
  const double phi = (1.0 + std::sqrt(5.0)) / 2.0;
  struct Case {
    const char *name;
    double a, b, c, d;
    Want w;
  };
  const Case cases[] = {
      {"identity", 1, 0, 0, 1, {1, 1}},       {"scale 2", 2, 0, 0, 2, {2, 2}},
      {"aniso", 2, 0, 0, 0.5, {2, 0.5}},      {"shear", 1, 1, 0, 1, {phi, 1 / phi}},
      {"rotate 90", 0, -1, 1, 0, {1, 1}},     {"reflect", 1, 0, 0, -1, {1, -1}},
      {"aniso rot", 0, -0.5, 2, 0, {2, 0.5}}, {"scale 1/8", 0.125, 0, 0, 0.125, {0.125, 0.125}},
  };
  for (const Case &k : cases) {
    for (const int32_t sl : {0, 3, -5}) {
      const TriMeasure m = uv::measure_triangle(kFrame, sl, map(kFrame, k.a, k.b, k.c, k.d, 0.5, -3.0));
      /* frame = world * 2^sl: sigma_world = sigma_frame * 2^sl, area3d = frame area * 2^-2sl */
      const double s = std::ldexp(1.0, sl);
      const bool ok = close(m.sigma1, k.w.s1 * s) && close(m.sigma2, k.w.s2 * s) &&
                      m.area3d == std::ldexp(0.375, -2 * sl);
      UT_CHECK(ok);
      if (!ok) {
        fprintf(stderr, "%s sl %d: sigma %.17g %.17g area3d %.17g\n", k.name, sl, m.sigma1, m.sigma2, m.area3d);
      }
      UT_CHECK(((m.flags & tf::Flipped) != 0) == (k.w.s2 < 0));
      UT_CHECK((m.flags & ~tf::Flipped) == 0);
      UT_CHECK(close(m.area_uv, 0.375 * k.w.s1 * k.w.s2));
    }
  }
  /* the metric formulas on diag(2, 0.5) */
  {
    const TriMeasure m = uv::measure_triangle(kFrame, 0, map(kFrame, 2, 0, 0, 0.5));
    uint16_t mask = 0;
    const auto v = values(m, mask);
    UT_CHECK(mask == uv::kAllMetrics);
    UT_CHECK(close(v[size_t(Metric::Angle)], 2.0));
    UT_CHECK(close(v[size_t(Metric::Mips)], 4.25));
    UT_CHECK(std::fabs(v[size_t(Metric::Area)]) < 1e-15);
    UT_CHECK(close(v[size_t(Metric::LogSigma)], 1.0));
    UT_CHECK(close(v[size_t(Metric::StretchL2)], std::sqrt(2.125)));
    UT_CHECK(close(v[size_t(Metric::StretchLinf)], 2.0));
    UT_CHECK(close(v[size_t(Metric::Arap)], 1.25));
    UT_CHECK(close(v[size_t(Metric::SymDirichlet)], 8.5));
    /* angle error: the frame's angles against the mapped triangle's */
    auto ang = [](double ax, double ay, double bx, double by) {
      return std::atan2(std::fabs(ax * by - ay * bx), ax * bx + ay * by);
    };
    const double t3[3] = {ang(1, 0, 0.25, 0.75), ang(-1, 0, -0.75, 0.75), ang(-0.25, -0.75, 0.75, -0.75)};
    const double tu[3] = {ang(2, 0, 0.5, 0.375), ang(-2, 0, -1.5, 0.375), ang(-0.5, -0.375, 1.5, -0.375)};
    for (int i = 0; i < 3; i++) {
      UT_CHECK(close(m.corner_err[size_t(i)], std::fabs(tu[i] - t3[i]), 1e-13));
    }
  }
  /* the minimum of every metric on an isometry, and on a similarity for the
   * scale-free ones */
  {
    const TriMeasure m = uv::measure_triangle(kFrame, 0, map(kFrame, 0, -1, 1, 0, 7, 9));
    uint16_t mask = 0;
    const auto v = values(m, mask);
    UT_CHECK(mask == uv::kAllMetrics);
    UT_CHECK(std::fabs(v[size_t(Metric::Angle)]) < 1e-15 && close(v[size_t(Metric::Mips)], 2.0));
    UT_CHECK(v[size_t(Metric::AngleError)] < 1e-15 && std::fabs(v[size_t(Metric::Area)]) < 1e-15);
    UT_CHECK(v[size_t(Metric::LogSigma)] < 1e-15 && close(v[size_t(Metric::StretchL2)], 1.0));
    UT_CHECK(close(v[size_t(Metric::StretchLinf)], 1.0) && v[size_t(Metric::Arap)] < 1e-30);
    UT_CHECK(close(v[size_t(Metric::SymDirichlet)], 4.0));
    const TriMeasure s = uv::measure_triangle(kFrame, 0, map(kFrame, 0, -4, 4, 0));
    const auto w = values(s, mask);
    UT_CHECK(std::fabs(w[size_t(Metric::Angle)]) < 1e-15 && w[size_t(Metric::AngleError)] < 1e-15);
    UT_CHECK(close(w[size_t(Metric::Area)], 4.0) && close(w[size_t(Metric::StretchLinf)], 0.25));
  }
  /* a reflection: flipped, sigma2 = -1; Angle sees no distortion, ARAP does */
  {
    const TriMeasure m = uv::measure_triangle(kFrame, 0, map(kFrame, 1, 0, 0, -1));
    uint16_t mask = 0;
    const auto v = values(m, mask);
    UT_CHECK((m.flags & tf::Flipped) && m.area_uv < 0.0);
    UT_CHECK(std::fabs(v[size_t(Metric::Angle)]) < 1e-15 && close(v[size_t(Metric::Arap)], 4.0));
  }
}

/* J = [[1, k], [0, eps]] (maybe rotated by 90 degrees or reflected): sigma2
 * = eps / sigma1, with sigma1 from the closed form
 * sigma1^2 = (T + sqrt(T^2 - 4 eps^2)) / 2, T = 1 + k^2 + eps^2, which has no
 * cancellation. The naive sigma2 = Q - R, and sqrt((T - sqrt(...)) / 2),
 * lose everything when eps is small. */
void test_no_cancellation()
{
  for (int e = 10; e <= 60; e += 5) {
    const double eps = std::ldexp(1.0, -e);
    for (const double k : {0.0, 3.0, -1.5, 100.0}) {
      const double T = 1.0 + k * k + eps * eps;
      const double s1 = std::sqrt((T + std::sqrt(T * T - 4 * eps * eps)) / 2);
      const double s2 = eps / s1;
      for (int v = 0; v < 3; v++) {
        /* identity, rotation by 90 degrees, reflection in x */
        const double a = v == 1 ? 0 : 1, b = v == 1 ? -eps : k, c = v == 1 ? 1 : 0, d = v == 1 ? k : eps;
        const double sign = v == 2 ? -1.0 : 1.0;
        const auto uvs = map(kFrame, a, b, c * sign, d * sign);
        const TriMeasure m = uv::measure_triangle(kFrame, 0, uvs);
        const bool ok = close(m.sigma1, s1, 1e-15) && close(m.sigma2, sign * s2, 1e-14);
        UT_CHECK(ok);
        if (!ok) {
          fprintf(stderr, "eps 2^-%d k %g v %d: sigma %.17g %.17g want %.17g %.17g\n", e, k, v, m.sigma1, m.sigma2,
                  s1, sign * s2);
        }
        UT_CHECK(((m.flags & tf::Flipped) != 0) == (v == 2));
      }
      /* the formulas that cancel really do fail here (so the test bites) */
      if (e >= 30 && k != 0.0) {
        const double naive = std::sqrt((std::max)(0.0, (T - std::sqrt(T * T - 4 * eps * eps)) / 2));
        UT_CHECK(!close(naive, s2, 1e-6));
      }
    }
  }
  /* needle 3-D frames, mapped isometrically and by a thin UV triangle */
  for (int e = 10; e <= 60; e += 10) {
    const double y2 = std::ldexp(1.0, -e);
    const double x2 = double(0.3f);
    const TriFrame f{1.0, x2, y2};
    const TriMeasure iso = uv::measure_triangle(f, 0, map(f, 1, 0, 0, 1));
    UT_CHECK(close(iso.sigma1, 1.0, 1e-15) && close(iso.sigma2, 1.0, 1e-15) && iso.flags == 0);
    const TriMeasure rot = uv::measure_triangle(f, 0, map(f, 0, -1, 1, 0));
    UT_CHECK(close(rot.sigma1, 1.0, 1e-15) && close(rot.sigma2, 1.0, 1e-15));
    const TriMeasure half = uv::measure_triangle(f, 0, map(f, 1, 0, 0, 0.5));
    UT_CHECK(close(half.sigma1, 1.0, 1e-15) && close(half.sigma2, 0.5, 1e-15));
    /* corner errors of a needle are tiny, not noise */
    UT_CHECK(iso.corner_err[0] < 1e-15 && iso.corner_err[1] < 1e-15 && iso.corner_err[2] < 1e-15);
  }
}

/* uv_area2 against exact integers: floats in [1, 2) are multiples of 2^-23,
 * so differences and their products are exact in int64 */
void test_uv_area2()
{
  SplitMix64 rng(0x5eed0003u);
  auto rnd = [&] { return 1.0f + float(rng.below(1u << 23)) * 0x1p-23f; };
  uint32_t exact = 0, n = 0;
  for (int i = 0; i < 20000; i++) {
    const float2 a(rnd(), rnd()), b(rnd(), rnd());
    /* c near the line a-b: a + t (b - a), rounded, nudged by up to 2 ulps */
    const float t = float(rng.below(1000)) / 1000.0f;
    float2 c(a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]));
    c[0] = std::clamp(c[0] + float(int(rng.below(5)) - 2) * 0x1p-23f, 1.0f, 1.999999f);
    const int64_t ax = int64_t(std::ldexp(double(a[0]), 23)), ay = int64_t(std::ldexp(double(a[1]), 23));
    const int64_t bx = int64_t(std::ldexp(double(b[0]), 23)), by = int64_t(std::ldexp(double(b[1]), 23));
    const int64_t cx = int64_t(std::ldexp(double(c[0]), 23)), cy = int64_t(std::ldexp(double(c[1]), 23));
    const int64_t det = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    const double want = std::ldexp(double(det), -46);
    const double got = uv::uv_area2(a, b, c);
    const int s = litestl::math::pred::orient2d(a, b, c);
    UT_CHECK((got > 0) == (s > 0) && (got < 0) == (s < 0) && (got == 0) == (s == 0));
    UT_CHECK(got == want);
    exact += got == want;
    n++;
  }
  UT_CHECK(exact == n);
  /* far from the origin, where the naive cross product of the
   * differences still works but the sum of products would cancel */
  const float2 a(1000.0f, 1000.0f), b(1000.5f, 1000.0f), c(1000.0f, 1000.0f + 0x1p-13f);
  UT_CHECK(uv::uv_area2(a, b, c) == 0.5 * 0x1p-13);
  UT_CHECK(uv::uv_area2(a, c, b) == -0.5 * 0x1p-13);
  UT_CHECK(uv::uv_area2(a, a, b) == 0.0);
}

void test_flags()
{
  const auto good = map(kFrame, 1, 0, 0, 1);
  auto has_nan = [](const TriMeasure &m) {
    bool bad = !std::isfinite(m.area3d) || !std::isfinite(m.area_uv) || !std::isfinite(m.sigma1) ||
               !std::isfinite(m.sigma2);
    for (const double e : m.corner_err) {
      bad = bad || !std::isfinite(e);
    }
    return bad;
  };
  /* unset and faulty corners */
  for (int i = 0; i < 3; i++) {
    auto u = good;
    u[size_t(i)] = uv::unset_uv();
    TriMeasure m = uv::measure_triangle(kFrame, 0, u);
    UT_CHECK(m.flags == tf::Unset && m.sigma1 == 0.0 && m.area_uv == 0.0 && m.area3d == 0.375 && !has_nan(m));
    u[size_t(i)] = float2(kInf, 0.0f);
    m = uv::measure_triangle(kFrame, 0, u);
    UT_CHECK(m.flags == tf::Fault && !has_nan(m));
    u[size_t(i)] = float2(std::bit_cast<float>(0x7FC00001u), 1.0f);
    m = uv::measure_triangle(kFrame, 0, u);
    UT_CHECK(m.flags == tf::Fault && !has_nan(m));
  }
  /* degenerate 3-D frames: zero first edge, collinear, NaN */
  for (const TriFrame &f : {TriFrame{0, 0, 0}, TriFrame{1, 0.5, 0}, TriFrame{1, 0.5, std::nan("")}}) {
    const TriMeasure m = uv::measure_triangle(f, 0, good);
    UT_CHECK((m.flags & tf::Degenerate3d) && m.sigma1 == 0.0 && m.area3d == 0.0 && !has_nan(m));
    UT_CHECK(m.area_uv == 0.375); /* the UV area is still measured */
  }
  /* zero in UV: collinear, and collapsed to a point */
  {
    const std::array<float2, 3> line = {float2(0, 0), float2(1, 1), float2(2, 2)};
    TriMeasure m = uv::measure_triangle(kFrame, 0, line);
    UT_CHECK((m.flags & tf::ZeroUv) && m.sigma2 == 0.0 && m.sigma1 > 0.0 && !has_nan(m));
    uint16_t mask = 0;
    auto v = values(m, mask);
    UT_CHECK(mask == ((1u << int(Metric::Arap)) | (1u << int(Metric::AngleError))));
    const std::array<float2, 3> point = {float2(3, 3), float2(3, 3), float2(3, 3)};
    m = uv::measure_triangle(kFrame, 0, point);
    UT_CHECK((m.flags & tf::ZeroUv) && (m.flags & tf::BadCorner) && m.sigma1 == 0.0 && !has_nan(m));
    v = values(m, mask);
    UT_CHECK(mask == (1u << int(Metric::Arap)) && v[size_t(Metric::Arap)] == 2.0);
  }
  /* overflow: huge UVs on a tiny frame */
  {
    const TriFrame f{0x1p-900, 0.0, 0x1p100}; /* a = 3e38 / 2^-900 overflows */
    const std::array<float2, 3> u = {float2(0, 0), float2(3e38f, 0), float2(0, 3e38f)};
    const TriMeasure m = uv::measure_triangle(f, 0, u);
    UT_CHECK((m.flags & tf::NonFinite) && m.sigma1 == 0.0 && !has_nan(m));
  }
  /* metric values that overflow are left out */
  {
    std::array<double, uv::kMetricCount> v{};
    const uint16_t mask = uv::metric_values(1e200, 1e-200, 0.0, true, v);
    UT_CHECK(!(mask & (1u << int(Metric::SymDirichlet))) && !(mask & (1u << int(Metric::Arap))));
    UT_CHECK((mask & (1u << int(Metric::Angle))) && std::isfinite(v[size_t(Metric::Angle)]));
    UT_CHECK(close(v[size_t(Metric::Angle)], std::log2(1e200) - std::log2(1e-200), 1e-12));
    UT_CHECK(std::fabs(v[size_t(Metric::Area)]) < 1e-9);
  }
  /* norm2 doesn't overflow or underflow */
  UT_CHECK(close(uv::norm2(1e300, 1e300), std::sqrt(2.0) * 1e300));
  UT_CHECK(close(uv::norm2(3e-300, 4e-300), 5e-300));
  UT_CHECK(uv::norm2(0.0, -0.0) == 0.0 && uv::norm2(-3, 4) == 5.0);
}

} // namespace

int main()
{
  test_affine();
  test_no_cancellation();
  test_uv_area2();
  test_flags();
  return ut_test_end();
}
