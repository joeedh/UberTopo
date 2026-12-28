# Procedural plan 8, a vegetation stand: outcome

- **Status:** stage 1 of 10 is built (2026-12-27).
- The plan is [2026-12-27-vegetation-stand.md](2026-12-27-vegetation-stand.md).

## Stage 1: faster ids

### Result

- `column.math` with a number takes 2.2 ms for 100,000 rows instead of 62. The limit in the plan is 10 ms.
- No committed hash, id, key or text changed, so the plan's stop rule doesn't apply. The random tests compare more of them.
- Memory: a table whose ids are hashes takes up to 16 bytes more for each id. The levels and pairs of ids take less than before.

### What is built

- **A list of ids keeps its order** (`IdArray` in `proc/nodes/columns/collection.h`).
  - It sorts its ids once, when it is made, and never changes afterwards. `bytes()` counts the sorted list from the start, so the size that the cache asks for can't become wrong later.
  - A list that is in order already has no second one.
  - Draw keys are never compared, so they aren't sorted. `make_draw_keys` makes them.
- **A type can give whole lists** (`IdList::Ready` in `proc/value/object.h`) beside single ids. Tables, columns and the points of shapes do. Bodies still give their ids one by one.
- **`SortedIds`** (`proc/run/sorted_ids.h`) holds the ids of a value in order. They are its own, or a list that the value keeps.
- **`OutputBook`** (`proc/run/ids.h`) goes through the sorted ids of an output and of all inputs side by side. There is no map any more. Leaving and entering a group, and the check of a saved state, use the same lists.
- **What an op made is sorted once.** If the output's list has the same ids in the same order as the op made them, its sorted list serves for both.
- **Sorting is faster** (`proc/value/sort_ids.h`). Ids are hashes, so their first bits divide them into groups of 8 to 16, and each group is sorted alone. For 100,000 random ids that takes 5 ms instead of 18.

### What differs from the plan and the experiment

| Experiment | Now | Why |
|---|---|---|
| Sorts when somebody first asks, into `mutable` members | Sorts when the list is made | Safe if an op reads a list from several threads, and the size is right at once |
| Didn't count the sorted lists, so five checks in `test_proc_coll_types` failed | Counts them | Those five checks pass without a change |
| Sorted what the op made and what it gave | Sorts once | As the plan asks |

- **Threads:** nothing reads a value from several threads today. A run uses one thread, and `dcc/` works on the document's thread. An op may use more inside, which is why the lists don't change.
- **Not in the plan:** sorting by groups, and books without spare room (below).

### Times

Whole run of one op in ms, 100,000 rows. clang-cl, RelWithDebInfo, medians of five runs, before and after on the same machine.

| Op | Before | After | The op itself, after | Experiment (plan, section 3) |
|---|---|---|---|---|
| `attr.join`, equal ids | 133 | 1.9 | 0.3 | 1.9 |
| `attr.join`, ids in another order | 137 | 9.1 | 7.0 | |
| `attr.join`, 100 parents, 11 columns | 96 | 26 | 22 | 27 |
| `filter`, half of the rows | 90 | 14 | 11 | 27 |
| `column.math` with a number | 62 | 2.2 | 1.4 | 2.7 |
| `column.math`, equal ids | 92 | 2.8 | 2.0 | |
| `random.pick` | 68 | 8.8 | 8.1 | 9.1 |
| `place.at` | 157 | 52 | 47 | 91 |
| `place.move` | 122 | 20 | 19 | 20 |
| `place.connectors`, one each | 255 | 125 | 114 | |
| `place.connectors`, three each | 618 | 326 | 308 | |
| `place.mate` | 319 | 100 | 82 | |
| `place.turn` | 127 | 22 | 20 | |
| `place.offset` | 144 | 14 | 12 | |

- An op that makes a table now sorts its ids itself. So the op's own time grew where it gives new rows: `place.at` from 39 to 47 ms, `filter` from 6 to 11. The whole run is shorter everywhere.
- `place.mate`, `place.turn` and `place.offset` were measured before the last change, which only affects books.

444,000 rows, medians of three runs:

| Op | Experiment | Now |
|---|---|---|
| `attr.join`, equal ids | 11 | 10 |
| `attr.join`, 100 parents, 11 columns | 128 | 126 |
| `filter`, half of the rows | 129 | 69 |
| `column.math` with a number | 8.9 | 9.7 |
| `random.pick` | 43 | 44 |
| `place.at` | 446 | 246 |
| `place.move` | 89 | 98 |

