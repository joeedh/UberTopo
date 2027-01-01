# Chamfers, stage 4: evidence

The measurements behind [the plan for the command and the query](stage-4.md). All were made on 2026-12-31 with throwaway programs that are not in the
repository. Times are from a Release build on one Windows machine.

## Islands on four bodies

From draft 1. All edges are chamfered. The numbers are islands as an unwrap with `SEAMS` finds them. The options are explained in the plan.

| Body and layout | Before | A: mark nothing | B: mark every cut | C: keep the islands |
|---|---|---|---|---|
| Box, few seams | 2 | 2 | 6 | 2 |
| Box on a slab, few seams | 2 | 2 | 12 | 2 |
| House, few seams | 2 | 2 | 7 | 2 |
| Pyramid, few seams | 3 | **1** | 6 | 3 |
| Box, a seam at each edge | 6 | 6 | 6 | 6 |
| Box on a slab, automatic layout | 9 | 9 | 12 | 9 |
| House, automatic layout | 4 | 4 | 7 | 4 |
| Pyramid, automatic layout | 3 | **2** | 6 | 3 |

- On the box, 20 of 48 new edges are cut but not marked with few seams, and 8 of 48 with a seam at every old edge.

## Random bodies for the seam rule

- **Bodies:** 17 shapes, random convex hulls, and shapes with 1 to 3 faces taken out. The shapes include prisms, pyramids with up to 7 sides, blocks with steps, notches and an inner
  void, bodies with divided faces, a box with a wall inside (edges with three faces), and bodies that touch in one vertex. Half of them are turned at random.
- **Settings:** 10%, 30%, 60% or all of the edges, distances from 0.1 to 0.6 with different sides, all four styles, and random sides for the edges' materials.
- **Seams:** two layouts on each body, each with 0, 15, 30, 60 or 90% of the edges marked at random.
- **Check:** old faces that were in one island still are, those that weren't still aren't, and each new face is in the island of the face it follows.

| | Layouts | A wrong | C wrong | C with the exception wrong |
|---|---|---|---|---|
| Without corner materials | 45,160 | 4,921 (11%), always too few islands | 0 | 0 |
| With `SIDE_A` or `SIDE_B` at half of the corners | 30,078 | 4,729 (16%), too few or too many | 1,921 (6%), always too many | 0 |

- For the last column, each new face belongs to an island with old faces, and the old faces are divided as before. The exception was used in exactly the 1,921 layouts.
- The faces that were left alone were end faces and patches, never chamfers.
- Without corner materials A was never wrong on the box, house, L-shaped prism, star-shaped prism and steps, where three edges meet at each corner.
- **Finding the edges:** on these 37,619 bodies each new edge had an end in `corners[].verts`.
- **Unwraps:** of 383 unwraps by seams after chamfers with C, 336 gave as many islands as before, 47 more, and none fewer.
- **Packing:** an unwrap with the default packing took 0.5 to 7 s on single small bodies, and one took more than 20 s. 380 bodies without packing took 1.7 s together.

## The scale

Random bodies as above, distances from 0.3 to 5, all styles. 11,663 chamfers were refused as `TooLong`. Each was tried again with the scale, rounded down to 3 decimals.

- **11,380 worked.** None was `TooLong` again.
- **283 (2.4%) were refused by the edit:** a face that can't be made, a face whose outline crosses itself, two faces that cross, or two faces on each other. The worst were a slab with a block on it
  (82 of 524), a divided L (53 of 557), and an L (40 of 516). Convex bodies are rarely affected: random hulls 8 of 1,174, boxes none of 470.
- **With half of that distance** 5 of the 283 were still refused.
- **With the scale times 1.01** none could be planned.

## Plans and refusals

- **Plan against result:** 7,090 chamfers worked. In all of them the plan without editing had the same styles, ways and fallbacks. Planning never moved the version.
- **Planned but refused by the edit:** 27 of 7,117.
- **Names:** the edit refused 310 times, counting the second tries above. 32 refusals named a face that doesn't exist, and 16 a second face that doesn't exist.
- **Far from the origin,** at 10^3 to 10^9 with sizes of about 10: 1,071 chamfers worked, and `flat_for_rounding` was never set. The rebuild of the regions failed in 19 of 55 cases at 10^8, and never up to 10^7.
  - Step 2 found failures [from 10^6 on](stage-4-as-built.md#far-from-the-origin).

## Regions

On each of 17 shapes (355 chamfers) the regions were dirty after the chamfer, and no region was solid until the rebuild. After it, as many were solid as before.

## Large meshes

Closed bodies with uneven triangles, two layouts, one edge chamfered:

| Faces | Chamfer | Rebuild of the regions | Undo |
|---|---|---|---|
| 2,112 | 2 to 5 ms | 1 to 2 ms | under 0.1 ms |
| 20,160 | 8 to 20 ms | 12 to 14 ms | 0.3 ms |
| 101,120 | 36 to 64 ms | 84 to 88 ms | 0.3 to 0.9 ms |

- The first chamfer on a mesh takes longer, 403 ms with 101,120 faces.
- Islands of one layout: 5 ms with a plain union-find by row on an open mesh of 100,352 faces, and 7 to 10 ms on the closed one. `ChartSet` took 97 to 103 ms on the open one. Both found the same number of islands.

## A prototype of the command in coredcc

It read keys, one distance, a style and a list of structs for corners, called the operator, took over its transaction, rebuilt the regions, and wrote a seam column. The body was an L with a
small box near its concave edge, so that a distance of 1.3 makes faces cross.

| Tried | Result |
|---|---|
| Undo and redo, with and without a layout | The same hashes, one undo step |
| Refused by planning, or at the commit, with something to redo | The hash stays, and the redo still works |
| Failure after the chamfer | The hash stays, but the redo is lost |
| Run again with 0.3, then 1.3 (crosses), 50 (too long), 0.2, 1.3 | Each success replaces the step. Each refusal leaves the last good chamfer |
| Run again after the first call had `expectVersion` | Refused: "the complex moved on" |
| Run again after an undo and redo, in a group, or after a group of two commands | Not possible |
| Run again after a group of one command | Works |
| A corner with only a key, or with the style as text | Works |
| An unknown style or field, or no key | Refused by coredcc before the command runs, with the place |

## Building the dcc tests

- **Locally,** with `-DUBERTOPO_COREDCC=ON` in the preset `clang-cl-rel`. Configuring took 11 s, and building `ut_tests_dcc` from nothing 3 min 48 s with 12 jobs [run].
  It clones coredcc from GitHub at the pinned commit. The checkout next to UberTopo can't stand in for it [run].
- **On GitHub** `gcc-dcc` runs these tests for each push, and `gcc-dcc-full` in the full tier [read].
- **New tests** are registered with `ut_test(dcc/<name>.cc dcc ubertopo_dcc)` in `tests/CMakeLists.txt`. The label `dcc` is added by itself [read].
