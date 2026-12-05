#pragma once

/* The flip guard of the nonlinear recipes (plan 2026-12-02-uv-generation
 * §4.5, §4.6, P3; W12): which triangles a chart's guard has rows for, the
 * guard kind itself, and which rows a layout already violates.
 *
 * **UvFlipGuard** is a guard-only kind of the solver core (solve/terms.h):
 * a row of three UV vertices with det = det[p1 - p0, p2 - p0] > m, its
 * margin, limits a step dx to the smallest positive root of det(x + t dx) -
 * m, a quadratic in t (solve::smallest_positive_root). A row with det <= 0
 * is flipped already and sets no limit (a guard keeps a map valid; it can't
 * repair one). A row with 0 < det <= m, at its margin, blocks (limit 0) any
 * step that shrinks det, and limits one that grows it to det's own root. The
 * line search's first trial is at most kFirstStepOfMaxStep of the smallest
 * row's limit, and every later trial is shorter, so no row that isn't
 * flipped is ever crossed.
 *
 * **Why not litestl's FlipGuard2d** (m = 0, and a row with det <= 0 sets no
 * limit): under an energy with no barrier at zero area (ARAP) that keeps
 * pulling a triangle toward a flip, each line search goes 0.8 of the way to
 * the root, so det shrinks geometrically until it rounds to 0. From then on
 * FlipGuard2d counts the row as invalid and lifts its limit, and the next
 * step crosses: test_uv_flip_guard's guarded ARAP solves flip good
 * triangles that way (docs/debugging.md). The margin keeps det far above the
 * rounding of its own computation (about 2^-52 of |e1| |e2|), and the
 * blocking rule covers the approach to the margin itself, where det - m
 * rounds to 0 the same way. m is kGuardMargin times the triangle's rest 2A
 * at the stage's target scale; a row whose det at the start is already at
 * most that gets half its start det (cap_margins), so every row that isn't
 * flipped at the start has a positive margin below its det. Symmetric
 * Dirichlet is infinite at zero area, so it never approaches the margin.
 *
 * Rows (P3: "the flip guard gets rows for both T(f) and the flipped
 * triangles"):
 *  - every operator triangle of the chart (ChartSet::op: T(f), or the flip
 *    pass's triangles in a cloned face), in order;
 *  - then every judge triangle (T(f)) whose three UV vertices aren't an
 *    operator triangle's, in order: the T(f) guard rows. A face the flip pass
 *    didn't touch has the same triangles in both sets, so it adds none.
 * Every class keeps its rows, near-degenerate triangles included (§4.6). The
 * solves run in the chart's orientation (a mirrored chart is solved with v
 * negated, arap.h), so det > 0 is valid.
 *
 * Flips (count_invalid, count_new_flips) are det <= 0, not the margin. */

#include <cstdint>
#include <span>

#include "litestl/solve/terms.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"

namespace ubertopo::uv {

class UvFlipGuard final : public litestl::solve::GuardKind<UvFlipGuard, 3, 2> {
public:
  const char *name() const override
  {
    return "uv_flip_guard";
  }
  int32_t add(int32_t a, int32_t b, int32_t c, double margin)
  {
    const int32_t blocks[3] = {a, b, c};
    margin_.append(margin);
    return append_row(blocks, 1.0);
  }
  double margin(int32_t row) const
  {
    return margin_[row];
  }
  void set_margin(int32_t row, double m)
  {
    margin_[row] = m;
  }
  double row_max_step(int32_t row, const double *xs, const double *dxs, bool &invalid) const;

private:
  litestl::util::Vector<double> margin_;
};

/** The guard rows of chart @p c (see the header comment), appended to
 * @p guard with chart-local blocks, each with the margin kGuardMargin *
 * 2A * @p scale^2 (2A its rest area in the chart's scaled frame); @p row_cls
 * gets each row's class (from @p op_cls or @p judge_cls, indexed like cs.op
 * and cs.judge). Returns the number of T(f) rows added. */
uint32_t add_guard_rows(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls,
                        std::span<const TriClass> judge_cls, UvFlipGuard &guard,
                        litestl::util::Vector<TriClass> &row_cls, double scale = 1.0);

/** Lowers each row's margin to half its det at @p x where that det is
 * positive and at most the margin (see the header comment). */
void cap_margins(UvFlipGuard &guard, const double *x);

/** det[p1 - p0, p2 - p0] of guard row @p row at @p x (every scalar, blocks
 * of 2). */
double guard_det(const UvFlipGuard &guard, int32_t row, const double *x);

/** Rows of @p guard flipped at @p x (det <= 0, or not finite): `invalid`
 * counts those that aren't near-degenerate (@p row_cls), `near_degenerate`
 * the others. @p mask, if given, gets one flag per row. */
struct GuardCount {
  uint32_t invalid = 0;
  uint32_t near_degenerate = 0;
};
GuardCount count_invalid(const UvFlipGuard &guard, std::span<const TriClass> row_cls, const double *x,
                         litestl::util::Vector<uint8_t> *mask = nullptr);

/** Rows not flipped in @p before (a mask of count_invalid: 0) and flipped
 * at @p x that aren't near-degenerate: flips a solve made. */
uint32_t count_new_flips(const UvFlipGuard &guard, std::span<const TriClass> row_cls, std::span<const uint8_t> before,
                         const double *x);

} // namespace ubertopo::uv
