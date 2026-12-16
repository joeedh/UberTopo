#pragma once

/* Probes compiled into the shared test library (plan
 * 2026-12-16-tests-on-a-shared-library, "It works" means). Each function runs
 * library-side code, in the module that holds ut_shared_probe's objects, so a
 * test can tell whether its own copy of a header static is the library's.
 * Only test_shared_sentinel uses them. They don't use UT_CHECK: ut_test.h's
 * failures() would be the library's copy. */

#include <cstdint>

namespace ubertopo::test {

/** How many bands task::parallel_for splits 1000 items into when called from
 * inside this module, on the calling thread (so a ScopedBandCount set by the
 * caller applies if, and only if, the caller and this module share the
 * band-override thread_local). */
int probe_parallel_band_count();

/** attr::next_version() as this module sees it. */
uint64_t probe_next_version();

/** topo::next_journal_id() as this module sees it. */
uint64_t probe_next_journal_id();

} // namespace ubertopo::test
