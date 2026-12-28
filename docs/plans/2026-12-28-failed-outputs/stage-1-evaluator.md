# Stage 1 outcome: the evaluator's option `each_output`

Built on 2026-12-28 for [the plan](../2026-12-28-failed-outputs.md), section 4 ("The evaluator") and stage 1.

## What was built

In `source/ubertopo/proc/run/`:

- `RunOptions::each_output`, off by default, and `RunResult::errors`. `run.h` documents both.
- An error is kept for every task on the stack, because all of them need the value. Another output that comes to one of
  these tasks gets the same error, and nothing runs again.
- A limit of the whole run (steps, op calls, bytes, state) is marked where the error is made (`Runner::fail_run`, at six
  places) and fails every output.
- An error before the first output fails every output: a script that doesn't compile, a refused strict run, too many bytes
  in the literals.
- Feedback writes are skipped, and the state of the result is the one that was given.

Nobody uses the option yet. That is stage 2.

## What the plan doesn't say

- **An output that failed with an error of its own gets the limit's error too,** if a later output reaches a limit of the
  run. All outputs then have the same error, in every order. The plan only names the outputs that were ready.
- **The limit on state counts only the feedback reads that were evaluated.** Without the option, the entries of the new
  state are checked against it as well. With the option there is no new state.
- `RunResult::dropped` stays empty with the option, for the same reason.
- How many steps a run takes can depend a little on the order of the outputs. So a graph that is right at the limit can
  reach it in one order and not in another. All outputs fail or none does.

## What the tests prove

`test_proc_each_output` has small graphs:

- Eight outputs that need different nodes of one failed way, also through nested groups, switches and rows. Each has the
  right message, and the failed op is called once (once for each instance of a group).
- Steps, op calls, bytes and state, each with a small output, a large one, and one that fails by itself, in all six
  orders: every output fails. The rows' steps and the bytes of a grid from outside are tested in both orders. The small
  output alone is within each limit.
- The limits on ids and on nested groups fail only the output that needs the value.
- The errors before the first output, and a cycle in a program that wasn't checked.
- A feedback write that fails: no output fails with the option, and the run fails without it.

`test_proc_each_output_random` makes random graphs in which random op calls fail. It compares each output with a run of a
graph that has only this output, without the option, cold and with a warm cache, for three rounds of edits. It compares
the value's hash with its ids, or every field of the error.

| Graphs | Number | Outputs with a value | Outputs with an error | Differ |
|---|---|---|---|---|
| Groups, switches, feedback, push tier | 200 | 1,786 | 629 | 0 |
| A group for each row, push tier | 200 | 2,103 | 219 | 0 |
| Groups, switches, feedback, `--long` | 20,000 | 180,408 | 58,872 | 0 |
| A group for each row, `--long` | 20,000 | 207,044 | 25,564 | 0 |

**Without the option nothing changed:** `--plain 3000` makes 18,000 runs with random limits, 9,745 of which fail, and
hashes results, errors, states, statistics and what is in the cache. The evaluator from before this stage and the new
one give the same hash, `2ce86acc2e47c2caf6a2b2cdf09caf72`. The hash isn't kept in a test, because the bytes in it depend
on the standard library.

## Faults put in on purpose

One at a time, and all were removed again. "Small" is `test_proc_each_output`, "random" is
`test_proc_each_output_random`.

| Fault | Found by |
|---|---|
| Only the task on top of the stack is marked | small, random |
| All tasks but the top one are marked | small, random |
| Coming to a failed task doesn't mark the tasks on the way there | small, random |
| A limit fails only the outputs that come later | small |
| The limit on op calls isn't marked | small |
| The limit on steps isn't marked | small |
| The same for the steps of rows | small |
| The limit on state isn't marked | small |
| The bytes of a value aren't marked | small |
| The same for the bytes of a grid | small |
| Every error with the code `TooLarge` or `Ids` fails the run | small, random |
| The feedback writes run | small, random |
| `error` is the last error and not the first | small, random |
| No errors for the outputs if the run fails before the first of them | small |
| The option is always on | small, random |
| The state of the result is empty | small, random |

The random test can't find the faults about limits of the run, because it leaves these limits out.

## Times

In `build/clang-cl-rel`, with other programs running on the computer:

- `test_proc_each_output`: 0.4 to 0.6 s with the start of the process.
- `test_proc_each_output_random`: 0.75 to 0.93 s by its own clock, 1.7 to 2.4 s with the start of the process.
- `test_proc_each_output_random --long` (label `long`): 84 s.

## Not checked

- Only clang-cl was built here. UberTopo's CI built it with gcc, clang and MSVC, and ran the tests with the sanitizers. Everything passed except `check_shared_symbols`: the random test used `hex()`, which the shared test library has too. It uses `append_hash` now.
- The whole test suite. These existing tests passed: `test_proc_` with `eval`, `random` (also `--long`), `run`, `rows`,
  `row_ops`, `cache`, `grids`, `script`, `switch`, `threads`, `hostile` and `facade`. `ubertopo_dcc_proc` was built, but
  none of its tests ran.
- What the option costs in time. Without it, a run has one more test of a flag for each output and each value.
- The option with several threads, and with graphs from documents.
