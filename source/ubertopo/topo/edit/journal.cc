#include "ubertopo/topo/edit/journal.h"

#include <atomic>

namespace ubertopo::topo {

/* One counter for the process. It lives here, out of line, rather than as a
 * function-local static in the header: a static in an inline function gets one
 * copy per module on Windows, so a test linked to the shared test library and
 * the library itself would issue ids from two sequences (plan
 * 2026-12-16-tests-on-a-shared-library). */
uint64_t next_journal_id()
{
  static std::atomic<uint64_t> counter{0};
  return counter.fetch_add(1, std::memory_order_relaxed) + 1;
}

}  // namespace ubertopo::topo
