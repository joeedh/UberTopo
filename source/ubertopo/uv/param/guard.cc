/* The flip guard (guard.h). */

#include "ubertopo/uv/param/guard.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::uv {

namespace util = litestl::util;
namespace solve = litestl::solve;

namespace {

std::array<uint32_t, 3> sorted(const std::array<uint32_t, 3> &v)
{
  std::array<uint32_t, 3> s = v;
  std::sort(s.begin(), s.end());
  return s;
}

double det_of(const double *p0, const double *p1, const double *p2)
{
  const double e1x = p1[0] - p0[0], e1y = p1[1] - p0[1];
  const double e2x = p2[0] - p0[0], e2y = p2[1] - p0[1];
  return e1x * e2y - e1y * e2x;
}

} // namespace

double UvFlipGuard::row_max_step(int32_t row, const double *xs, const double *dxs, bool &invalid) const
{
  /* as solve::FlipGuard2d, with det - margin in place of det */
  const double e1x = xs[2] - xs[0], e1y = xs[3] - xs[1];
  const double e2x = xs[4] - xs[0], e2y = xs[5] - xs[1];
  const double f1x = dxs[2] - dxs[0], f1y = dxs[3] - dxs[1];
  const double f2x = dxs[4] - dxs[0], f2y = dxs[5] - dxs[1];
  const double det = e1x * e2y - e1y * e2x;
  const double b = (e1x * f2y - e1y * f2x) + (f1x * e2y - f1y * e2x);
  const double a = f1x * f2y - f1y * f2x;
  if (!(det > 0.0)) {
    invalid = true;
    return std::numeric_limits<double>::infinity();
  }
  const double c = det - margin_[row];
  if (c > 0.0) {
    return solve::smallest_positive_root(a, b, c);
  }
  /* At its margin, within rounding: the line searches have driven det down
   * to it. Treating the row as invalid would lift its limit, and the next
   * step would cross zero (FlipGuard2d does, at det = 0). Block any step
   * that shrinks det; allow one that grows it, up to det = 0. */
  if (b < 0.0 || (b == 0.0 && a < 0.0)) {
    return 0.0;
  }
  return solve::smallest_positive_root(a, b, det);
}

uint32_t add_guard_rows(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls,
                        std::span<const TriClass> judge_cls, UvFlipGuard &guard, util::Vector<TriClass> &row_cls,
                        double scale)
{
  const ChartView v = cs.chart(c);
  const uint32_t u0 = v.uv_begin;
  const double k = defaults::kGuardMargin * scale * scale;
  util::Vector<std::array<uint32_t, 3>> keys;
  for (uint32_t t = v.op_begin; t < v.op_end; t++) {
    const auto &tv = cs.op.verts[int(t)];
    const TriFrame &f = cs.op.frame[int(t)];
    guard.add(int32_t(tv[0] - u0), int32_t(tv[1] - u0), int32_t(tv[2] - u0), k * (f.x1 * f.y2));
    row_cls.append(op_cls[t]);
    keys.append(sorted(tv));
  }
  std::sort(keys.data(), keys.data() + keys.size());
  uint32_t added = 0;
  for (uint32_t t = v.judge_begin; t < v.judge_end; t++) {
    const auto &tv = cs.judge.verts[int(t)];
    if (std::binary_search(keys.data(), keys.data() + keys.size(), sorted(tv))) {
      continue;
    }
    const TriFrame &f = cs.judge.frame[int(t)];
    guard.add(int32_t(tv[0] - u0), int32_t(tv[1] - u0), int32_t(tv[2] - u0), k * (f.x1 * f.y2));
    row_cls.append(judge_cls[t]);
    added++;
  }
  return added;
}

void cap_margins(UvFlipGuard &guard, const double *x)
{
  for (int32_t r = 0; r < guard.rows(); r++) {
    const double d = guard_det(guard, r, x);
    if (d > 0.0 && !(d > guard.margin(r))) {
      guard.set_margin(r, 0.5 * d);
    }
  }
}

double guard_det(const UvFlipGuard &guard, int32_t row, const double *x)
{
  const int32_t *b = guard.row_blocks(row);
  return det_of(x + size_t(b[0]) * 2, x + size_t(b[1]) * 2, x + size_t(b[2]) * 2);
}

GuardCount count_invalid(const UvFlipGuard &guard, std::span<const TriClass> row_cls, const double *x,
                         util::Vector<uint8_t> *mask)
{
  GuardCount n;
  if (mask) {
    mask->resize(guard.rows());
  }
  for (int32_t r = 0; r < guard.rows(); r++) {
    const bool bad = !(guard_det(guard, r, x) > 0.0);
    if (mask) {
      (*mask)[r] = bad ? 1 : 0;
    }
    if (!bad) {
      continue;
    }
    if (row_cls[r] == TriClass::NearDegenerate) {
      n.near_degenerate++;
    }
    else {
      n.invalid++;
    }
  }
  return n;
}

uint32_t count_new_flips(const UvFlipGuard &guard, std::span<const TriClass> row_cls, std::span<const uint8_t> before,
                         const double *x)
{
  uint32_t n = 0;
  for (int32_t r = 0; r < guard.rows(); r++) {
    if (before[r] || row_cls[r] == TriClass::NearDegenerate) {
      continue;
    }
    if (!(guard_det(guard, r, x) > 0.0)) {
      n++;
    }
  }
  return n;
}

} // namespace ubertopo::uv
