# Plan 8, stage 6b: less bookkeeping of ids

## Result

- **Another limit for the noise takes 179 ms instead of 637** on the tile of 2 km. The goal is 200 ms, and the plan stops above 500.
- The first run takes 1.10 s instead of 1.57 s. The facade with 1,000 walls takes 29 ms instead of 47.
- No hash, id, level, pair, draw key, cache key, error or kept text changed. The memory that the cache counts is the same.
- The plan didn't have this stage. It was added because stage 6 measured a time above the plan's limit.

## The problem

- A value keeps a book (`IdBook`) with the level of its ids, and with a **pair** for each id that a group completed: the group's node and the id inside the group.
- After each op, the evaluator collected the pairs again with a binary search for every row, and then sorted them. It did the same when a value entered or left a group.
- Most inner ids have no pair of their own. Finding that out took a whole search too.
- A profile of the change of the noise's limit, before this stage: about 366 ms for the books of the ops' outputs, 115 ms for entering and leaving groups, 58 ms for hashing. Searching for pairs was the largest part of the first two.

## What is built

| File, in `source/ubertopo/` | What it has |
|---|---|
| `proc/run/pair_lists.*` | New: collects the pairs for a list of ids from the books of all inputs |
| `proc/run/ids.cc` | Uses it for outputs, and for entering and leaving a group |
| `proc/value/datum.cc` | Hashes the levels 64 at a time. The bytes are the same, so the hash is too |
| `tests/test_proc_books.cc` | New test, 2 s |
| `tests/support/proc_listed.h` | The plain version of the rule, which was in `test_proc_ids.cc` |

How the pairs are collected:

- **Side by side.** The ids and the pairs are both sorted, so one pass through both finds the pairs of all ids.
- **Inner ids** aren't in that order. A small table of bits first says whether any pair can have the id. If so, the search starts near the place that the id's first bits suggest.
- **Marks instead of sorting.** Each pair that is needed gets a mark. The marked pairs are then copied in the order they already have.
- **Inputs that say the same** are read once: lists of pairs with the same ids, and inputs with the same list of ids and the same levels.

| Step | Another limit for the noise |
|---|---|
| Before | 637 ms |
| Pairs side by side, inner ids by their first bits, levels hashed together | 298 ms |
| The table of bits | 217 ms |
| Room reserved once, equal inputs read once | 181 ms |

## Ideas that weren't used

| Idea | Why not |
|---|---|
| An output shares the whole book of the input that has the same ids | The goal is reached without it. It is only right if all other inputs agree about levels and pairs, the book has no pair too many, and the depth is the same. The cache would also have to count a book once for several values |
| The same for the hash | It can't be taken over, since the value's content comes first in it |

- If a later stage needs more, sharing books is the next step.

## Memory

- Each value still has a book of its own, so the cache's count means what it meant before. The tests compare the counted bytes with those of the plain version.
- A book with a single level keeps it without a block of memory, as before.
- The table of bits and the marks exist only while the pairs are collected: 1 to 2 bytes and 1 byte for each pair.

## Times

Release, clang-cl. "Before" is the program of stage 6 on the same machine and day.

| Stand | Before | After | Outside the ops, before | After | Goal | Stop above |
|---|---|---|---|---|---|---|
| 2 km, first run | 1,569 ms | 1,104 ms | 705 ms | 177 ms | 2.5 s | 5 s |
| 2 km, another limit for the noise | 637 ms | **179 ms** | 564 ms | 100 ms | 0.2 s | 0.5 s |
| 2 km, another shape of the oaks | 129 ms | 58 ms | 105 ms | 33 ms | 0.3 s | 0.6 s |
| 600 m, first run | 139 ms | 111 ms | 50 ms | 21 ms | | |
| 600 m, another limit | 43 ms | 17 ms | 36 ms | 9 ms | | |
| 600 m, another shape | 15 ms | 11 ms | 8 ms | 4 ms | | |

| Memory on 2 km | Before | After |
|---|---|---|
| Values of the first run | 189.5 MB | 189.5 MB |
| New values with another limit | 188.9 MB | 188.9 MB |
| The cache after that | 511.7 MB | 511.7 MB |

- **The goal is reached with little to spare.** About 8 ms outside the ops remain for each of the 12 ops that run. Masks and queries of the next stages that run after the noise come on top.

