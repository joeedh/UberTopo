# Stage 8: the proof, and what a run costs

Part of the [outcome of plan 3](../2026-12-23-evaluator-core-outcome.md). The specification is [proof.md](../2026-12-23-evaluator-core/proof.md).

**The proof holds.** A graph that is made in a coredcc document computes the windows of a facade. Written as two text files, it gives the same results in a program
that doesn't include or link coredcc.

**What was built** (only tests and their data; `proc/` and `dcc/proc/` are unchanged)
- **`tests/data/proc/facade.graph.txt`, `facade.values.txt`, `facade.expected.txt`:** the graph, its values, and the hashes of the results.
- **`tests/dcc/proc_facade.h`** makes the document: `layout.grid` with 26 nodes, `facade` with 9, `floor` and `tower` around it, and the root. A node's id is
  100 plus its row in the tables of proof.md.
- **`tests/dcc/test_dcc_proc_facade.cc`** translates the document, compares the texts with the files, and runs both.
- **`tests/support/proc_facade.h` and `tests/test_proc_facade.cc`** read the files and check the results without coredcc.
- Shared helpers moved out of single tests: `support/proc_data.h`, `dcc/proc_list_edits.h`, and `copy_values()` in `support/proc_bench.h`.

**The rule of levels, the graph text's grammar, the ops' keys, and the fence files with their hashes are unchanged.** So are the grids of G3.

**What was checked**

| Check from proof.md | Result |
|---|---|
| The document's graph and the files give the same hash | Yes, for all three outputs, with `level` 1 and 0. The files are what the bridge writes, byte for byte |
| 7 openings | x = 2, 2, 5, 5, 8, 8, 3.4 and z = 0.9, 3.9, 0.9, 3.9, 0.9, 3.9, 0.9. With seed 1 the windows are plain, plain, plain, tall, plain, tall, bay |
| T8: the facade at depths 1, 2 and 3 | The same `window`, `bay_x` and `z` in the same order, and 21 different ids |
| `level` 0 | The three street walls. Neither `layout.grid` nor `random.pick` runs |
| A wall inserted first with `core.list.insert` | The openings of the other walls keep their ids and windows, also after undo and redo |
| A strict run | The same hashes |
| Beyond proof.md | Ten other orders of making the nodes and links give the same text, and so does the document after saving and loading |

**Tests** (RelWithDebInfo, clang-cl, Windows): all 32 `test_proc_*`, `test_dcc_proc*` and `check_*` tests below passed, in 6.4 s together.
- `test_proc_facade` (0.06 s) and `test_dcc_proc_facade` (0.20 s) are new. Neither needs the label `san_slow`.
- The others: the 17 other `test_proc_*` and 11 other `test_dcc_proc*` programs, `check_shared_symbols` and `check_coredcc_includes`. The two runs labelled
  `long`, `test_proc_random_long` and `test_dcc_proc_random_long`, weren't run.

## Times

Medians. One run computes the facade three times, once at each depth.

| Without coredcc | 4 walls (7 openings each) | 1,000 walls (1,750 openings each) |
|---|---|---|
| First run | 1.08 ms (99 ops) | 176 ms (99 ops) |
| Nothing changed | 0.15 ms (0 ops) | 0.15 ms (0 ops) |
| Another seed | 0.22 ms (6 ops) | 64 ms |
| Another height of the sill | 0.42 ms (12 ops) | 89 ms |
| Another module, but the same number of bays | 0.18 ms (12 ops) | 5.4 ms |
| The first wall wider | 0.93 ms (81 ops) | 125 ms |
| `level` changed to a value that ran before | 0.21 ms | 0.21 ms |

| The bridge | 4 walls | 1,000 walls |
|---|---|---|
| First translation | 0.18 ms | 1.7 ms |
| Nothing changed | 0.011 ms | 0.23 ms |
| A value changed | 0.039 ms | 1.5 ms |
| A node or link changed | 0.12 ms | 1.6 ms |
| Translate and run after a wall got wider | 1.1 ms | 189 ms |

- **Three depths cost three times as much.** An id contains the depth of its node in nested groups, and an op's key contains the ids of its inputs. So the same facade at
  another depth finds nothing in the cache. Equal instances at one depth share everything. This follows from the rule of levels.
