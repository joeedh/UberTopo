# Stage 6: the cache with a limit

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md).

**What was built**
- **`proc/cache.h` and `cache.cc`:** the class `Cache`, which was in `run.h`.
  - `set_limit(bytes)`, 512 MB by default. A lower limit has its effect at the end of the next run. With 0, nothing is kept between runs.
  - `bytes()`, `size()`, `keys()` (the longest unused first), `remove(key)` and `clear()`.
- **An object counts once,** however many entries hold it, and goes with its last holder. An entry's own part, its `Datum`s with their strings and
  `IdBook`s, counts for each entry.
- **Entries are thrown out at the end of a run only,** also of one that failed, the longest unused first, until the rest fits. A strict run that is
  refused leaves the cache as it was.
- **`TypeFns::bytes`,** which every type with functions needs now. Lists and grids have their own estimates. `proc/bytes.h` has the part that all share: how much
  room litestl's vectors and strings take.
- **`RunLimits::max_bytes`,** 2 GB by default. Each object and each `Datum` of the run counts once: literals, inputs, state that was read, results,
  renamed values, and grids from the data source. The run fails with `TooLarge` at the node that went over.
- **`RunStats`:** `given_bytes`, `result_bytes` and `renamed_bytes`, whose sum is what `max_bytes` limits, and `thrown_out` (entries and bytes).
- `tests/test_proc_cache.cc`. The fence that `test_proc_run.cc` had is in `tests/support/proc/fence.h` now, so that both can use it.

**The rule of levels, the graph text's grammar, the ops' keys, and the fence files with their hashes are unchanged.**

**Tests**

| Test | What was found |
|---|---|
| T1: 300 random graphs with 5 runs each, with a limit of 512 MB, of 10 kB and of 0 | Outputs, state and errors are the same bytes. 0, 9,103 and 19,061 entries were thrown out; 4,924, 7,038 and 10,840 ops ran |
| T2: one entry thrown out at a time, in the 108 of 150 random graphs whose state settles | 1,325 entries: 737 times one op more, 588 times one rename more, never anything else |
| One body in 1,000 instances of a group | Its size is right within 2%, and an unchanged run repeats nothing |
| 1,000 equal instances and `max_bytes` | Succeeds with exactly the bytes that it needs, and fails with one byte less. With a body of its own for each instance it fails |
| A large grid | Without its data source, a lost entry gives `Data`. With it, one op runs again. Two ops with one grid count it once |
| T7 | The fence's files and hashes are unchanged |

**The estimate against litestl's count** (`test_proc_cache --measure`; RelWithDebInfo, clang-cl; MB of 1,000,000 bytes)

| What the cache holds | Estimate | litestl's count | Ratio |
|---|---|---|---|
| The fence, 10 stations | 1.342 | 1.341 | 1.00 |
| The fence, 100 stations | 6.548 | 6.554 | 1.00 |
| The fence, 1,000 stations | 53.367 | 53.406 | 1.00 |
| The fence in one more group, 1,000 stations | 78.834 | 78.886 | 1.00 |
| 1,000 bodies of 8 vertices, each through a group | 30.304 | 30.393 | 1.00 |
| One body of 8 vertices in 1,000 instances | 1.677 | 1.718 | 0.98 |
| One body of 8,000 vertices in 1,000 instances | 440.788 | 440.833 | 1.00 |
| Three numbers | 0.002 | 0.001 | 1.23 |

- **A body takes 13.8 kB besides the pages of its columns.** That number is measured, not derived. Without it, 1,000 small bodies were counted at 54% of their size.
- **The estimate is for bodies as the topology builder leaves them.** A complex that was only constructed takes 72 kB, and is counted at 20 kB.

**Times** (same build, medians)

| What | Time |
|---|---|
| The fence with 1,000 stations, nothing changed | 0.059 to 0.061 ms in four runs (0.06 ms before; the stop rule is at 1 ms) |
| Its path changed, before the cache is full | 929 to 946 ms |
| Its path changed, with the cache full | 927 to 931 ms |
| The same fence with a limit of 0 | 959 to 985 ms |
| Throw out all of 10,000 small entries | 2.5 to 2.6 ms |
| Throw out all of 100,000 | 25 to 27 ms |
| Throw out all of 1,000,000 | 512 to 560 ms |
| A run of 1,000 ops with new results that throws out 1,000 of 1,000,000 entries | 2.8 to 3.1 ms |

- **Throwing out costs 0.25 to 0.6 µs for each entry that goes,** and nothing for those that stay, since the entries are in a list by their last use.
- **512 MB hold about 10 versions of the fence with 1,000 stations.**

**Differences from the plan, or details that it left open**
- **Entries don't store the number of their last run and lookup.** They are in a list, and a lookup moves its entry to the end. That is the same order, and nothing has to be sorted.
- **The bytes of results and of renamed values are per run,** with a third part for what the run was given. The plan names only two parts, but literals, inputs
  and grids take memory as well.
- **What came from the cache counts too** for `max_bytes`, since the run holds it. So whether a run is too large doesn't depend on the cache.
- **An object is in the part of the value that had it first.** A body that passes through a group unchanged adds only its book to `renamed_bytes`.
- **The state of feedback that wasn't evaluated doesn't count.** The run only passes it on.
- **An error about a literal of a script or of a definition's results** has node 0 and names the definition.
- **`Cache::remove()` and `keys()`** are there for tests.

**For stage 7**
- **Each new type of object needs `TypeFns::bytes`,** and `OpTable::add_type` refuses it otherwise. Test it with litestl's count, as `measure()` in `test_proc_cache.cc`
  does. Memory from `std::vector` isn't in that count.
- **Two collections that share a column count it twice,** as bodies do with shared pages, unless a column is an object with a count of its own in the cache.
- **`bytes` is called for each value that isn't in the cache yet,** so it may not walk over all rows.
- **For the test of purity** ("every op twice with an empty cache"), `Cache::remove()` throws out the entry of a single op.
- **`Bench::limits`** sets the limits for reading a graph text in tests, such as more than 256 sockets on an interface.

**Not tested**
- With gcc and cl, on Linux, or under a sanitizer. Only clang-cl was run here. `test_proc_cache` has the label `san_slow` because it takes 2.9 s without one; its time under a
  sanitizer isn't measured.
- The estimate of a list against litestl's count.
- The estimate of bodies with curves or with attribute columns of an op's own.
- `max_bytes` at its default of 2 GB. The tests set lower limits.
