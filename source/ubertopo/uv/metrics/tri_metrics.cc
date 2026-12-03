/* Per-triangle quality metrics (plan 2026-12-02-uv-generation §5.1, W3). */

#include "ubertopo/uv/metrics/tri_metrics.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "litestl/math/detmath.h"
#include "litestl/math/predicates.h"

namespace ubertopo::uv {

namespace detmath = litestl::math::detmath;
namespace pred = litestl::math::pred;
using litestl::math::float2;

const char *metric_name(Metric m)
{
  switch (m) {
    case Metric::Angle: return "angle";
    case Metric::Mips: return "mips";
    case Metric::AngleError: return "angle_error";
    case Metric::Area: return "area";
    case Metric::LogSigma: return "log_sigma";
    case Metric::StretchL2: return "stretch_l2";
    case Metric::StretchLinf: return "stretch_linf";
    case Metric::Arap: return "arap";
    case Metric::SymDirichlet: return "sym_dirichlet";
  }
  return "?";
}

namespace {

constexpr double kInvLn2 = 0x1.71547652b82fep0; /* 1 / ln 2, rounded */

double log2d(double x)
{
  return detmath::log(x) * kInvLn2;
}

/* log2(p q) for p, q > 0, without overflow in the product */
double log2_prod(double p, double q)
{
  const double r = p * q;
  if (std::isfinite(r) && r >= DBL_MIN) {
    return log2d(r);
  }
  return log2d(p) + log2d(q);
}

/* Knuth's TwoSum: x + y = a + b exactly */
inline void two_sum(double a, double b, double &x, double &y)
{
  x = a + b;
  const double bv = x - a;
  const double av = x - bv;
  y = (a - av) + (b - bv);
}

/* Shewchuk's GROW-EXPANSION with zero elimination: h = e + b, exactly. h may
 * be e. Returns h's length. */
int grow_expansion(const double *e, int elen, double b, double *h)
{
  double q = b;
  int n = 0;
  for (int i = 0; i < elen; i++) {
    double qn, hh;
    two_sum(q, e[i], qn, hh);
    q = qn;
    if (hh != 0.0) {
      h[n++] = hh;
    }
  }
  if (q != 0.0 || n == 0) {
    h[n++] = q;
  }
  return n;
}

} // namespace

double log2_ratio(double p, double q)
{
  const double r = p / q;
  if (std::isfinite(r) && r >= DBL_MIN) {
    return log2d(r);
  }
  return log2d(p) - log2d(q);
}

double uv_area2(const float2 &a, const float2 &b, const float2 &c)
{
  const int s = pred::orient2d(a, b, c);
  if (s == 0) {
    return 0.0;
  }
  /* float * float is exact in double (24 + 24 bits) */
  const double ax = a[0], ay = a[1], bx = b[0], by = b[1], cx = c[0], cy = c[1];
  const double prod[6] = {ax * by, -(bx * ay), bx * cy, -(cx * by), cx * ay, -(ax * cy)};
  double h[8];
  int n = 0;
  for (const double p : prod) {
    n = grow_expansion(h, n, p, h);
  }
  /* the components don't overlap and grow in magnitude: summing from the
   * smallest gives the value with a few ulps of relative error */
  double est = 0.0;
  for (int i = 0; i < n; i++) {
    est += h[i];
  }
  const double mag = std::fabs(est);
  return s > 0 ? mag : -mag;
}

double norm2(double x, double y)
{
  const double ax = std::fabs(x), ay = std::fabs(y);
  const double m = (std::max)(ax, ay);
  if (!(m > 0.0) || !std::isfinite(m)) {
    return m; /* 0, inf or NaN */
  }
  if (m > 0x1p-500 && m < 0x1p500) {
    return std::sqrt(x * x + y * y);
  }
  int e = 0;
  std::frexp(m, &e);
  const double xs = std::ldexp(x, -e), ys = std::ldexp(y, -e);
  return std::ldexp(std::sqrt(xs * xs + ys * ys), e);
}

SingularValues singular_values(double a, double b, double c, double d, double det)
{
  /* halves first, so a + d can't overflow */
  const double E = 0.5 * a + 0.5 * d, F = 0.5 * a - 0.5 * d;
  const double G = 0.5 * c + 0.5 * b, H = 0.5 * c - 0.5 * b;
  SingularValues s;
  s.sigma1 = norm2(E, H) + norm2(F, G);
  s.sigma2 = s.sigma1 > 0.0 ? det / s.sigma1 : 0.0;
  return s;
}

TriMeasure measure_triangle(const TriFrame &f, int32_t scale_log2, const std::array<float2, 3> &uv)
{
  TriMeasure m;
  const double x1 = f.x1, x2 = f.x2, y2 = f.y2;
  const double xy = x1 * y2; /* twice the frame area */
  const bool deg3 = !(xy > 0.0) || !std::isfinite(xy);
  m.area3d = deg3 ? 0.0 : std::ldexp(0.5 * xy, -2 * scale_log2);
  if (!std::isfinite(m.area3d)) {
    m.area3d = 0.0;
    m.flags |= tri_flag::NonFinite;
  }
  if (deg3) {
    m.flags |= tri_flag::Degenerate3d;
  }
  for (const float2 &u : uv) {
    switch (uv_state(u)) {
      case UvState::Set: break;
      case UvState::Unset: m.flags |= tri_flag::Unset; break;
      case UvState::Fault: m.flags |= tri_flag::Fault; break;
    }
  }
  if (m.flags & (tri_flag::Unset | tri_flag::Fault)) {
    return m;
  }
  const double cross = uv_area2(uv[0], uv[1], uv[2]);
  m.area_uv = 0.5 * cross;
  if (cross < 0.0) {
    m.flags |= tri_flag::Flipped;
  }
  else if (cross == 0.0) {
    m.flags |= tri_flag::ZeroUv;
  }
  if (deg3) {
    return m;
  }

  /* corner angles: atan2(|cross|, dot) in UV, from the frame in 3-D */
  const double p[3][2] = {{uv[0][0], uv[0][1]}, {uv[1][0], uv[1][1]}, {uv[2][0], uv[2][1]}};
  const double e01x = p[1][0] - p[0][0], e01y = p[1][1] - p[0][1];
  const double e02x = p[2][0] - p[0][0], e02y = p[2][1] - p[0][1];
  const double e12x = p[2][0] - p[1][0], e12y = p[2][1] - p[1][1];
  const bool z01 = e01x == 0.0 && e01y == 0.0, z02 = e02x == 0.0 && e02y == 0.0, z12 = e12x == 0.0 && e12y == 0.0;
  if (z01 || z02 || z12) {
    m.flags |= tri_flag::BadCorner;
  }
  else {
    const double ac = std::fabs(cross);
    const double t_uv[3] = {detmath::atan2(ac, e01x * e02x + e01y * e02y),
                            detmath::atan2(ac, -(e01x * e12x + e01y * e12y)),
                            detmath::atan2(ac, e02x * e12x + e02y * e12y)};
    const double t_3d[3] = {detmath::atan2(y2, x2), detmath::atan2(y2, x1 - x2),
                            detmath::atan2(xy, x2 * (x2 - x1) + y2 * y2)};
    for (int i = 0; i < 3; i++) {
      m.corner_err[size_t(i)] = std::fabs(t_uv[i] - t_3d[i]);
    }
  }

  /* J in frame units: a = du1 / x1, b = (du2 x1 - du1 x2) / (x1 y2), ... */
  const double a = e01x / x1, c = e01y / x1;
  const double b = (e02x * x1 - e01x * x2) / xy, d = (e02y * x1 - e01y * x2) / xy;
  const double det = cross / xy;
  const SingularValues sv = singular_values(a, b, c, d, det);
  /* frame = world * 2^scale_log2, so J_world = J_frame * 2^scale_log2 (exact) */
  const double s1 = std::ldexp(sv.sigma1, scale_log2), s2 = std::ldexp(sv.sigma2, scale_log2);
  if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c) || !std::isfinite(d) || !std::isfinite(det) ||
      !std::isfinite(s1) || !std::isfinite(s2))
  {
    m.flags |= tri_flag::NonFinite;
    return m;
  }
  m.sigma1 = s1;
  m.sigma2 = s2;
  return m;
}

