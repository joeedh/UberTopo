# Stage 1: buildings from a table

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28.

## What was built

- **The rule for groups.** A definition can have one input of the type `row`. If a table is linked to it, the group runs once for each row, and each output becomes a column.
  - The rule itself is in `proc/graph/row_groups.h`, its checks are in `proc/graph/check.cc`, and the run is in `proc/run/run_rows.cc`.
  - `run.cc` was near the size limit. Its class is now in `proc/run/runner.h`.
- **Three ops:** `row.number`, `row.seed` (`proc/nodes/row/`) and `place.points` (`proc/nodes/place/points.cc`), with the list type `place_point` and its op `place_point.add`.
- **Documents:** the socket `proc.row`, and the conversions that let coredcc accept a table on a `row` input and a single value on a `column` input.
  - The conversions are never called. A test counts the calls.
  - coredcc allows such a link anywhere. Our checker refuses the wrong ones: `d3/52: input row is a row and is linked to a coll`.
- **The example:** `tests/data/proc/buildings.graph.txt` with 12 buildings. No two of them have the same prototype.
- **Picture:** `C:/dev/artifacts/plan9-buildings_ubertopo_procedural_2026-12-28.png` shows all 12.
  - Two buildings have the same size but different windows.
  - Buildings with one storey have no windows on the side of the door. That is how plan 5's group works.

No old hash, id, draw key, kept text or op line changed. `all_ops.txt` has 6 new lines.

## What it proves

| Check | Result | Test |
|---|---|---|
| F2: each building has its own windows | Equal sizes with different keys give different prototypes. Rows in another order make no body again. Rows without a key get different windows | `test_proc_buildings` |
| F3: the same as separate groups | Three plain groups with the numbers typed in give the same bodies. Draw keys are the same when the group is nested deeper | `test_proc_buildings`, `test_proc_rows` |
| F4: a changed row leaves the others alone | One wider building makes one body | `test_proc_buildings` |
| F14: documents | The same hashes as the text, also after undo, redo, saving and loading | `test_dcc_proc_rows` |
| F15: the kept texts | Unchanged | `test_proc_kept_texts` |
| Threads and caches | The same with 1, 4 and 8 threads, without a cache and with a small one | `test_proc_buildings`, `test_proc_rows` |
| A group for each row inside another one | Each inner table runs by itself, and errors name both rows | `test_proc_rows` |

**The three faults from the pressure test:**
- **Finding 5, a crash without rows:** an op that fails after the group now names the group node, with and without rows.
- **Finding 6, equal draw keys:** an entry without a key gets its draw key from its place in the list, so two such buildings look different.
- **Finding 9, feedback:** it is refused in the group and in every group inside it. The message names the node that has it.

**An error inside a row:** `d1/101 (instance 28/121/101, for row 1 (key "store")): profile.make: the side from "a" to "b" is 0 m long, which is less than 1 cm`. In a document the message has the row too, but not the instance.

## What differs from the plan

| Plan | Built | Why |
|---|---|---|
| The row is part of the message | `Error::row` and `ProcPlace::row` have it as well | A user interface can show the row without reading the text |
| The group gives the prototype | The example's group also gives a frame, and `place.turn` uses it | A body's long side always lies along its own x axis. So 2 of the 12 buildings, which are deeper than wide, stood across their lots |
| Nothing about it | Rows count as steps of the run, before they get memory | A table with millions of rows stops at the limit, and doesn't use up the memory first |
| Nothing about it | A table input always needs a table. `none` gives `d2/3: input 101 needs a value` | Without a table there is no number of rows |
| Nothing about it | Every column depends on the table, also if the group doesn't read its row | The column has the table's ids. So a table made from its own column is a cycle |
| Nothing about it | Quarter turns of `place.points` are exact | Buildings at 90 degrees get numbers without rounding errors |

## Times

Release, clang-cl, 16 threads, without ground, medians of several runs. Milliseconds.

