# Outcome of stage 2: splitting faces

- **The plan:** [2026-12-27-bent-faces.md](../2026-12-27-bent-faces.md).
- **Built:** 2026-12-27.
- **Where:** the operator is `ops/triangulate.h` with `ops/diagonals.h`, the command `dcc/complex_triangulate.h`, and the option `dcc/complex_positions.h`.
- **How it was measured:** RelWithDebInfo builds with clang-cl on Windows, in `double`.

## What works now

- **`ubertopo.complex.triangulate`** splits faces into triangles, all or nothing, in one undo step.
  - Triangles are left alone. A second call does nothing, and since 2026-12-28 it adds no undo step.
  - `faceIds` lists the new triangles, and `sourceIds` the face that each one came from.
- **`ubertopo.complex.setPositions` with `split`** splits only the faces that the move would bend, and then moves the corners, in one undo step. If nothing would bend, it does exactly what the plain move does.
- **The messages** name both. See [Messages](#messages).

## Volumes

Volume divided by the right one, twisted by 45°. These are the plan's numbers, and a permanent test checks them for the box and the plates.

| Shape | 1 band | 4 | 16 | 64 |
|---|---|---|---|---|
| Box, and plates 1, 0.2 and 0.05 thick, with the base turned by 0° or 30° | 0.9024 | 0.9936 | 0.9996 | 1.0000 |
| Five-sided bar | 0.8681 | 0.9841 | 0.9972 | 0.9994 |
| Three-sided bar | 0.7663 | 0.9560 | 0.9902 | 0.9976 |
| Star | 0.9538 | 1.0078 | 1.0032 | 1.0009 |
| T beam, 0.5 thick | refused | 0.9519 | 0.9891 | 0.9974 |

- **The T beam turns either way.** With all diagonals the other way round it has 1.0353 with 4 bands and 1.0101 with 16. Which of the two comes out depends on how the beam is turned.
- **The two sides of a plate match:** none of 1,296 squares of turned plates had different diagonals.
- **A bent face keeps its shape when it is split:** the volume of boxes with randomly moved corners changed by less than 1e-10.

## Better diagonals for lopsided shapes: tried and left out

The call that splits and moves knows where the corners end up. Three rules used that. None was good enough, so the call uses the same diagonals as the command.

**1. Balanced.** After the move, each square's two diagonals enclose slightly different volumes. This rule turns diagonals round until the differences of the whole mesh cancel, starting with the largest.

| Shape, twisted by 45° | Bands | The plan's rule | Balanced |
|---|---|---|---|
| T beam, 0.5 thick | 4 | 0.9519 | 0.9887 |
| | 16 | 0.9891 | 0.9996 |
| T beam, 0.1 thick | 16 | 0.9562 | 0.9977 |
| Star | 1 | 0.9538 | crosses itself |
| | 4 | 1.0078 | 0.9936 |
| | 16 | 1.0032 | 0.9996 |
| Three-sided bar | 4 | 0.9560 | 0.9936 |
| | 16 | 0.9902 | 0.9996 |
| Box and thin plates | any | | the same |

- **It refuses moves that work today.** In 400 random thin-walled shapes (T, L, U and star, 2 to 32 bands, twisted by 15° to 90°) the plan's rule was refused 26 times and this one 61 times. It failed in 35 shapes
  where the plan's rule worked, and never the other way round. It cuts the two sides of a thin wall in different ways, and they then cross.
- **It doesn't help the lopsided roof,** which was the reason to try it. A 4 × 4 roof with one corner raised gives 0.963 or 1.037, and there is no second square to cancel that. A sagging 8 × 8 roof stayed at 1.043, 1.011, 1.003 and 1.001
  with 2 × 2, 4 × 4, 8 × 8 and 16 × 16 squares.
- **A face's diagonal would depend on the whole mesh,** so the same corner moves could give another shape after an unrelated edit.
- Where both worked, its mean error was smaller: 1.0 % against 1.8 %.

**2. The shorter diagonal after the move.** A plate 0.05 thick got 10.3, 3.6, 1.65 and 1.16 times the right volume with 1, 4, 16 and 64 bands. The longer diagonal is worse: the plate crosses itself.

**3. Alternating from band to band** gave 0.9936 with 4 bands for every shape, but the split would have to know what the bands are. The plan already found that it breaks thin plates.

**More bands do the same,** and safely: with 16 bands every shape in the first table is within 1.1 %.

## Times

A plate of 100 × 100 squares, 20,400 faces with four corners each. "Turned" is flat except for rounding. The best of four runs, with the grid that chooses its cell size again after many edits ([plan](../2026-12-23-face-grid-levels.md)).

| What | Exactly flat | Turned |
|---|---|---|
| Split | 3.6 s | 6.4 s |
| Then move every corner | 7.6 s | 6.8 s |
| Split and move in one call | 9.6 s | 9.8 s |
| Undo the split | 0.15 s | 0.15 s |
| Redo the split | 3.0 s | 3.7 s |

- **The aim was under 4 s** for exactly flat faces, and it is met. The trial took 15.9 s. While other programs were busy on the same machine, single runs took up to 6.6 s.
- **What is left is the cutting itself,** about 0.15 ms a cut. The redo takes 3.0 s and checks nothing. A faster split would need a faster `split_face`.
- **A face with very many corners** is no longer slow. A flat bar whose two ends have 1,000 corners each takes 0.5 s, and with 4,000 corners 2.8 s, its sides included. In the trial, one face of that kind took 7.5 s and 124 s.

### Faces with many holes

The first version ended the process with a stack overflow on such faces, from about 100 round holes on Windows ([debugging guide](../../debugging/topology.md#splitting-a-face-with-many-holes-ends-the-process)). "Before" is that version, run with a stack of 256 MB instead of 1 MB.

| One flat face | Corners | Before | Now |
|---|---|---|---|
| 10 × 10 round holes with 24 corners each | 2,404 | 1.9 s | 0.35 s |
| 20 × 20 of them | 9,604 | 38 s | 1.5 s |
| 20 × 20 of them, staggered | 9,604 | 50 s | 1.5 s |
| 40 × 40 of them | 38,404 | not measured | 6.7 s |
| 20 × 20 square holes | 1,604 | 3.2 s | 0.31 s |
| 40 × 40 square holes | 6,404 | 71 s | 1.5 s |
| 10 rings of round holes inside one another | 4,032 | 11 s | 0.64 s |
| A row of 400 square holes | 1,604 | 0.42 s | 0.30 s |
| An outline of 4,000 corners with one hole near its edge | 4,004 | 0.72 s | 0.64 s |

- **Before, the depth and the time had one cause.** A face was cut along the first diagonal that would do, which was often at one end. So 20 × 20 round holes needed 1,750 cuts inside one another, and each looked at nearly the whole face again.
  Of 32 s, sharing out the triangles took 9.5 s, the editor's own functions 11 s and the search for a cut 1 s.
- **Now each cut is the most even one that a single pass finds** (`ops/cut_search.h`). Open pieces wait in a list, which had at most 16 entries in all these cases, and the search uses lists too. So the stack no longer depends on the face.
- **What the operator itself does** takes from 0.01 s to 0.7 s in these cases, at most 5 % of the time.
- **What is left is `split_face` and `connect_loops`.** They still grow faster than the number of corners when there are thousands of holes: 80 × 80 square holes took 19 s on a busy machine. Each cut compares every hole that is left with the outline
  of one of the two parts. That was left as it is.
- **Ordinary meshes are as fast as before.** The best of three runs each, in turn, for the 20,400 faces above: splitting took 3.6 s before and after (turned 6.6 and 6.5 s), and splitting and moving 9.9 and 9.8 s (turned 10.2 s both).

## When the check for crossing faces is skipped

- **Skipped** for the triangles of a face that is exactly flat, and of a bent face that is split along its own folds. Everything else about them is checked.
- **Kept** for a face that is flat except for rounding. A permanent test puts the tip of another solid closer to such a face than the tolerance: 19 splits are refused and 21 that touch nothing are accepted.
- **How:** the operator tells the editor with `Editor::surface_kept`. The editor listens only if the whole transaction has done nothing but cut faces, so no other edit can use it by mistake.
- **One check when splitting and moving,** after the move, and without anything skipped.

## Messages

Each keeps the words `NonPlanarFace at face <key>`.

| Where | Added text |
|---|---|
| `setPositions` | "the move would bend this face by 0.31. Split it first with ubertopo.complex.triangulate, or set split so that this call does it" |
| `co` | "the move would bend this face by 0.31. Split it first with ubertopo.complex.triangulate, or move its corners together with ubertopo.complex.setPositions so that it stays flat" |
| `extrude` | "a side would be bent by 0.1. Split the faces next to it first with ubertopo.complex.triangulate" |
| `cutHole`, bent face | "the face is bent. Split it with ubertopo.complex.triangulate, then cut the hole in one of the triangles" |

- Curve edits, graphs and meshes that allow bent faces get no advice, as planned.

## Where the built code differs from the plan

- **The faces are given as `keys` or `ids`,** as in the other commands, and not as `elements`. Without either, every face is split. An empty list is refused.
- **The advice of `setPositions` and `co` says more** than the plan's text: it names the option `split`, and the call that moves corners together.
- **A piece may be out of flat until the commit.** Cutting a face that is flat except for rounding can leave a piece that is narrower, and so has a smaller tolerance than its face had. The pieces are only on the way to
  triangles, so the editor checks them at the commit (`EditorOptions::flat_at_commit`).
- **A refusal names the face as it was before the split.** When the check fails after the split, the pieces are already gone, so `ops::name_sources` finds the face that a piece came from.
- **A face with holes** is cut along the same diagonals. A cut goes from the outline to the outline, through holes where that is more even (`connect_loops`). If no such cut exists, the split is refused with `ChainNotSimple`.
  - **The search doesn't give up.** The first version stopped after a million steps. Now a second search, Edmonds' blossom algorithm, runs if the quick one finds nothing, and it finds a cut whenever there is one. A test compares it with trying every way.
  - **Ordinary faces never need it.** In 22,500 random faces with up to about 60 holes, flat and bent, the quick search always found a cut. So it did for rows, grids, staggered rows and rings of holes.
  - **A refusal is still possible in theory,** if the diagonals of a face allow no cut at all. No such face came up.
- **The order of the cuts decides the triangles' ids,** which files keep. It changed once, with the fix for many holes and before any release, and has to stay as it is now. A test compares the ids with a fixed number.

## For stages 3 and 4

- A band has to be there before the split, because the split adds no corners.
- forgedcc's helper can turn `faceIds` and `sourceIds` into a map from each old face to its triangles.
- The guides should recommend `split` for bending and twisting: one call, one undo step, and 14 % (exactly flat) to 26 % (turned) faster than two calls.
- The guides should ask for 16 bands or more where the volume matters, above all for T beams, stars and three-sided bars.
