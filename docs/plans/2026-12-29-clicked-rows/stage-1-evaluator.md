# Stage 1 outcome: the evaluator's option `copy_row_keys`

Built on 2026-12-28 for [the plan](../2026-12-29-clicked-rows.md), section 4 ("The evaluator") and stage 1.

**The permanent tests were compiled and not run,** as the owner asked for no test runs. A throwaway program had the same cases and the same comparison. All numbers below are from it.

## What was built

- **`RunOptions::copy_row_keys`**, off by default, and `RunResult::copy_row_keys`. The type `CopyRowKeys` is in `proc/run/copy_row_keys.h`:
  - `find(id)` gives the key for a placement's id, or null.
  - `parts` has all pairs of an id and a place in `texts`, going up by id. `texts` has each different key once.
- **`proc/run/copy_row_keys.cc`** does the work. `run.cc` only calls it in two places: after an op that makes copies, and at the end of the run.
- **`OpDef::copy_rows_input`** marks such an op. `assembly.place` sets it.
- **Guides:** [the option](../../design/procedural-assembly-copies.md#for-programs-the-key-of-a-copys-row) and [the rules for ops](../../design/procedural-placements.md#for-people-who-write-an-op).

Nobody uses the option yet. That is stage 2.

## What differs from the plan

- **The flag is the index of an input** and not a yes or no, because the evaluator has to know which input has the places. `OpTable` refuses an index that the op doesn't have.
- **A part's row is found by `copy_of`** and not by the order of the parts, so another op can put its copies in another order.
- **Rows with an empty key are left out.** The plan doesn't say it. The members of stage 2 are empty in both cases.
- **A part has one key at most,** so the plan's rule "the first output counts" isn't needed for `copyRowKey`. It is for `rowKey`, because an op can change the column `key` and keep the ids.
- **An op that takes a table out of an assembly isn't a problem in itself.** Its rows have a key if their ids stay as they are. Rows with new ids that are made from them have none. The guide says so.
- **Feedback:** a copy that comes from the state of an earlier run has a key only if this run makes the same copy again. With `each_output` it often doesn't, because writes aren't worked out then. No graph of ours keeps an assembly in feedback.

## What the tests prove

`test_proc_copy_row_keys` has small graphs. Most run twice, the second time with every result from the cache, and each run is compared with one without the option.

- A plain copy with two tables, and copies that no output has.
- Two levels of groups, a group that is used twice with other keys, and such groups in a group that is used twice.
- One table of places with two sets of keys, a key that is changed after the copying, and a switch.
- Copies of copies, also inside a group and then outside, and copies on copies.
- Places without the column `key`, with a number in it, with an empty text, and without rows.
- Errors with and without `each_output`, a limit in the middle of a run, and a refused strict run.
- Feedback, an op of the test that keeps ids from outside its group, and one op with the flag and without.

`test_proc_copy_row_keys_random` makes graphs with three to five definitions that call each other and change keys on the way. Each group gives its copies together with their places, so the test knows the key of every part without the option. It wants exactly these parts, with no part too many. Each graph has four runs: an empty cache, the same again, some other texts, and an empty cache again. Each is compared with a run without the option: results, errors, state, statistics and the keys in the cache.

| Graphs | Runs | With an error | Parts with a key | Runs with one row and two keys | Runs with all from the cache | Differ |
|---|---|---|---|---|---|---|
| 200 (push tier) | 800 | 100 | 12,888 | 204 | 245 | 0 |
| 20,000 (`--long`) | 80,000 | 6,652 | 1,379,020 | 24,840 | 25,198 | 0 |
| 20,000 others | 80,000 | 6,820 | 1,384,796 | 25,234 | 25,300 | 0 |

**Without the option nothing changed.** The 18,000 runs of `test_proc_each_output_random --plain 3000`, also in a throwaway program, give the hash that [they gave before](../2026-12-28-failed-outputs/stage-1-evaluator.md#what-the-tests-prove): `2ce86acc2e47c2caf6a2b2cdf09caf72`. It covers results, errors, states, statistics and the cache.

## Faults put in on purpose

One at a time, in copies of the two files outside the repository. "Small" is the first test's cases, "random" 1,000 random graphs.

| Fault | Found by |
|---|---|
| The ids are completed for the first instance of the group and not for the right one | small, random |
| The groups are taken from the outside in | small, random |
| The outermost group is left out | small, random |
| Results from the cache are skipped | small, random |
| One key for each row id, which is draft 1's mistake | small, random |
| The inner row of a copy of a copy | small, random |
| The key of the first row for all parts | small, random |
| Parts that no output has are kept | small, random |
| No keys at all if one output fails | small, random |
| Empty keys are kept | small, random |
| Equal texts are kept twice | small, random |
| The option counts a step | small, random |
| The level of an id is ignored | small |
| Tables aren't looked at as outputs, only assemblies | small |

- **The level** matters only for an op that keeps ids from outside its group. `assembly.place` makes new ones. The first version of the test didn't find this fault, so it got a case for it.
- **Tables:** in the random graphs no output is a table of copies.

## Times

In `build/clang-cl-rel`, with other builds running on the computer. The middle of 41 runs, with everything in the cache:

| Graph | Without | With | Prototype |
|---|---|---|---|
| 10,000 copies in one table | 0.3 ms | 3.7 ms | 4.9 ms |
| 300 copies, 380 tables on the way | 1.4 ms | 1.4 ms | 1.3 ms |
| 50 tables with 200 copies each | 0.4 ms | 3.3 ms | 4.5 ms |
| 5,000 copies, 380 tables on the way | 1.8 ms | 2.8 ms | 3.0 ms |
| 60,000 copies in one table | 1.0 ms | 27 ms | – |

- Each copy is one part here, and all keys of a table are different. That is the slowest case for the texts.
- `--times` of the random test prints this table. The random comparison takes 0.8 s for 200 graphs and 71 to 73 s for 20,000.
- Without the option, a call of an op has one more test of a flag. That wasn't measured by itself.

## Not checked

- The permanent tests, and the whole test suite. The two new tests, seven others of the evaluator and `ubertopo_dcc_proc` were compiled with clang-cl. No other compiler was tried.
- Graphs from documents, and the fenced site. They come with stage 2.
- Several threads. The option uses nothing that runs share.
