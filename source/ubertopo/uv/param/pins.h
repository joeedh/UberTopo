#pragma once

/* Pins and anchors (plan 2026-12-02-uv-generation §4.2, §4.6, W10b): which
 * UV vertices a linear stage fixes, which it pulls with soft terms, which it
 * only translates onto, and the anchors of an unpinned chart.
 *
 * The rules (§4.6, owner review §15):
 *  - A Hard pin (layout.h's resolve_pin: every pinned coedge agrees) is a
 *    fixed variable. Hard pins at one UV point count as one: the one whose
 *    source vertex has the smallest persistent ID (then the smallest UV
 *    vertex) is kept, and the others are dropped and reported
 *    (PinsCoincide). Two pins at one point fix no scale, and fixing both
 *    would collapse the chart between them (Blender does, silently: W8).
 *  - With two or more distinct hard pins the chart is Pinned: the hard pins
 *    are fixed and soft pins don't count (they are ignored by the solve and
 *    reported if left unmet).
 *  - Otherwise soft pins count: a soft pin at the point of a kept pin is
 *    dropped like a coincident hard pin. If the hard and soft pins left are
 *    two or more distinct points, the chart is Pinned with the (at most one)
 *    hard pin fixed and the soft pins as weighted least-squares terms
 *    (defaults::kSoftPinWeight). With one, the chart is solved as unpinned
 *    and translated onto it (Translate); with none, it is unpinned (Anchors).
 *  - Reflection: with three or more hard pins that aren't collinear (exact
 *    orient2d on the targets), the stage fits the best orientation-keeping
 *    and the best reflecting similarity from its unpinned layout to the
 *    targets (fit_similarity). If the reflecting fit is strictly better, the
 *    chart is solved with one UV axis negated and reported mirrored (P4).
 *    Fewer pins never demand a reflection.
 *
 * Anchors (§4.6): the pair of boundary UV vertices whose 3-D distance is
 * largest, compared exactly (compare_sq_dist: squared distances of the
 * chart's centred, scaled positions as exact expansions), so an axis
 * permutation, which reorders the sums, can't change the pair. Exact ties
 * go to the pair whose persistent IDs, (smaller, larger), are smaller, then
 * to the smaller UV vertices. The anchor with the smaller ID comes first.
 * Candidates are pruned by distance from the chart's box centre in double,
 * with a margin far above the rounding, so most pairs are never compared;
 * the pairs left are compared exactly. */

#include <cstdint>
#include <span>

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"

namespace ubertopo::uv {

using litestl::math::double2;

/** The sign of |a - b|^2 - |c - d|^2, computed exactly. */
int compare_sq_dist(const double3 &a, const double3 &b, const double3 &c, const double3 &d);

/** The anchors of chart @p c (see the header comment): UV vertices @p a
 * and @p b (global indices). False if the chart has no boundary, or every
 * boundary vertex is at one 3-D point. */
bool find_anchors(const ChartSet &cs, uint32_t c, uint32_t &a, uint32_t &b);

/** Least-squares similarities from @p from to @p to (as complex numbers z
 * and w, centred on their means): the orientation-keeping one, w = s z, and
 * the reflecting one, w = s conj(z). `keep` and `reflect` are their
 * residuals' sums of squares; `reflect_better` is set when the reflecting
 * one is strictly smaller. */
struct SimilarityFit {
  double keep = 0.0;
  double reflect = 0.0;
  bool reflect_better = false;
};
SimilarityFit fit_similarity(std::span<const double2> from, std::span<const double2> to);

enum class PinMode : uint8_t {
  Anchors,   /* no pin: two anchors, then the area and the centre fixed */
  Translate, /* one distinct pin: solved as unpinned, then translated onto it */
  Pinned,    /* two or more distinct pins */
};
const char *pin_mode_name(PinMode m);

/** What a linear stage does with a chart's pins (see the header comment).
 * UV vertex indices are global, ascending. */
struct PinPlan {
  PinMode mode = PinMode::Anchors;
  litestl::util::Vector<uint32_t> hard;     /* fixed at their targets */
  litestl::util::Vector<uint32_t> soft;     /* least-squares terms (soft pins that count) */
  litestl::util::Vector<uint32_t> dropped;  /* pins at the point of a kept pin (PinsCoincide) */
  litestl::util::Vector<uint32_t> unused;   /* soft pins that don't count (two or more hard pins) */
  uint32_t one = topo::NONE;                /* Translate: the pin the result is moved onto */
  bool reflect_test = false;                /* three or more hard pins, not collinear */
};

/** The pin plan of chart @p c. */
void plan_pins(const ChartSet &cs, uint32_t c, PinPlan &out);

} // namespace ubertopo::uv