| Buildings | First run | Nothing changed | One more row | One row wider | One row moved | Another wall material | Cache |
|---|---|---|---|---|---|---|---|
| 3 | 9.8 | 0.5 | 4.0 | 2.8 | 0.5 | 5.1 | 1.1 MB |
| 30 | **134** | 4.6 | **11.7** | 8.7 | 6.0 | 77 | 11.9 MB |
| 100 | 463 | **17.8** | 21.8 | 22.9 | 20.2 | 256 | 39.4 MB |
| 300 | 1,377 | 64 | 64 | 63 | 58 | 859 | 122 MB |

- The bold numbers have goals: 200, 15 and 25 ms. All are met.
- One more or wider row runs 52 ops, and a moved row 13.
- Each building takes about 0.4 MB of the cache. The cache holds 512 MB, so about 1,300 different buildings.
- With 300 buildings, a run without changes takes 64 ms, because every op of every row is looked up in the cache. Skipping whole rows would need a cache key for a group. **Recommended:** not now, since a site has few buildings.

**An old graph, before and after.** Every graph uses `run.cc` and `check.cc`, so the wood of plan 8 on 2 km was measured with the old and the new programs, one after the other. Milliseconds.

| | Before | After |
|---|---|---|
| First run | 1,410 | 1,368 |
| Another limit for the noise | 157 | 158 |
| Another shape of the oaks | 38 | 51 |
| The road moved | 460 | 465 |
| With the record of the stand: first run | 1,435 | 1,447 |
| With the record of the stand: another limit for the noise | 231 | 237 |

- The oaks took 47 to 52 ms in three earlier runs of the old program, so 38 is an outlier.
- Memory is the same: 223.5 MB, and 255.1 MB with the record.

## Faults put in on purpose

Each was put in, built, tested and taken out again.

| Fault | Found by |
|---|---|
| A row's hash leaves out the draw key | `test_proc_rows`, `test_proc_row_ops` |
| A row's hash contains the row's place in the table | `test_proc_rows`, `test_proc_buildings` |
| A row's hash leaves out the numbers | `test_proc_rows`, `test_proc_buildings` |
| A failed op looks for its input's origin inside a group that ran no rows (finding 5) | `test_proc_rows`; `test_proc_buildings` crashes |
| Feedback in a group inside the group is allowed (finding 9) | `test_proc_rows` |
| `none` is accepted as the table of a group that doesn't read its row | **Not found at first.** `test_proc_rows` has a case for it now |
| A column doesn't depend on the table when cycles are looked for | `test_proc_rows` |
| A body can come out of the group | `test_proc_rows` |
| Rows aren't counted as steps | `test_proc_rows` |
| An error doesn't say the row's key | `test_proc_rows`, `test_proc_buildings` |
| `row.seed` is the same for all rows | all three |
| `place.points` takes its draw keys from the ids | `test_proc_row_ops` |
| Quarter turns aren't exact | `test_proc_row_ops` |
| A document keeps an old error when only the row is another one | `test_dcc_proc_rows` |
| Only prototypes can be linked to a column in a document | `test_dcc_proc_rows` |

`test_dcc_proc_rows` also found a real fault while it was written: in a document, an error didn't say in which row it was.

## What wasn't checked

- **Tests that ran:** 32 programs of `test_proc_*` and `test_shape_*`, and 10 of `test_dcc_proc_*`, all with clang-cl in RelWithDebInfo.
- **A test that should have run:** `test_dcc_proc_shapes` has a list of all ops, and the four new ones weren't in it. CI found that. They were added on the same day.
- **Not run:** the other `test_dcc_proc_*` programs, the tests labelled `long`, MSVC, Linux, Debug, and the sanitizers.
- **F13, the same bits on all compilers:** there is no `buildings.expected.txt` yet, so CI's compilers can't be compared on this graph. `test_proc_buildings --hash` prints the hash. **Recommended:** add the file with the whole site in stage 5.
- **forgedcc** hasn't been built with this. That is stage 6.
- **The new sockets in a user interface:** only the document was tested, not how a link is drawn.
