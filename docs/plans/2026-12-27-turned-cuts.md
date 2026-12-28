# Cutting the faces of a turned mesh as fast as before the turn

- **Status:** draft 2, after its [pressure test](#the-pressure-test), built.
- **Date:** 2026-12-27, written against `c9833b7`.
- **Follows:** [the plan for bands](2026-12-27-mesh-bands.md), whose [outcome](2026-12-27-mesh-bands/outcome-stage-2.md) names this as a slow case, and stage 2 of [bent faces](2026-12-27-bent-faces.md).

## The problem

- After a turn, the faces of a `double` mesh are flat only except for rounding (DEC-031). They carry a projection axis. Here they are called *inexact*.
- `ops::cut_bands` and `ops::triangulate` give the right result on such a mesh, but take up to 100 times as long as on the same mesh before the turn. Redo is just as slow.

## The cause, measured

Profiles of whole calls, sampled every 5 ms:

| Call on a turned mesh | `settle_faces` | Of that, `projected_third_vertices` itself | Triangulating faces |
|---|---|---|---|
| Triangles, plate with 10 × 10 round holes | 96 % | 52 % | 42 % |
| 32 bands, plate with 5 × 5 round holes | 84 % | 26 % | 55 % |

- **`Editor::settle_faces` runs after each cut.** For an inexact face it sorts the radial cycles of all edges of both halves again. That needs the triangles of both halves and of every face beside them, whole. So each cut costs as much as the face and its neighbors together.
- **`projected_third_vertices` is quadratic.** For each corner of a face it goes through all triangles of the face. `HalfPlanes` then looks each corner up in a list from its start.
- Before the turn, `settle_faces` only checks which coedge comes first at each edge, which is cheap.

## The change

1. **Two quadratic loops become linear** (`topo/radial.h`, `HalfPlanes`). One pass over the triangles finds the third point of every corner. The points and their order stay the same.
2. **Cycles can be sorted once, after many cuts.** The new `EditorOptions::cycles_at_commit` works together with `ValidateMode::OnCommit`, like `flat_at_commit`, and in an open transaction.
   - `split_face` and `connect_loops` then put both halves on a list (`topo/edit/pending_cycles.h`) instead of sorting their cycles. Everything else about a cut stays as it is. In particular the projection axis is still settled after each cut, because the next cut reads it.
   - A half of a face that is on the list goes on the list too, even if it is exactly flat itself, since it has some of its parent's edges.
   - `Editor::sort_cycles()` works off the list. The editor calls it before any primitive of another kind, and when a transaction commits, nested or not. All edges are sorted with one shared cache of triangles.
   - Every edge of the listed faces is written, even if its order stays, so that the validation at the commit covers at least the faces that it covered before.
   - A rollback restores the list to what it was at the savepoint.
   - A cut without `begin()` is a transaction of its own and sorts at once.
3. **The operators sort once, and start again if that fails.** `cut_bands` and `triangulate` make all cuts and then call `sort_cycles()`. If two faces lie at the same angle round an edge (`RadialTie`), they roll back and run again with a sort after each cut.
   So the refusal is that of the first cut that can't be sorted, with the same code, face and message as before. A refused call of this kind takes as long as it always did.
4. **Redo sorts when the first run did.** Each journal entry says whether its cut left its cycles for later.

## Why the results stay the same

- The order of a cycle depends only on the geometry of its faces and on their ids, not on the order it had before. So the last sort decides, and it sees the same faces.
- An edge of a piece never leaves the pieces of its source face. So the edges of the listed faces at the end include every edge that was sorted before.
- Between two cuts nothing in the editor and in the two operators reads the order of a cycle. What is read is which coedges an edge has, and that is kept up to date.

## What could break

| Risk | What is done |
|---|---|
| Code that reads cycles between two cuts | The option is off by default, and only these two operators set it |
| An error in the middle, nested transactions | The list is part of the savepoint |
| Another primitive between two cuts | It works off the list first |
| Float and quantized meshes, bent faces | They go through the same code, and are in the comparison below |
| A different refusal than before | The operators run again with a sort after each cut |
| A `RadialTie` that only exists for a moment, between two cuts | It is no longer found. See below |

**The one difference in the operators:** two faces that nearly lie on each other round one edge can seem to be at the same angle after some cut, and at different angles when all cuts are made.
The old code refused such a call. Now it succeeds, and its result is valid (`ValidateLevel::Global`).

- In 12,000 calls on meshes made for this, 884 ended with `RadialTie` before, and 883 now. Everything else that these calls wrote is the same to the byte.
- `test_passing_tie` in `test_edit_cut_cycles` has the mesh of the one call.

**For other users of the option,** a cut that can't be sorted is refused only by the next primitive of another kind or by the commit, which then rolls back all cuts. The option's comment says so.

## The pressure test

One reviewer got draft 1 and the code, and ran 40,000 random sequences of operators and other primitives, 40,000 calls on nearly tied sheets, and raw sequences of cuts in all coordinate types.

| Claim | Result |
|---|---|
| Accepted results of the operators are the same, also after undo and redo | Held |
| Without the option, each cut sorts as before | Held |
| Nothing reads the cycles' order between two cuts | Held (by reading) |
| The list survives savepoints and rollbacks | Held |
| The third points and their order are the same | Held (by reading) |
| The call that is now accepted is valid | Held |
| The list is worked off when an open transaction commits | **Broke** for a cut without `begin()`: the list stayed open, and the next edit of a hint stopped the program |
| Redo can always sort late | **Broke:** 16 of 12,000 invalid meshes, recorded with `ValidateMode::None`, could be cut and undone but not redone (`RadialTie`) |
| All other calls end the same to the byte | **Broke:** when both faces of a tie were cut, 7 of the 12,000 calls named the other face |
| Refusals keep their code | **Broke:** a later refusal, such as a wire in the way, hid an earlier `RadialTie` |
| The commit covers the same faces | **Broke**, without harm: edges are written that were not written before |

What changed because of it:

- A cut without `begin()` sorts at once.
- Redo sorts late only where the first run did. In draft 1 it always did.
- The operators run again after a `RadialTie`, so that the refusal is the old one. In draft 1 the commit's report was used, which names any piece at the edge.
- Tests for each of these, and for a tie that passes.

## How it is tested

- **Before the change,** a throwaway program wrote the complete results of 1,184 calls: saved bytes, all columns, ids, reports, and the state after undo and after redo.
  - The meshes are boxes, plates with square, round and touched holes, combs, 160 random prisms up to 10⁷ from the origin, blocks of rooms, thin wedges, bent boxes, faces with points and wires, and boxes in `float` and `Lattice`. Each is cut into bands, into triangles, and both.
  - After the change the same program writes the same 190 MB. A second one, for the 12,000 calls with nearly tied sheets, differs only in the one call above.
- **Permanent tests** (`test_edit_cut_cycles`):
  - the same result with the option and without it, for turned and unturned meshes, also after undo and redo;
  - a refusal after some cuts, and an inner transaction that is rolled back, with cycles still to sort;
  - another primitive between cuts;
  - a `RadialTie` found at the commit, and the operators' refusals, which name the face that they named before;
  - cuts without `begin()`;
  - the number of triangulated faces per cut, without a clock.

**Run on one machine,** with clang-cl: the new test, the short tests of the editor, bands, triangles and the radial cycles, and the commands that use them.
`test_ops_bands_long` and all other tests were left to CI.

## Times

Seconds for one call, in `double`, Release with clang-cl on Windows:

| Call | Not turned | Turned, before | Turned, now | Redo when turned, now |
|---|---|---|---|---|
| 32 bands, plate with 5 × 5 round holes | 0.45 | 5.3 | 0.87 | 0.14 |
| 32 bands, 10 × 10 round holes | 1.3 | 53 | 3.1 | 0.35 |
| 40 cuts, 20 × 20 diamond holes | 1.9 | 17 | 2.2 | 0.7 |
| 100 bands, 20 × 20 square holes | 5.3 | 263 | 9.5 | 1.2 |
| 1,000 bands, box | 8.2 | 29 | 20 | 1.6 |
| 50 bands, comb with 100 teeth | 9.7 | not measured | 44 | 3.8 |
| Triangles, 10 × 10 round holes | 1.05 | 90 | 3.2 | 1.0 |
| Triangles, 20 × 20 square holes | 0.9 | 37 | 3.0 | 0.9 |
| Triangles, 20 × 20 diamond holes | 0.85 | 41 | 2.6 | 0.85 |

- Plates with holes now take 1.1 to 3.5 times as long as the same mesh before the turn. The box and the comb with thousands of pieces in one plane take 2.4 and 4.5 times as long.
- **What is left** is the check for crossing faces at the commit, 67 to 91 % of these calls. Sorting the cycles is about 5 % at most.
  - Many pieces side by side in one plane that is flat except for rounding need exact arithmetic for most of their tests.
  - For triangles, an exactly flat face skips that check (`surface_kept`) and a turned one can't.
- **A comb is slow for another reason.** An outline with 400 teeth, not turned, cut 50 times into 66,436 pieces, takes 83 s. The profile has no single hot spot: about half is in the cuts (looking up ids in the index, updating free edges, recording old values) and 37 % is the check for crossing faces.
  It comes to 0.6, 0.8 and 1.3 ms for each piece with 100, 200 and 400 teeth. This change leaves it as it is.

## What isn't part of this

- **The check for crossing faces at the commit.** It is most of the time that is left, turned or not. On a turned mesh it needs exact arithmetic more often.
- **Other operators.** They make few cuts. They can set the option later.