# Stage 1: the op `merge`

- **Status:** built on 2026-12-29. [Stage 2](stage-2-forgedcc.md), forgedcc, is built too. The plan: [2026-12-29-merge-tables.md](../2026-12-29-merge-tables.md).
- **The permanent tests are written and compile, but were never run,** as the owner asked. All results below come from throwaway programs outside the repository.
- How to use the op: [Putting two tables together](../../design/procedural-assembly-copies.md#putting-two-tables-together).

## What was built

| What | Where |
|---|---|
| `merge` | `proc/nodes/place/merge.cc`, `add_merge` |
| The values of missing columns of placements | `proc/nodes/place/placement.cc`, next to the list of these columns |
| The kept graph: the line of masts with one join and one `wire.span` | `tests/data/proc/mast_line_merged.*`, and a copy in `kept/` as `mast-line-merged-1` |

`copy_of` is filled in by `merge` itself. The shared list of agreed columns doesn't have it, so no older op behaves differently.

**The permanent tests:**

| Test | What it has |
|---|---|
| `test_proc_merge` | Rows, ids, draw keys and each type of cell, splitting and merging, each filled column, the ops that take the result, every error, empty tables, groups of different depth, and the limits. `--times` measures |
| `test_shape_mast_wires` | The merged graph against `mast_line`, and a line with three kinds of mast. `--write DIR` writes the files of both graphs |
| `test_proc_kept_texts`, `test_shape_all_ops`, `test_dcc_proc_shapes` | Rows for the new op and the new kept text |

## What differs from the plan

The name, inputs, output and rules of the op are those of the plan. Some points were left open or are more than it asked for:

- **An agreed name with the wrong type is an error even if both tables have the same wrong type,** for example whole numbers in the `scale` of both. The plan has one row that says columns of the same type keep their values, and one that says another type is an error. The strict reading was chosen, because allowing it later breaks no saved graph.
- **The order of the checks** is: number of rows, ids, types, two kinds of parents, and missing columns last. So a graph with several faults gets the message for the first of these.
- **The kept graph has one more output, `arms`.** It merges the copied arms with one placed by hand, so that the kept text also has filled columns.
- **In the kept graph the next mast is still found once for each kind,** before the merge, because it shares its groups with `mast_line`.
- **The text of a run whose outputs are tables** moved from `test_proc_kept_texts.cc` to `tests/support/proc_tables_text.h`. A throwaway program could then calculate the new kept row with the same code.

## What was checked

| Check | Result |
|---|---|
| The 18 wires of the merged graph against those of `mast_line` | Equal to the last bit in ends, middle, radius, slot and all 33 points of the curves, with the same draw keys |
| Three kinds of mast, 12 lines with 583 wires | No wrong wire against a search over all pairs, and the same wires as with nine joins |
| Copied parts merged with parts from `place.at` | `copy_of` is empty for the second ones. `assembly.add` takes the table, and the copied parts keep the keys of their rows |
| `attr.join` by such a `copy_of` | Stops at a part that is no copy, and works after a filter with `column.has_ref` |
| The value of each filled column, and the ops that take the result | As the plan says, also with joints and poses |
| Splitting and merging again | The same rows, those that matched first, each with the same random number |
| Every error message, with and without `common_only` | As the plan says |
| Limits | Five rows pass a limit of five, and fail one of four. Texts of 254 MiB pass, and 258 MiB give an error |
| The merged graph's text read and written again | The same text and the same outputs |
| The older graphs: `barriers`, `building`, `buildings`, `facade`, `fence`, `house`, `joined_pole`, `mast_line`, `placement`, `power_line`, `road_side`, `small_site`, `terrain_road` | All outputs are as in their expected files |
| Nine older kept texts, among them `stand-1` and `hedge-1` | The hashes in `test_proc_kept_texts` |
| `all_ops.txt` | One line more, and it is what the table of ops describes |

- **The number of ops is about the same:** the merged graph runs 123 and `mast_line` 112. The 123 include those for the output `arms`, which `mast_line` doesn't have.
- **The wires have other ids than in `mast_line`,** and so have the prototypes that hold them, because another node makes them. The plan expected that.

### Deliberate mistakes

Eighteen mistakes were put into the op, one at a time. Each was noticed, and the code was restored afterwards.

| Mistake | Noticed by the merged mast line | Noticed by the small graphs |
|---|---|---|
| All rows get the draw key of the first | Yes | Yes |
| Rows of the second table come first | Yes | Yes |
| Values of the second table come first | Yes | Yes |
| `copy_of` isn't filled in | Yes | Yes |
| `scale` is filled with 0 | Yes | Yes |
| `mate` is filled with an empty text | Yes | Yes |
| Rows that are in both tables aren't looked for | No | Yes |
| That message names another row | No | Yes |
| Columns are filled in without frames too | No | Yes |
| An agreed name may have another type | No | Yes |
| `connector_of` and `attached_to` may meet | No | Yes |
| `common_only` is always on | No | Yes |
| The number of rows isn't checked | No | Yes |
| A message lists nine names | No | Yes |
| The hint for whole numbers and floats is missing | No | Yes |
| A missing `prototype` is left out without a message | No | Yes |
| The error is reported for the wrong input | No | Yes |
| Columns of an empty table don't count | No | Yes |

- **The program with the small graphs prints its results,** and its output was compared with that of the correct op. So the table shows what the throwaway programs notice. Nobody has shown the same for `test_proc_merge`.

## Times

Release, clang-cl, the op alone:

| Tables | 1,000 rows in each | 100,000 rows in each |
|---|---|---|
| One column | 0.29 ms | 22 ms |
| 17 columns | 0.35 ms | 59 ms |
| Frames, texts, and filled `scale` and `copy_of` | – | 70 ms |

## What wasn't checked

- **The permanent tests,** which nobody has run.
- **Other compilers.** Only clang-cl on Windows built the op. The expected hashes will show a difference in CI.
- **`terrain_road.large`,** because its samples aren't in the repository, and the kept texts `building-1` and `house-1`. Their graphs are the same files as those of `building` and `house`, which were run.
- **A picture.** That is part of stage 2.

## For stage 2

- **The graph for the script** can be `mast_line_merged`. Its assemblies are `masts`, `towers` and `wires`. In `mast_line` the wires are in the assemblies of the masts and towers.
- **The picture should stay the same,** because the curves of the wires are equal to the last bit. The ids of the wires and their faces change.
- **Script texts and guides** that describe four joins for two kinds of mast can use the [new steps](../../design/procedural-assembly-copies.md#two-kinds-of-mast-in-one-line).
- **A list of the ops** gets one more entry, `merge`.
