# Stage 2 outcome: `rowKey` and `copyRowKey` of a face

Built on 2026-12-28 for [the plan](../2026-12-29-clicked-rows.md), section 4 ("`Generators` and the block") and stage 2.

**The permanent tests were compiled and not run,** as the owner asked for no test runs. A throwaway program ran the same cases, from the same file. All results below are from it.

## What was built

- **`ubertopo.GeneratedFace` has `rowKey` and `copyRowKey`**, texts that can only be read. A click on the arm of a lamp gives `copyRowKey` = `l1`.
- **`GeneratedRowKeys`** (`dcc/proc/generated_row_keys.h`) has both keys by the id of the placement, and each different text once. `GeneratedOutput::row_keys` holds it, and `byteSize` counts it.
- **`Generators`** runs graphs with `RunOptions::copy_row_keys`. It makes the keys anew whenever it works out what a block shows, also if it reuses the mesh.
- **`shape::PlacedBody::row_key`** has the text in the column `key` of a part's row. The mesh doesn't get it.
- **Guide for hosts:** [The row of a part](../../design/procedural-generated-block.md#the-row-of-a-part).

## What differs from the plan

- **A change of `rowKey` is announced.** The plan says that a block doesn't count as changed if only a key changes. That is right for `copyRowKey` only.
  - A part's own key is in the output, and the block's version comes from a hash of the whole output. So the block gets a new version and a new mesh.
  - It was so before this stage. I left it, because the only cost is a picture that is drawn again, and leaving out one column would make two outputs with other content count as equal.
- **An empty key doesn't count as the first one.** If the first output has no key for a placement and the second one has, the second counts.
- **The rule "the first output counts" matters for `rowKey` only.** A placement has one `copyRowKey` in a run.
- **A new key in an author's list often changes more than the key.** The ids of the rows are made from it, and with them those of the parts. The parts are then new ones, and the block changes. Only an op that writes the column `key` later changes nothing else.

## Can a text be stale?

| Case | What happens |
|---|---|
| Between an edit and the `update` | The members give the old texts, like all that a `Stale` block shows |
| Undo and redo | They restore the graph and not the texts. The block is `Stale`, and the `update` makes the texts again |
| Undo and redo without an `update` between | The graph's text is the one that was run, so the old output is right |
| The mesh is reused, from this block or another | The texts are made from this run |
| A reference to a face that somebody kept | It looks into the block when it is read |
| After loading, and in a copied block | No faces before the first `update` |

## What the tests prove

`test_dcc_proc_generated_row_keys` reads the members by path, by the number of a face and by its key, for the first and the last face of each placement.

- **The fenced site:** 31 parts give their row: 3 buildings, 2 gate posts, 2 leaves, 6 lamps with 2 parts and 4 masts with 3. All others give none. What each has to say comes from the plan's tables and from the nearest lamp or mast, and not from the keys of a run.
  - With a block for each output and one that names none, and with bodies in the mesh and as copies.
  - After the gate moved, with an error in the masts and after its undo, with the lamps' keys changed, and after saving and loading.
- **Which key:** a table with its own key whose assembly is copied, copies of copies, empty keys, a column `key` with numbers, and none.
- **Two outputs** with one placement: with two keys, with one, and at two places.
- **Only a key changes:** same version, same mesh, new text, also through undo and redo. A key that many rows have is counted once.
- **Two graphs with one mesh** keep their own texts, also if a block changes from one to the other.
- **Wires** have none.

## Faults put in on purpose

One at a time, each undone afterwards.

| Fault | Found by the cases |
|---|---|
| The texts are kept with the shared mesh | Only a key, shared mesh, site |
| No texts if the mesh is reused | Which key, only a key, shared mesh, site |
| By the number of the body and not by the id | Two outputs |
| The last output counts | Two outputs |
| An empty key counts | Which key, two outputs, site |
| `byteSize` leaves the texts out | Only a key |
| The evaluator's option is off | All but wires and two outputs |
| The texts are lost if nothing changed | Only a key, shared mesh |
| The old texts stay if the version stays | Only a key, shared mesh, site |
| Wires have keys too | Wires |
| The two members are swapped | All |
| A key of a copy's row changes the version | Only a key, shared mesh, site |
| The ids aren't sorted | Which key, two outputs, wires, site |
| A text is stored once for each placement | Only a key |

- **The last one wasn't found at first,** so the test got a case for it.
- The site alone doesn't find the third and the fourth fault: none of its placements is in two outputs.

## Times

In `build/clang-cl-rel`, with other builds running on the computer. The program had a switch that turned off the option and the texts. Medians; the program ran twice, and the second run gave the same within 1.5 ms (2 ms for the first update).

| Update | Without | With |
|---|---|---|
| Fenced site, the first one, 6 blocks | 223 ms | 223 ms |
| Fenced site, the gate moves | 8.7 ms | 8.8 ms |
| 10,000 copied parts, only the key of their rows changes | 33.8 ms | 41.8 ms |
| 10,000 copied parts, a new mesh | 56.0 ms | 63.2 ms |

- **10,000 parts cost about 7 ms:** 2 ms in the run, and the rest for making the texts. Each part has both keys, with 5,000 different ones, which is close to the slowest case.
- With repeated bodies as copies the differences are the same.
- **Memory:** 0.55 MB of the block's 11.4 MB for the 10,000 parts, and 2.8 KB for all blocks of the site.
- If nothing changed, `update` doesn't come to this code.

## Not checked

- The permanent tests, and the whole test suite. The new test and all others that use blocks or `placed_mesh.h` were compiled with clang-cl. No other compiler was tried.
- Clicks in forgedcc. They come with stage 3.
