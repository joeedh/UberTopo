#include "support/shared_probe.h"

#include <atomic>

#include "litestl/attr/paged_store.h"
#include "litestl/util/task.h"
#include "ubertopo/topo/edit/journal.h"

namespace ubertopo::test {

int probe_parallel_band_count()
{
  std::atomic<int> bands{0};
  litestl::task::parallel_for(
      litestl::util::IndexRange(0, 1000),
      [&](litestl::util::IndexRange) { bands.fetch_add(1, std::memory_order_relaxed); },
      1);
  return bands.load();
}

uint64_t probe_next_version()
{
  return litestl::attr::next_version();
}

uint64_t probe_next_journal_id()
{
  return ubertopo::topo::next_journal_id();
}

} // namespace ubertopo::test