uint16_t metric_values(double s1, double s2, double angle_err, bool angle_err_ok,
                       std::array<double, kMetricCount> &value)
{
  uint16_t mask = 0;
  auto put = [&](Metric m, double v) {
    if (std::isfinite(v)) {
      value[size_t(m)] = v;
      mask |= uint16_t(1u << int(m));
    }
  };
  if (angle_err_ok) {
    put(Metric::AngleError, angle_err);
  }
  put(Metric::Arap, (s1 - 1.0) * (s1 - 1.0) + (s2 - 1.0) * (s2 - 1.0));
  const double r = std::fabs(s2);
  if (!(r > 0.0) || !(s1 > 0.0)) {
    return mask;
  }
  /* sigma2 = det / sigma1 can round to just above sigma1 on an isometry */
  const double hi = (std::max)(s1, r), lo = (std::min)(s1, r);
  put(Metric::Angle, log2_ratio(hi, lo));
  put(Metric::Mips, hi / lo + lo / hi);
  put(Metric::Area, log2_prod(s1, r));
  put(Metric::LogSigma, (std::max)(std::fabs(log2d(s1)), std::fabs(log2d(r))));
  const double q = r / s1;
  put(Metric::StretchL2, std::sqrt(0.5 * (1.0 + q * q)) / r);
  put(Metric::StretchLinf, 1.0 / r);
  const double i1 = 1.0 / s1, i2 = 1.0 / r;
  put(Metric::SymDirichlet, s1 * s1 + r * r + i1 * i1 + i2 * i2);
  return mask;
}

} // namespace ubertopo::uv
