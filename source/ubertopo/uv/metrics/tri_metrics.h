#pragma once

/* Per-triangle quality metrics (plan 2026-12-02-uv-generation §5.1, W3).
 *
 * A triangle is judged on its isometric 2-D frame (TriFrame, from the chart
 * mesh's judge set, P3) and its three stored float2 UVs (P2), in double.
 * Corner i of the frame is the triangle's UV vertex i, and the triangle is
 * wound with its chart's front, so a map that keeps orientation has
 * A_uv > 0.
 *
 * The Jacobian J maps the frame to UV:
 *   J = [u1 - u0, u2 - u0] [p1 - p0, p2 - p0]^-1,
 * with p0 = (0, 0), p1 = (x1, 0), p2 = (x2, y2). For J = [[a, b], [c, d]]:
 *   E = (a + d)/2, F = (a - d)/2, G = (c + b)/2, H = (c - b)/2,
 *   Q = |(E, H)|, R = |(F, G)| (scaled against overflow, no std::hypot),
 *   sigma1 = Q + R,
 *   sigma2 = det J / sigma1, det J = 2 A_uv / (x1 y2) = A_uv / A_3d.
 * sigma2 is not Q - R, which cancels when sigma2 << sigma1. 2 A_uv takes its
 * sign from the exact orient2d on the stored floats and its magnitude from an
 * exact expansion of the six float products, rounded once, so it is accurate
 * however thin the UV triangle. sigma2 < 0 is a flip of the triangle on its
 * own; measure() judges flips against the chart's orientation instead
 * (metrics.h), so a chart mirrored as a whole has none.
 *
 * Metric values (Metric) come from sigma1 and sigma2, scaled to the chart's
 * normalization, and from the corner angles; the angle and log forms use
 * detmath only (P1). */

#include <array>
#include <cstdint>

#include "litestl/math/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/layout.h"

namespace ubertopo::uv {

/** The per-triangle metrics, in the order of TriMetrics::value. */
enum class Metric : uint8_t {
  Angle,        /* log2(sigma1 / |sigma2|) >= 0: conformal distortion */
  Mips,         /* sigma1/|sigma2| + |sigma2|/sigma1 >= 2 (Hormann and Greiner) */
  AngleError,   /* max over the corners of |theta_uv - theta_3d|, radians */
  Area,         /* log2(sigma1 |sigma2|), signed: < 0 shrinks; aggregated as its magnitude */
  LogSigma,     /* max(|log2 sigma1|, |log2 |sigma2||): what Exact(tol) of §8.2 bounds */
  StretchL2,    /* Sander, on the texture-to-surface map: sqrt((sigma1^-2 + sigma2^-2) / 2) */
  StretchLinf,  /* Sander: 1 / |sigma2| */
  Arap,         /* (sigma1 - 1)^2 + (sigma2 - 1)^2, with signed sigma2: a flip costs */
  SymDirichlet, /* sigma1^2 + sigma2^2 + sigma1^-2 + sigma2^-2 >= 4 */
};
inline constexpr int kMetricCount = 9;
const char *metric_name(Metric m);

/** Metrics that divide by sigma2, or take its log: not computable on a
 * triangle that is zero in UV. */
inline constexpr uint16_t kMetricsNeedSigma2 = (1u << int(Metric::Angle)) | (1u << int(Metric::Mips)) |
                                               (1u << int(Metric::Area)) | (1u << int(Metric::LogSigma)) |
                                               (1u << int(Metric::StretchL2)) |
                                               (1u << int(Metric::StretchLinf)) |
                                               (1u << int(Metric::SymDirichlet));
/** Metrics that don't change when the UVs are scaled. */
inline constexpr uint16_t kMetricsScaleFree = (1u << int(Metric::Angle)) | (1u << int(Metric::Mips)) |
                                              (1u << int(Metric::AngleError));
inline constexpr uint16_t kAllMetrics = (1u << kMetricCount) - 1;

/** Per-triangle flags (§5.1 validity). */
namespace tri_flag {
enum : uint16_t {
  Unset = 1 << 0,        /* a corner's UV is unset: no metrics */
  Fault = 1 << 1,        /* a corner's UV is a fault (non-finite, not unset): no metrics */
  Degenerate3d = 1 << 2, /* the 3-D frame has zero area: J is undefined, no metrics */
  NonFinite = 1 << 3,    /* a value overflowed (sigma or a metric): that value is missing */
  Flipped = 1 << 4,      /* A_uv < 0, exactly; in measure(), against the chart's orientation (metrics.h) */
  ZeroUv = 1 << 5,       /* A_uv = 0, exactly: metrics that need sigma2 are missing */
  NearZeroUv = 1 << 6,   /* 0 < |A_uv| <= near_zero_rel * the chart's mean |A_uv| */
  NoNorm = 1 << 7,       /* normalized metrics asked for, but the chart's sum |A_uv| (or A_3d) is 0 */
  BadCorner = 1 << 8,    /* a UV edge at a corner has zero length: AngleError is missing */
};
}

/** Twice the signed area of UV triangle (a, b, c). The sign is
 * pred::orient2d's on the floats, exact; the magnitude is the exact sum of
 * the six float products (each exact in double), rounded once at the end.
 * Finite for finite input. */
double uv_area2(const litestl::math::float2 &a, const litestl::math::float2 &b, const litestl::math::float2 &c);

/** sqrt(x^2 + y^2), scaled by a power of two so that it neither overflows
 * nor underflows (exact scaling; no std::hypot, P1). */
double norm2(double x, double y);

/** log2(p / q) for p, q > 0, through detmath::log; the quotient's overflow
 * or underflow is avoided by taking the logs apart. */
double log2_ratio(double p, double q);

/** Singular values of J = [[a, b], [c, d]] with determinant @p det:
 * sigma1 = Q + R and sigma2 = det / sigma1 (0 if sigma1 is 0). */
struct SingularValues {
  double sigma1 = 0.0, sigma2 = 0.0;
};
SingularValues singular_values(double a, double b, double c, double d, double det);

/** One triangle, measured in its own terms (raw: as solved, world units). */
struct TriMeasure {
  double area3d = 0.0;  /* world units^2 */
  double area_uv = 0.0; /* signed, UV units^2; 0 if a corner isn't set */
  double sigma1 = 0.0;  /* raw; 0 when J can't be computed */
  double sigma2 = 0.0;  /* raw and signed */
  std::array<double, 3> corner_err = {0.0, 0.0, 0.0}; /* |theta_uv - theta_3d| at corners 0, 1, 2 */
  uint16_t flags = 0;   /* tri_flag, except NearZeroUv and NoNorm, which need the chart */
};

/** Measures one triangle: frame @p f in a chart scaled by 2^@p scale_log2
 * (ChartInfo::scale_log2: frame = world * 2^scale_log2), UVs @p uv at the
 * frame's corners 0, 1, 2. Never returns a NaN or an infinity: what can't be
 * computed is 0 and flagged. */
TriMeasure measure_triangle(const TriFrame &f, int32_t scale_log2, const std::array<litestl::math::float2, 3> &uv);

/** The metric values of singular values @p s1 >= 0 and signed @p s2, already
 * scaled to the wanted normalization, and the triangle's worst corner error
 * @p angle_err. Writes value[m] for every metric it can compute and returns
 * the mask of those (bit m); a value that isn't finite is left out. */
uint16_t metric_values(double s1, double s2, double angle_err, bool angle_err_ok,
                       std::array<double, kMetricCount> &value);

} // namespace ubertopo::uv