| Facade with 1,000 walls | Before | After |
|---|---|---|
| First run | 46.8 ms | 29.2 ms |
| Nothing changed | 0.15 ms | 0.15 ms |
| Another seed | 26.3 ms | 13.9 ms |
| Another sill | 31.8 ms | 18.7 ms |
| Another module | 1.13 ms | 0.77 ms |
| The first wall wider | 36.5 ms | 25.7 ms |
| Memory of the cache | 6.9960 MB | 6.9960 MB |

With 4 walls all times are the same as before, within 4%.

Single ops with 100,000 rows, the whole run in ms. These ids come from no group, so little changes. Each number is the middle one of three, with the old and the new program in turn:

| Op | Before | After |
|---|---|---|
| `attr.join`, equal ids | 2.07 | 1.41 |
| `attr.join`, another order | 12.32 | 8.12 |
| `attr.join`, 100 parents | 27.93 | 27.67 |
| `filter`, equal ids | 15.12 | 14.34 |
| `filter`, another order | 23.70 | 20.04 |
| `column.math` with a number, equal ids, another order | 2.13, 2.89, 10.88 | 1.98, 2.70, 8.78 |
| `random.pick` | 9.35 | 9.37 |
| `place.at` | 49.38 | 48.74 |
| `place.connectors`, one and all three | 123.70, 331.46 | 117.51, 322.68 |
| `place.move`, and mirrored | 19.91, 24.04 | 19.86, 23.67 |

- The rows with another order differ mostly inside the op, which didn't change. They also vary by 30% between runs of one program, so that isn't a gain of this stage.

## Tests

- **`test_proc_books`** goes 400 random ways through ops and nested groups. After each step it compares the text of the book, the hash, the counted memory and the error with a plain version.
  - Outputs share the list of one or several inputs, or have some of their ids. Pairs form chains over several groups. Inputs have equal ids with other levels or pairs, and some books are wrong on purpose.
  - Two elements that would get one id are rare on these ways (5 times), so that case also has a test of its own.
  - Collecting pairs, and hashing around the limit of 64 levels, are tested alone as well.
- **`test_proc_ids`** has inputs with one list and other pairs, outputs that share an input's list, and longer chains.
- **Both tests also pass with the old code,** so they test the rule as it was.
- **The whole cache was compared** in `stand`, on both tiles, for four runs each: all keys, hashes, levels, pairs and counted bytes are the same before and after.
- **Ran and passed,** Release with clang-cl: the 113 tests and checks whose names begin with `test_proc_`, `test_shape_`, `test_terrain`, `test_road_place`, `test_dcc_proc` or `check_`, without those labelled `long`. They take 36 s.
- **One of them failed at first, but not because of this stage.** `test_dcc_proc_shapes` counts the ops that a host gets, and didn't know the nine that stage 5 and stage 6 added. Nobody had run it since. It knows them now.

## Faults put in on purpose

Each was taken out again.

| Fault | Found by |
|---|---|
| Chains of pairs aren't followed | Both tests |
| The table of bits has only the first input's pairs | Both |
| An id takes its pair from every input, not from the first one that has it | Both |
| All pairs of an input are taken over, also those that no id needs | Both |
| The search near the suggested place gives up too early | Both |
| Ids that the document has are left out | Both |
| An input is left out though it has other levels | Both |
| An input is left out though its depth is another one | First by **nothing**. `test_proc_ids` has the case now |
| Two pairs for one id stay after leaving a group | `test_proc_books` |
| Entering a group collects the pairs of the old ids | `test_proc_books` |
| An id changes back though another group completed it | `test_proc_books` |
| A book with one level gets a block of memory | `test_proc_books`, by the counted bytes |
| The last levels aren't hashed, or something is added after 64 of them | `test_proc_books` |
| Lists of pairs count as equal though their inner ids differ | **Nothing, as it isn't a fault:** the first list counts for each id anyway. The comparison is shorter now |

## What wasn't checked

- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those.
- The tests labelled `long`, and the rest of UberTopo's tests.
- forgedcc with this version.
- **Pairs that form a circle.** Only a book made by hand can have them. The old code never ended on them, and the new code ends. No test has them.
- **An id that a group completes, but that already has another pair.** The new pair counts. Ids are hashes, so only a book made by hand can have this.