- **A small change of the module runs four ops for each facade.** The number of bays stays the same, so everything after `column.floor` is found in the cache.
- **A change of one value makes the bridge collect the values of three definitions:** the one that changed and the two that use it directly. It reads no definition again
  and makes no graph text.
- **The files:** the graph text has 3,881 bytes. The values text has 584 bytes for 4 walls and 22,400 for 1,000.

## Where a run with 100,000 rows spends its time

**Answer: in sorting ids.** Stage 7 suspected `OutputBook` (`proc/ids.cc`), and the profile confirms it. Each op sorts the ids of every input and output again, to find
duplicates and to look up each id's level. `ids.cc` wasn't changed in this stage.

How it was measured: instrumented copies of `ids.cc` and `run.cc` in a program outside the repository. Building with `/Ob2` instead of `/Ob1` changed little (234 against 252 ms).

| Op | Whole run | The op itself | Sorting |
|---|---|---|---|
| `attr.join`, equal lists of ids | 234 to 252 ms | 0.3 ms | 200 ms |
| `attr.join`, 100 parents, 11 columns | 157 ms | 22.5 ms | 97 ms |
| `filter` | 134 ms | 5.8 ms | 93 ms |
| `column.math`, two columns | 121 ms | 1.9 ms (stage 7) | 85 ms |
| `random.pick` | 95 ms | 7.8 ms | 59 ms |
| `column.math` with a number | 84 ms | 1.2 ms | 58 ms |

- **One sort of 100,000 ids takes about 28 ms.** The ids of a collection's rows are sorted twice: alone, and again together with the ids that its columns mention.
- **The rest of `attr.join`:** collecting the ids 17 ms, removing duplicates 8 ms, a map of the inputs' ids 15 ms, looking up 7 ms. Hashing the result, putting it into the cache and
  counting its bytes take about 0.02 ms together.
- **The facade with 1,000 walls,** first run, 172 ms: the ops themselves 9.5 ms, `OutputBook` 104 ms, entering and leaving groups 58 ms, which sorts as well. About 91 ms of it is sorting.

**Remedies**

| Remedy | State | Effect |
|---|---|---|
| 1. Sort with `std::sort` on plain pointers, not at all if the list is in order already, and only once: sort the mentioned ids alone and merge them in | Tried in the copy outside the repository. All hashes stay the same | `attr.join` 234 → 132 ms, `filter` 136 → 87, `random.pick` 94 → 63, `column.math` 84 → 58, the facade with 1,000 walls 168 → 119 |
| 2. Keep the sorted list with the shared list of ids, so that it is made once. An output with the rows of its input then sorts nothing. Compare the sorted lists side by side instead of filling a map | Not tried | By the numbers above, about 14 ms or less would be left of `column.math` with a number |

- Both change only `proc/`, and neither changes an id, a key, a hash or a text.
- Remedy 2 needs memory for the sorted list, up to 16 bytes for each id, and `TypeFns::bytes` has to count it.
- **Recommendation:** both, before the first plan that makes 100,000 rows. That is plan 8, or plan 5 if a building's faces become rows.

## Differences from the specification

- **None in the graph.** Its tables are built as they are written.
- **An opening also has the wall's columns** with the prefix `bay_wall_`. That follows from the two `attr.join`s.
- **An inserted wall is not complete at once.** `core.list.insert` makes an entry with key 0, the first use and 0 storeys. Each field is then set by an edit of its own, so it takes 5 undo steps.

## The tests that tests.md lists

All of them exist, for every stage. Three are narrower than their text:
- **"Hashes of every op":** `math.sub`, `math.div` and `choice.add` have no committed hash. Their results are tested by value.
- **"1,000 bodies of 8 vertices":** the test uses 200. `test_proc_cache --measure`, run by hand, has the case with 1,000.
- **Threads under the sanitizer** run only in CI.

## Not tested

- With gcc and cl, on Linux, or under a sanitizer.
- Remedy 2, and remedy 1 on anything but these ops and the facade.
- The hashes of the facade with 1,000 walls aren't committed.
