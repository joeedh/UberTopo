#pragma once

/* for_each_pulled: a parallel loop for work items of very uneven cost
 * (docs/debugging.md, "Flattening a road's edges in parallel is barely
 * faster than serially"). Used for a skeleton's edges and faces (edge_points.h,
 * face_skeleton.h) and by dcc's Spatial (plan 2026-12-02-uv-generation W1b,
 * W1c). */

#include <atomic>

#include "litestl/util/index_range.h"
#include "litestl/util/task.h"

namespace ubertopo::topo {

/** Calls fn(i) for each i in [0, n) on several threads, each taking the next
 * index when it finishes one: curved edges differ in cost by orders of
 * magnitude, and fixed bands of them left threads idle. fn(i) must write
 * only what belongs to i and read nothing another call writes; then the
 * result doesn't depend on the schedule or the number of threads. */
template <typename Fn> void for_each_pulled(int n, Fn &&fn)
{
  constexpr int kPullers = 64; /* at least the bands; each pulls until none are left */
  if (n <= 1) {
    for (int i = 0; i < n; i++) {
      fn(i);
    }
    return;
  }
  std::atomic<int> next{0};
  litestl::task::parallel_for_chunks(litestl::util::IndexRange(0, kPullers), 1,
                                     [&](int, litestl::util::IndexRange) {
                                       for (int i = next.fetch_add(1, std::memory_order_relaxed); i < n;
                                            i = next.fetch_add(1, std::memory_order_relaxed))
                                       {
                                         fn(i);
                                       }
                                     });
}

} // namespace ubertopo::topo