- The facade with 1,000 walls (Release): the first run takes 48 ms instead of 108, and another seed 26 instead of 45. With 4 walls nothing changes, 1 ms.
- **What is left is the ops' own work.** The largest is `place.connectors`: about 1 µs for each connector, for two hashes, a frame and five columns.
- **Tried without a gain:** leaving out ids that follow an equal one before sorting. It was taken out again.

### Memory

- 5,000 rows from `series` take 281 kB instead of 201, and a joined table of 5,000 rows 1,107 kB instead of 1,027.
- Every list has 48 bytes more, also a short one.
- The sorted list of a column of references has each id once, so it is short if many rows name the same parent.
- **A graph near `RunLimits::max_bytes` can now go over it,** as its tables count for more.
- **Found on the way:** the estimate for the facade with 1,000 walls was 11% too high at first. Sorting by groups leaves the pairs of ids without spare room, and the estimate assumed some. Levels and pairs are now contracted and counted exactly. That facade takes 7.0 MB instead of 7.5, although the sorted lists are in it.

### Tests

- **New: `test_proc_ids`.** Values give their ids one by one, as one list, as several, or mixed. Each case has to end the same in all four ways, and as a plain version of the rule with a map says.
  - By name: two elements with one id, an element without an id, an id that the op neither got nor made, two levels, the level -1 of the document, chains of pairs, inputs that share ids or whole objects, broken inputs, several outputs.
  - 4,000 random cases, and 300 values that leave a group and enter it again.
  - The lists themselves, their sizes against the allocator, and sorting against `std::multiset`.
- **Expectations about memory that changed.** No others did.

| Test | Now expects | Why that is right |
|---|---|---|
| `test_proc_parts`, two checks | 16 bytes more for each row | The rows' ids are hashes, so the list has a sorted one |
| `test_proc_prototypes` | At most 2,100 bytes for a table with one row, not 2,000 | It takes 2,035, as each of its lists has 48 bytes more |
| `test_proc_cache` | 24 bytes for each level that a book lists, without spare room | Books are contracted |

- `test_proc_facade` now also checks the size with 1,000 walls, and within 2% instead of 25%.
- **Results:** 103 test programs or checks that run graphs, of `test_proc_*`, `test_shape_*`, `test_terrain*`, `test_dcc_proc*` and `check_*`, pass in the Release build with clang-cl.

### Faults put in on purpose

Each made at least one test fail, and was taken out again.

| Fault | Found by |
|---|---|
| Two levels aren't an error | `test_proc_ids` |
| Of two levels the greater one counts | `test_proc_ids` |
| The document's level counts against the graph's | `test_proc_ids` |
| The sorted list isn't counted | `test_proc_ids`, `test_proc_coll_types`, `test_proc_parts` |
| A list in order gets a second one too | `test_proc_ids` |
| Lists of mentioned ids are forgotten | `test_proc_ids`, `test_proc_coll_types` |
| Only the first list of elements is read | `test_proc_ids` |
| Single ids beside a list are forgotten | `test_proc_ids` |
| References in a column are forgotten | `test_proc_coll_types` |
| The document's ids are forgotten | `test_proc_ids` |
| An input with the same list as the one before is left out, though its levels differ | `test_proc_ids` |
| Any list of the right length counts as what the op made | `test_proc_ids` |
| The output whose sorted list is borrowed can go | `test_proc_ids` |
| Pairs come only from the last input | `test_proc_ids` |
| The groups aren't sorted inside | `test_proc_ids`, `test_proc_coll_types`, `test_proc_parts` |
| A list with an id twice is given as if it were good | `test_proc_ids` |
| The null id counts as mentioned | `test_proc_ids`, `test_proc_coll_types` |
| Pairs are counted with spare room, or keep it | `test_proc_facade` |

### An old rule that looks odd

- An id that comes in with two levels of the graph, and then with the document's level -1, is accepted with the level -1. A further input with a level of the graph then sets that level.
- No correct graph has this, and it was so before. It is kept as it was, and `test_proc_ids` has the case. An error would be more consistent.

### What wasn't checked

- Debug builds, gcc and cl, Linux, and the sanitizers. Only CI runs those.
- The tests with the label `long`, and the rest of UberTopo's tests, which don't use `proc/`.
- Anything in forgedcc.
- Graphs near the limit of memory in real use.
