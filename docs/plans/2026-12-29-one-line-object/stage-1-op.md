# Stage 1: the op `assembly.merge`

- **Status:** built on 2026-12-30. [Stage 2](stage-2-forgedcc.md), forgedcc, is built too. The plan: [2026-12-29-one-line-object.md](../2026-12-29-one-line-object.md).
- **The permanent tests are written and compile, but were never run,** as the owner asked. All results below come from throwaway programs.
- How to use it: [The whole line as one object](../../design/procedural-assembly-copies.md#the-whole-line-as-one-object).

## What was built

| What | Where |
|---|---|
| `assembly.merge` | `proc/nodes/place/assembly.cc`, `add_assembly_merge` |
| Its tests | `test_proc_assembly_merge` |
| A graph with the whole line in one assembly, with materials | `tests/data/proc/mast_line_one.*`, and a copy in `kept/` as `mast-line-one-1` |
| Its tests | `test_one_assembly` in `test_shape_mast_wires`, and a row in `test_proc_kept_texts` |

## What the pressure test of the op changed

A fresh agent tested the first version on 2026-12-30.

- **Tables had no limit.** An assembly with one empty table, merged with itself 17 times, took 14.6 s, and each further time took four to five times as long. Now there are the two limits of the plan, and names are looked up in a sorted list. The same graph stops at the 13th time, after 21 ms.
- **An assembly merged with itself** got an error about names first, and about ids once a prefix was set. Now ids are checked first.
- **Two messages** didn't say what to do, and one showed a name that the user had never seen. They were written anew.
- **For the guide:** random numbers after `body.realize`, tables that are stored twice, the space at the end of a prefix, and the order for three assemblies.
- **Kept as it was:** a prefix for `second` only, and an error for equal names.

## What was checked on the final version

| Check | Result |
|---|---|
| The result against `assembly.table` and `assembly.add` | The same hash, and the tables are the same values in memory |
| All parts of `mast_line_one` against `mast_line_merged` | The same places. Arms, insulators and wires have other ids, because the nodes for the materials changed the numbers of the nodes |
| The line of `mast_line_merged`, merged without materials | All 7 tables equal, with all 60 rows and their keys |
| Copies of a merged assembly, nested groups, a group that runs for each row | Keys and parents are right |
| A part attached across both assemblies | Its parent is found |
| Tables without rows, assemblies without tables, a failed input, `switch.assembly` | As expected |
| 4,096 tables, and one doubling more; names at the limit and one byte longer | The first ones pass, the others give the errors of the guide |
| `mast_line` and `mast_line_merged` | The same bytes as before |
| `all_ops.txt` | One line more, and it is what the table of ops describes |

## What wasn't checked

- **The permanent tests,** which nobody has run.
- **Other compilers.** Only clang-cl on Windows built the op.
- **Reading a saved assembly back,** and the command `ubertopo.generated.overlaps` in a document. The comparison behind it was run.
- **A picture.** That is part of stage 2.

## For stage 2

- **The graph** can be `mast_line_one`. Its outputs are `places`, `line` and `free ends`.
- **Materials:** `steel` for the masts, `red steel` for the towers, and `wire`.
- **Check in the picture** that the wires have the material `wire`. They also inherit the column `material` of the insulators.
