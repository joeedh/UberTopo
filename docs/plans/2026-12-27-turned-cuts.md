# Cutting the faces of a turned mesh as fast as before the turn

- **Status:** draft 1, before its pressure test.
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
2. **An operator can have the cycles sorted once.** The new `EditorOptions::cycles_at_commit` works only together with `ValidateMode::OnCommit`, like `flat_at_commit`. `cut_bands` and `triangulate` set it.
   - `split_face` and `connect_loops` then put both halves on a list instead of sorting their cycles. Everything else about a cut stays as it is. In particular the projection axis is still settled after each cut, because the next cut reads it.
   - A half of a face that is on the list goes on the list too, even if it is exactly flat itself, since it has some of its parent's edges.
   - The list is worked off before any primitive of another kind, and when an open transaction commits, nested or not. All its edges are sorted with one shared cache of triangles.
   - Every edge of the listed faces is written, even if its order stays, so that the validation at the commit covers the same faces as before.
   - If two faces lie at the same angle round an edge (`RadialTie`), the report names the listed face. The operators already translate a piece into the face it was cut from.
   - A rollback restores the list to what it was at the savepoint.
3. **Redo always works like this,** whatever the option was, because nobody reads the complex between two replayed operations.

## Why the results stay the same

- The order of a cycle depends only on the geometry of its faces and on their ids, not on the order it had before. So the last sort decides, and it sees the same faces.
- An edge of a piece never leaves the pieces of its source face. So the edges of the listed faces at the end include every edge that was sorted before.
- Between two cuts nothing in the editor and in the two operators reads the order of a cycle. What is read is which coedges an edge has, and that is kept up to date.

## What could break

| Risk | What is planned |
|---|---|
| Code that reads cycles between two cuts | The option is off by default, and only these two operators set it |
| An error in the middle, nested transactions | The list is part of the savepoint |
| Another primitive between two cuts | It works off the list first |
| Float and quantized meshes, bent faces | They go through the same code, and are in the comparison below |
| A `RadialTie` that only exists for a moment, between two cuts | It is no longer found. See below |

**The one difference:** two faces that nearly lie on each other round one edge can seem to be at the same angle after some cut, and at different angles when all cuts are made.
The old code refused such a call, although its result is valid. Now it succeeds. In 12,000 calls on meshes made for this, 884 ended with `RadialTie` before, and 883 now. The other 11,999 results were the same to the byte.

## How it is tested

- **Before the change,** a throwaway program wrote the complete results of 1,184 calls: saved bytes, all columns, ids, reports, and the state after undo and after redo.
  - The meshes are boxes, plates with square, round and touched holes, combs, 160 random prisms up to 10⁷ from the origin, blocks of rooms, thin wedges, bent boxes, faces with points and wires, and boxes in `float` and `Lattice`. Each is cut into bands, into triangles, and both.
  - The same program has to write the same bytes after the change.
- **Permanent tests:**
  - the same result with the option and without it, for turned and unturned meshes, also after undo and redo;
  - a refusal after some cuts, and an inner transaction that is rolled back, with cycles still to sort;
  - another primitive between cuts;
  - a `RadialTie` found at the commit, which names the face;
  - the number of triangulated faces per cut, without a clock.

## What isn't part of this

- **The check for crossing faces at the commit.** It is most of the time that is left, turned or not. On a turned mesh it needs exact arithmetic more often.
- **Other operators.** They make few cuts. They can set the option later.
