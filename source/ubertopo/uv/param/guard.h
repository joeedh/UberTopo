#pragma once

/* The flip guard of the nonlinear recipes (plan 2026-12-02-uv-generation
 * §4.5, §4.6, P3; W12): which triangles a chart's guard has rows for, and
 * which rows a layout already violates.
 *
 * **The guard is litestl's solve::FlipGuard2d with a margin per row.** W12
 * built it here as its own kind; it moved to litestl (solve.md, "Flip guard
 * margins"). A row of three UV vertices is limited by the smallest positive
 * root of det(x + t dx) - m, where det = det[p1 - p0, p2 - p0] and m is the
 * row's margin. A row with det <= 0 is flipped already and sets no limit (a
 * guard keeps a map valid; it can't repair one). A row with 0 < det <= m,
 * at its margin, blocks (limit 0) any step that shrinks det, and limits one
 * that grows it to det's own root. The line search's first trial is at most
 * kFirstStepOfMaxStep of the smallest row's limit, and every later trial is
 * shorter, so no row that isn't flipped is ever crossed.
 *
 * **Why the margin:** under an energy with no barrier at zero area (ARAP)
 * that keeps pulling a triangle toward a flip, each line search goes 0.8 of
 * the way to the root, so det shrinks geometrically until it rounds to 0.
 * With no margin the guard then counts the row as invalid and lifts its
 * limit, and the next step crosses: test_uv_flip_guard's ARAP solves under a
 * margin-0 guard flip good triangles that way (docs/debugging.md). The
 * margin keeps det far above the rounding of its own computation (about
 * 2^-52 of |e1| |e2|), and the blocking rule covers the approach to the
 * margin itself, where det - m rounds to 0 the same way. m is kGuardMargin
 * times the triangle's rest 2A at the stage's target scale; a row whose det
 * at the start is already at most that gets half its start det
 * (FlipGuard2d::cap_margins), so every row that isn't flipped at the start
 * has a positive margin below its det. Symmetric Dirichlet is infinite at
 * zero area, so it never approaches the margin.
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
 * negated, arap.h), so det > 0 is valid and the guard's orientation is +1.
 *
 * Flips (count_invalid, count_new_flips) are det <= 0, not the margin. */

#include <cstdint>
#include <span>

#include "litestl/solve/terms.h"
#include "litestl/util/vector.h"
#include "ubertopo/uv/chart/chart_set.h"
#include "ubertopo/uv/param/classes.h"

namespace ubertopo::uv {

using litestl::solve::FlipGuard2d;

/** The guard rows of chart @p c (see the header comment), appended to
 * @p guard with chart-local blocks, each with the margin kGuardMargin *
 * 2A * @p scale^2 (2A its rest area in the chart's scaled frame); @p row_cls
 * gets each row's class (from @p op_cls or @p judge_cls, indexed like cs.op
 * and cs.judge). Returns the number of T(f) rows added. */
uint32_t add_guard_rows(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls,
                        std::span<const TriClass> judge_cls, FlipGuard2d &guard,
                        litestl::util::Vector<TriClass> &row_cls, double scale = 1.0);

/** Rows of @p guard flipped at @p x (det <= 0, or not finite): `invalid`
 * counts those that aren't near-degenerate (@p row_cls), `near_degenerate`
 * the others. @p mask, if given, gets one flag per row. */
struct GuardCount {
  uint32_t invalid = 0;
  uint32_t near_degenerate = 0;
};
GuardCount count_invalid(const FlipGuard2d &guard, std::span<const TriClass> row_cls, const double *x,
                         litestl::util::Vector<uint8_t> *mask = nullptr);

/** Rows not flipped in @p before (a mask of count_invalid: 0) and flipped
 * at @p x that aren't near-degenerate: flips a solve made. */
uint32_t count_new_flips(const FlipGuard2d &guard, std::span<const TriClass> row_cls, std::span<const uint8_t> before,
                         const double *x);

} // namespace ubertopo::uv
