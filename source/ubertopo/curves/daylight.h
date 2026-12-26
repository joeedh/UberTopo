#pragma once

/* Daylighting (plan P4c §4): where the cut or fill slope from a road's outer
 * border meets the terrain, as a daylight distance d(s) per side.
 *
 * At station s, with r, T, N the reference's point, unit tangent and left
 * normal, (b_h, Z_h) the hinge border and sigma = +-1 the side:
 *  - delta(s) = Z_h - H(r + b_h N): fill where delta > 0 (g = -1/m_f), cut
 *    otherwise (g = +1/m_c);
 *  - f(d) = Z_h + g d - H(r + (b_h + sigma d) N), and d(s) is its first root
 *    in (0, d_max]. Roots are isolated on certified enclosures (a Lipschitz
 *    exclusion test, left half first) and refined by bisection: + - x / and
 *    fixed iteration counts only, so the result is deterministic. A root
 *    where |f'(d)| < min_slope_gap is refused (Tangent), as is none within
 *    d_max (NoRoot) or a ray that leaves the grid first (OffGrid).
 *
 * Switches: delta is sampled every step; a sign change is bisected to s*,
 * where d = 0 and g jumps. The runs between switches (and the domain's
 * ends) must each be at least 2 steps long (ShortRun).
 *
 * The fit, per run: cubic Hermite pieces with d' = -f_s / f_d (the implicit
 * function theorem), on knots that start every 4 steps; a piece is halved
 * while its gap |Z_h + g d - H(xy)|, sampled at four interior points,
 * exceeds fit_fraction tol (tol / 4). Pieces are chained, each starting at the value its
 * predecessor ends at as Fn1D::eval computes it, so d has no provable jump.
 * A run that ends at a switch ends exactly at 0, so g d has no provable
 * jump there: its last piece is a power of two long, and its c1 is moved by
 * a few ulps so that the Horner value at the end is exactly 0 (zero_end).
 * If no such c1 exists, a last piece a few ulps long with slope -E / lambda
 * (lambda a power of two) takes the end value E to 0 exactly instead. That
 * fallback puts a kink a few ulps from the switch, which the face skeleton
 * flattens into a near-zero segment, so the first form is the one used.
 *
 * The output is d and g over the whole domain (d is C0 at switches, where
 * it is 0). gen/road/daylight_build.h forms the carrier from them and
 * certifies the final edges. */

#include <cstdint>

#include "ubertopo/curves/curve.h"
#include "ubertopo/curves/fn1d.h"
#include "ubertopo/curves/heightfield.h"

namespace ubertopo::curves {

struct DaylightParams {
  double cut_run = 2;          /* cut 1:m_c, g = +1/m_c */
  double fill_run = 3;         /* fill 1:m_f, g = -1/m_f */
  double d_max = 40;           /* the largest daylight distance */
  double step = 1;             /* the sampling step (delta, the first knots) */
  double tol = 0x1p-6;         /* the target gap */
  double fit_fraction = 0.25;  /* the fit halves a piece while a sampled gap exceeds this times tol */
  double min_slope_gap = 0.05; /* |f'(d)| below this at a root: Tangent */
  uint32_t max_pieces = 1u << 16;
};

enum class DaylightFail : uint8_t {
  None,
  NoRoot,   /* the slope doesn't reach the terrain within d_max */
  Tangent,  /* the slope meets the terrain at a grazing angle */
  OffGrid,  /* the ray leaves the heightfield's grid before a root */
  ShortRun, /* a run between switches shorter than 2 steps */
  Fit,      /* the fit needs more than max_pieces pieces */
  Domain,   /* the hinge's domain or the reference doesn't cover it */
};

const char *daylight_fail_name(DaylightFail f);

/** Work counters (for the benches and a fixed test case). */
struct DaylightWork {
  uint64_t roots = 0;     /* roots solved */
  uint64_t intervals = 0; /* exclusion tests in root isolation */
  uint64_t pieces = 0;    /* fit pieces in the result */
  uint64_t halvings = 0;  /* fit pieces halved for the sampled gap */
  uint64_t end_pieces = 0; /* the fallback few-ulp end pieces at switches (0 expected) */
};

/** One side's input: everything is borrowed. */
struct DaylightSide {
  const Curve2 *reference = nullptr; /* the road's reference, arc length */
  const Fn1D *hinge_b = nullptr, *hinge_z = nullptr;
  int side = 1; /* sigma: +1 left, -1 right */
  const HeightfieldView *ground = nullptr;
};

struct DaylightFit {
  Fn1D d;                         /* the daylight distance over the hinge's domain */
  Fn1D g;                         /* the cross slope: constant per run */
  util::Vector<double> switches;  /* sorted */
  util::Vector<double> knots;     /* the fit's breaks (d's, before the end pieces) */
  DaylightWork work;
  DaylightFail fail = DaylightFail::None;
  double fail_s = 0; /* the station of the failure */
};

/** Finds the switches, solves and fits d (see the header comment). On a
 * failure, fit.fail and fit.fail_s say why and where, and the result is
 * not nullptr. */
const char *fit_daylight(const DaylightSide &in, const DaylightParams &p, DaylightFit &out);

/** Refits on @p knots (sorted, within the domain; the switches and g of
 * @p fit are kept, and missing switches and ends are added), then halves
 * as fit_daylight does: the certification's refinement. */
const char *refit_daylight(const DaylightSide &in, const DaylightParams &p, const util::Vector<double> &knots,
                           DaylightFit &fit);

/** The station's root (white box): d and d'(s) for cross slope g, or a
 * failure. */
DaylightFail daylight_root(const DaylightSide &in, const DaylightParams &p, double s, double g, double *d, double *dd,
                           DaylightWork *work = nullptr);

/** delta(s) = Z_h - H(hinge point) (white box). */
double daylight_delta(const DaylightSide &in, double s);

} // namespace ubertopo::curves
