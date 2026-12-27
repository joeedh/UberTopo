# Outcome: wires are kept between runs

Stage 2 of [the plan](../2026-12-26-bodies-as-copies.md), built on 2026-12-26 after [its pressure test](wires-kept-test.md) ("the design" below).

- **One moved pole of a line with 1,050 poles: the graph takes 164 ms instead of 462.** `wire.span` takes 11 instead of 295.
- A first run and a dragged sag cost the same as before, within the spread.
- No existing result, kept text or hash changed.

## What was built

- **`OpCall::find_kept(kind, key)` and `OpCall::keep(kind, key, value)`** (`proc/op_call.h`, `proc/run.cc`). The values are ordinary entries of the run's
  `Cache`, under a tag of their own (`ProcKept`) with the op's name and version and the word for the kind.
- **`wire.span` keeps each finished wire** (`shape/wire.cc`). The key has everything that the design lists.
- **`RunStats::kept_made` and `kept_hits`** count them apart from the results of ops.
- **The rules** are in the comment of `op_call.h` and in [runner.md](../2026-12-23-evaluator-core/runner.md), "Values that ops keep". Finding 7 (byte counts can depend on
  earlier runs) is one point there, and in the comment of `max_bytes`.

## What differs from the design

- **With a limit of 0 the runner gives the op no cache at all,** so nothing is kept even within one run. The cache itself would hold entries until the run ends.
- **One more rule:** ids in a kept value count as made by a call only if the call makes them with `make_id()`, also when it finds the value. A wire isn't affected, because a
  prototype keeps its ids to itself.
- **Two to four new wires was too low as an expectation.** The poles next to a moved one turn a little, so four spans change. In the test that is 14 wires,
  and in the measured line 16 to 26 of about 2,000.

## Times

Release build with clang-cl, on a busy machine. The graph `power_line` alone, without a document. Old and new in turn, three times each. A number is the middle of the three medians, in ms.
In brackets are the lowest and highest single run.

| Experiment | Before | After |
|---|---|---|
| 1. One pole moved | 462 (455 to 469) | 164 (157 to 168) |
| 2. First run | 462 (449 to 484) | 465 (448 to 491) |
| 3. A pole dragged, steps 1 to 5 | 458 (446 to 470) | 156 (152 to 163) |
| 3. Steps 6 to 50 | 447 (424 to 500) | 156 (145 to 163) |
| 4. Undo | 1.3 | 1.0 |
| 4. A move after the undo | 452 (414 to 508) | 155 (149 to 159) |
| 4. Another material for the arms | 267 (246 to 340) | 114 (112 to 119) |
| 4. A move after that | 451 (406 to 491) | 155 (150 to 158) |
| 5. Two lines on one terrain, a pole of each in turn | 451 (431 to 483) | 157 (150 to 166) |
| 7. A dragged sag | 167 (156 to 189) | 170 (161 to 192) |

- **Memory:** after one move the cache has 92 MB instead of 156. In the drag it is full at step 37 instead of step 6.
- **A first run** differed by +1.7%, -2.2% and +0.4% in the three pairs.

6. Many different wires, one pole moved:

| Different wires | Before | After | First run, before and after |
|---|---|---|---|
| 9,886 | 2,583 | 853 | 2,402 and 2,387 |
| 14,886 | 3,960 | 1,438 | 3,692 and 3,675 |
| 19,886 | 5,478 | 3,778 | 5,054 and 5,020 |

- At 15,000 all old wires are still found, although the cache is full. At 20,000 half of them are thrown out after each run. That is still faster than before.

## Tests

- **`test_shape_wire_kept`** (7 s): counts of wires made and found, each input alone, two calls in one graph, ids, two tables, limits, failures, lost entries, and 160 random edits. Each
  result is compared with a run on an empty cache.
- **`test_proc_threads`** runs a power line in each worker, with a table and a cache of its own.
- **`test_dcc_proc_generated_wires`**: its random edits also change the material now.

Each fault was put in once, on purpose. All failed in `test_shape_wire_kept`, except the one marked:

| Fault | What failed |
|---|---|
| Never finds a wire | A moved pole; also `test_proc_threads` |
| Forgets what a run didn't use | Undo then a move, two graphs in turn; also `test_proc_threads` |
| Forgets all after a failed run | A move after a failed run |
| Radius, sag or material left out (one at a time) | Each input alone, two calls in one graph, random edits |
| Ids left out; ids and depth left out | Ids of two nodes; the same node at two depths |
| **Only the depth left out** | **Nothing.** The ids contain the depth, as the design says |
| A static map | Two tables, limits; also `test_proc_threads` |
| Ignores a limit of 0 | Limits |
| Keeps a failed wire | The same bad sag twice |
| Op name, version or kind left out | Whose value it is (a small op made for the test) |

- For the last fault but one, my first version also counted wrongly, and so failed for another reason. The table has the second version.

**Run here, all passing:**
- `test_shape_wire` and its `_random`, `_kept`, `_tube` and `_list`, and `test_shape_all_ops`
- `test_proc_run`, `_cache`, `_threads`, `_barriers_proof`, `_terrain_proof` and `_kept_texts`
- `test_dcc_proc_barriers`, `_lines`, `_generated_wires`, `_generated_random` and `_generated_kept`
- `check_shared_symbols` and `check_coredcc_includes`.

The random edits of `test_dcc_proc_generated_wires` could undo the step that gave the block its graph, and then compared nothing. The new edit brought this out. They now undo
only their own steps.

## Not checked

- **The whole edit in forgedcc,** 501 ms with the prototype. It is measured later.
- **The thread sanitizer and MSVC.** Only CI has them.
- **Drawing.** Tests compare saved texts, hashes and prototypes, and the block's lists in `dcc`, but no pictures.
