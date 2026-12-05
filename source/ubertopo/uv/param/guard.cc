/* The flip guard (guard.h). */

#include "ubertopo/uv/param/guard.h"

#include <algorithm>
#include <array>

#include "ubertopo/uv/param/defaults.h"

namespace ubertopo::uv {

namespace util = litestl::util;

namespace {

std::array<uint32_t, 3> sorted(const std::array<uint32_t, 3> &v)
{
  std::array<uint32_t, 3> s = v;
  std::sort(s.begin(), s.end());
  return s;
}

} // namespace

uint32_t add_guard_rows(const ChartSet &cs, uint32_t c, std::span<const TriClass> op_cls,
                        std::span<const TriClass> judge_cls, FlipGuard2d &guard, util::Vector<TriClass> &row_cls,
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

GuardCount count_invalid(const FlipGuard2d &guard, std::span<const TriClass> row_cls, const double *x,
                         util::Vector<uint8_t> *mask)
{
  GuardCount n;
  if (mask) {
    mask->resize(guard.rows());
  }
  for (int32_t r = 0; r < guard.rows(); r++) {
    const bool bad = !(guard.det(r, x) > 0.0);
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

uint32_t count_new_flips(const FlipGuard2d &guard, std::span<const TriClass> row_cls, std::span<const uint8_t> before,
                         const double *x)
{
  uint32_t n = 0;
  for (int32_t r = 0; r < guard.rows(); r++) {
    if (before[r] || row_cls[r] == TriClass::NearDegenerate) {
      continue;
    }
    if (!(guard.det(r, x) > 0.0)) {
      n++;
    }
  }
  return n;
}

} // namespace ubertopo::uv
