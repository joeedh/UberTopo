#pragma once

/* The speed-and-work probe of plan 2026-12-02-uv-generation §5.3: wall time
 * and allocator bytes in use, sampled at stage boundaries. Informational
 * only (P1): nothing on the output path reads it, and time never selects an
 * answer.
 *
 * Bytes come from alloc::getMemorySize(), the total held through
 * litestl::alloc by all threads. NO_DEBUG_ALLOC builds have no count, and
 * report -1. A true peak counter is OI-UV-8. The iteration and evaluation
 * counts, the energy trace and the factorization nonzeros belong to the
 * solver's report (W9 onward). */

#include <cstdint>
#include <span>

#include "litestl/platform/time.h"
#include "litestl/util/alloc.h"
#include "litestl/util/vector.h"

namespace ubertopo::uv {

struct StageSample {
  const char *stage = nullptr; /* a string literal: the stage that just ended */
  uint64_t ns = 0;             /* since the probe started */
  int64_t bytes = -1;          /* allocator bytes in use; -1 without a count */
};

class StageProbe {
public:
  StageProbe() : t0_(litestl::time::now_ns()) {}

  /** Records the end of @p stage (a string literal). */
  void mark(const char *stage)
  {
    StageSample s;
    s.stage = stage;
    s.ns = litestl::time::now_ns() - t0_;
    s.bytes = bytes_in_use();
    samples_.append(s);
  }

  std::span<const StageSample> samples() const
  {
    return {samples_.data(), size_t(samples_.size())};
  }

  /** Allocator bytes in use now; -1 in NO_DEBUG_ALLOC builds. */
  static int64_t bytes_in_use()
  {
    const size_t b = litestl::alloc::getMemorySize();
    return b == size_t(-1) ? -1 : int64_t(b);
  }

private:
  uint64_t t0_ = 0;
  litestl::util::Vector<StageSample, 8> samples_;
};

} // namespace ubertopo::uv
