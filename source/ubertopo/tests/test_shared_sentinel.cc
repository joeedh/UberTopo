/* Sentinel for the shared test library (plan 2026-12-16-tests-on-a-shared-library,
 * "It works" means). A test linked to the library has its own copy of every
 * static a header defines inline; some of them must be one per process. These
 * checks call library-side code (support/shared_probe.cc) and fail when the
 * test's copy and the library's differ, which would otherwise pass quietly:
 * a test that sets a ScopedBandCount for a library-side parallel_for, or takes
 * version stamps and journal ids from two sequences. In a build where tests
 * link the static libraries there is one module and every check holds. */

#include "litestl/attr/paged_store.h"
#include "litestl/util/task.h"
#include "support/shared_probe.h"
#include "ubertopo/topo/edit/journal.h"

#include "ut_test.h"

using namespace ubertopo;

int main()
{
  /* a ScopedBandCount set here reaches a parallel_for run in the library */
  {
    litestl::task::ScopedBandCount one(1);
    UT_CHECK(test::probe_parallel_band_count() == 1);
  }
  {
    litestl::task::ScopedBandCount three(3);
    UT_CHECK(test::probe_parallel_band_count() == 3);
  }

  /* one sequence of version stamps: strictly increasing across both sides */
  const uint64_t v0 = litestl::attr::next_version();
  const uint64_t v1 = test::probe_next_version();
  const uint64_t v2 = litestl::attr::next_version();
  const uint64_t v3 = test::probe_next_version();
  UT_CHECK(v0 < v1 && v1 < v2 && v2 < v3);

  /* one sequence of journal ids */
  const uint64_t j0 = topo::next_journal_id();
  const uint64_t j1 = test::probe_next_journal_id();
  const uint64_t j2 = topo::next_journal_id();
  const uint64_t j3 = test::probe_next_journal_id();
  UT_CHECK(j0 < j1 && j1 < j2 && j2 < j3);

  return ut_test_end();
}
