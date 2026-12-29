# Stage 1: the ops for wires between copies

- **Status:** built on 2026-12-29. [Stage 2](stage-2-forgedcc.md), forgedcc, came next. The plan: [2026-12-29-wires-between-copies.md](../2026-12-29-wires-between-copies.md).
- **The permanent tests are written and compile, but were never run,** as the owner asked. All results below come from throwaway programs outside the repository.
- How to use the ops: [Wires between copies](../../design/procedural-assembly-copies.md#wires-between-copies).

## What was built

| What | Where |
|---|---|
| `assembly.table` | `proc/nodes/place/assembly.cc`, `add_assembly_table` |
| `attr.join_equal`, the list type `column_pair` and its op `column_pair.add` | `proc/nodes/columns/join_equal.cc`, `add_join_equal` |
| The check of names and the copying of columns, which `attr.join` now shares with the new op | `proc/nodes/columns/column_call.cc` |
| The kept graph: a line with two kinds of posed masts and 18 wires | `tests/data/proc/mast_line.*`, and `kept/mast-line-1.*` |
| Pieces of graphs for the tests | `tests/support/proc_join_equal.h` and `proc_mast_line.h` |

- **Both add functions are called after `assembly.place`,** so no other op changes its place. `all_ops.txt` got four lines, and no line of it changed.
- **All ops are exact.** They only compare, hash and copy values.

**The permanent tests:**

| Test | What it has |
|---|---|
| `test_proc_assembly_table` | Rows and ids, the unknown name, and the keys of copies: in nested groups, copied again, and on parts made afterwards |
| `test_proc_join_equal` | Each type of column, `rest`, `ref`, `one_to_one`, empty refs and texts, every error, and 400 random joins against a search over all pairs |
| `test_shape_mast_wires` | Random lines, two kinds of mast, mirrored copies, stays, `out` to `in`, closed lines, and the kept graph. `--write DIR` writes the graph's files, and `--times` measures |
| `test_proc_kept_texts`, `test_shape_all_ops`, `test_dcc_proc_shapes` | Rows for the new ops and the new kept text |

## What differs from the plan

Names, inputs, outputs and meaning of the ops are those of the plan. It left these points open:

- **`ref` can't have the name of a column that is there already,** or of a joined one. That is an error.
- **The name for `ref` shouldn't start with `to_`** if the rows go to `wire.span`, which leaves out such columns. The guide says so.
- **The error for an unknown table lists at most 20 names,** and then how many more there are.

## What was checked

| Check | Result |
|---|---|
| 80 random lines with random masts, poses, mirrored copies and one or two kinds, open and closed | 2,242 wires. Both ends of each are at the right connectors, at most 0.08 mm off. None is missing |
| 80 more, made with the pieces that the permanent tests use | 2,316 wires, all right |
| Each of these graphs run again from the cache, and with an empty one | The same results |
| 400 random joins against a search over all pairs | No difference: 249 rows matched, 3,290 without a partner, and 147 errors, 22 of them by `one_to_one` |
| 60 joins on stations against another such search | No difference |
| Each error, empty refs and texts, `ref`, `rest` | As the plan says |
| The keys of copies after `assembly.table`, also in nested groups and copied again | They stay. Parts made afterwards have none |
| The kept graph | 18 wires wanted, and 18 are there |
| The older kept texts and nine graphs that aren't kept, before and after | The same hashes and the same number of cached results |

- **The files of the kept graph** were written by a throwaway program with the function that `test_shape_mast_wires --write` uses. The row in `test_proc_kept_texts` came from one with that test's own code, so it is what `--describe` prints.

**Thirteen deliberate mistakes in the ops,** one at a time. All were noticed, and taken out again:

- Empty texts fit each other. Empty refs do.
- Two partners are no error. `one_to_one` does nothing. The message names the wrong row.
- The partner is the next row. `ref` names the row itself. `rest` has the rows of `match`.
- Flags aren't compared. Only the first column counts. `other` is ignored.
- `assembly.table` gives the first table. It gives a copy of the table in place of the table itself.

The random lines of masts alone notice only five of them. The two mistakes with empty values show only in the small graphs and the random joins.

## Times

Release, clang-cl, the op alone:

| Op | 1,200 rows | 40,000 rows |
|---|---|---|
| `attr.join_equal`, two columns | 1.5 to 1.6 ms | 52 to 57 ms |
| `attr.join` | 0.1 ms | 4 to 5 ms |
| `assembly.table` | under 0.01 ms | under 0.01 ms |

- **`one_to_one`** makes no difference that can be measured.
- While other programs were running, 40,000 rows took up to 116 ms.

## What wasn't checked

- **The permanent tests,** which nobody has run.
- **Other compilers.** Only clang-cl on Windows built the ops. The files with expected hashes will show a difference in CI.
- **`stand` and `small_site`** couldn't be compared from their graphs, because they need grids from outside. Their kept versions were.
- **A picture.** Nobody has looked at the wires. That is part of stage 2.

## For stage 2

- The graph for a test by script can be `mast_line`.
- A lamp or wire that is made after the copying has no `copyRowKey`. The guide shows [how a graph gives it a `rowKey`](../../design/procedural-assembly-copies.md#a-key-for-parts-that-are-made-afterwards).
