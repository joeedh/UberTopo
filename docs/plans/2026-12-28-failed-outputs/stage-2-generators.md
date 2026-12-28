# Stage 2 outcome: one run for all blocks of a graph, and errors only where they matter

Built on 2026-12-28 for [the plan](../2026-12-28-failed-outputs.md), section 4 and stage 2. The guide is [procedural-generated-block.md](../../design/procedural-generated-block.md#errors).

## What was built

In `source/ubertopo/dcc/proc/`:

- **One run:** `Generators::update` runs a graph once for all blocks with the same graph text and the same values text, with `each_output`. The results are dropped when the update ends.
- **Which blocks fail:** one that names an output, only by the error of that output. One without a name, by the first error in an output that can be drawn. Errors of the run come before tables that can't be drawn, and a name that no output has comes before both.
- **The member `outputs`** also lists a failed output if its type can be drawn.
- **Errors that no block shows:** `Vector<UnshownError> generated_unshown_errors(const coredcc::Library &lib)` in `generated_block.h`. An entry has the graph, the names of its outputs with this error, and the error.
- No saved file, kept text, hash, id or line of an op changed. `proc/run/` wasn't changed.

## How the errors that no block shows stay right

- **Each block keeps all failed outputs of its graph,** with their errors, in the state that isn't saved.
- **The list is made from the live blocks when somebody asks.** So a deleted block, or one that starts to show the output, needs nothing special.
- **A graph with a failed output is run again whenever the document has changed,** also if no text did. Blocks that are `Failed` had this rule before. It is needed because an error names a group and a node, and the group can be another one with the same text. The cache has most of the results.
- After a file is loaded the list is empty until the first `update`, as the blocks are.

This was simpler than keeping a second state for each graph, which would have to be told of deleted blocks, undo and loading.

## What differs from the plan

- **Two graphs with the same texts share a run only if it has no error.** The plan shares by the texts alone. But the message of an error can have the name of a graph in it ("input width is from parts/22"), and names aren't in the texts. A run with an error is shared only by blocks that name the same graph, and only until the document changes.
- **`UnshownError` has a list of output names, not one.** One error can end several outputs, and it should be there once.
- **An error is listed once for the whole document,** also if two graphs use the group that it is in. It isn't listed if a block of either graph reports it.
- **A block without an output name reports only its first error.** Other errors in outputs that it shows aren't in the list, because a block shows these outputs.

## What the tests prove

- **`test_dcc_proc_site_errors`:** the ten rows of the plan's section 3 for the fenced site.
  - The right blocks are `Failed`, with the place and the text of the error, and the others stay.
  - After a repair and after undo, every block has the result from before the error.
  - The versions of blocks that stayed are the same, except after the road's error.
  - One run for six blocks, and none if the check before the run refuses the graph.
- **`test_dcc_proc_failed_outputs`:** a small graph with five outputs.
  - Blocks with a name, without one and with a wrong one; an output that can't be drawn; a table that can't be drawn. Each together with an error in another output.
  - What shares a run and what doesn't: two graphs, two sets of values, equal texts with and without an error, and a document that changes during an update.
  - The list of errors that no block shows: updates without a changed text, a renamed group, another group with the same text, undo, redo, a block that starts to show the output, a deleted block, a repaired error, a loaded file, a second `Generators`, and several errors at once.
  - A feedback write that fails: no block is `Failed`.
- **`test_dcc_proc_site`:** a gate at 120 degrees empties one block, not all six.

## Faults put in on purpose

All 16 are found now. Each was put in alone and removed again. F is `test_dcc_proc_failed_outputs`, S is `test_dcc_proc_site_errors`, G is `test_dcc_proc_generated`.

| Fault | Found by |
|---|---|
| No run is shared | F, S |
| A run is shared although the values differ | F |
| Graphs with the same texts share errors | F |
| Results are kept after the update | F, S, G |
| A run with an error is shared after the document has changed | F, after a new test |
| A table that can't be drawn comes before an error of the run | F |
| Every block gets the error of the first failed output | F, S |
| Errors are not looked for again if no text changed | F |
| Errors are lost if no text changed | F |
| A failed output is missing in `outputs` | F, S |
| `each_output` is off | F, S |
| A block without a name ignores failed outputs | F, S, G |
| A block without a name fails by an output that can't be drawn | F |
| The list has errors that a block reports | F |
| The list has an error once for each output | F |
| The list looks only at the first block of a graph | F, after a better test |

- **Two faults weren't found at first,** those with a remark in the last column:
  - For the run that is shared after a change, a test now renames the graph while an update is under way.
  - For the first block of a graph, the test now tries two orders. A document doesn't list its blocks in the order in which they were made.
- **Errors shared by graphs with the same texts** were at first found only by the number of runs. Now the message in the test has the name of the graph, and is wrong with this fault.

## Times

Medians of 15 updates of the fenced site with six blocks, RelWithDebInfo with clang-cl. Before is stage 1. Both programs ran in turn, two rounds each, with other programs running on the computer.

| Edit | Before | After |
|---|---|---|
| Gate, no error | 21.5 and 21.9 ms | 8.3 and 8.4 ms |
| Gate too far | 9.6 and 12.8 ms | 5.3 and 4.4 ms |
| Camera too far | 17.9 and 19.3 ms | 6.3 and 6.3 ms |
| Building wider, no error | 31.0 and 35.0 ms | 16.7 and 17.0 ms |
| First update | 221 and 245 ms | 219 and 219 ms |
| Another object renamed, no error in the graph | 0.9 ms | 0.8 ms |
| Another object renamed, the gate too far | 9.1 and 9.5 ms | 3.8 and 3.2 ms |
| Another object renamed, a camera too far | 15.9 and 17.5 ms | 3.7 and 3.9 ms |

- The finished build gave 9.4 to 10.0, 5.6 to 5.7, 6.5 to 6.6 and 17.6 to 18.2 ms for the first four rows, without a run of the old one beside it.
- One run of the old program on a quieter computer gave 11.5, 5.0, 9.2 and 16.1 ms for them. So part of the gain in the table can come from the load.
- To repeat it: `test_dcc_proc_site_errors --times`.

## What was not checked

- **The full test suite didn't run,** neither here nor on CI. The owner asked for that. Only the 24 tests that use `Generators` ran, and all passed. Those of `proc/run` and of the ops didn't, because nothing there changed.
- `dcc/` with MSVC. It was built here with clang-cl only. UberTopo's CI builds and tests it with gcc, which passed for the code (not yet for the later test changes).
- Debug builds and sanitizers.
- How much memory the results of all graphs of a document take until the update ends.
- forgedcc with these changes. That is stage 3.

## For stage 3

- forgedcc's `generatedWarnings` looks only at objects of the active scene that aren't hidden. `generated_unshown_errors` looks at all blocks of the document. So an error can be in neither, if only a hidden object shows the output.
- Call `generated_unshown_errors` after `update`.
