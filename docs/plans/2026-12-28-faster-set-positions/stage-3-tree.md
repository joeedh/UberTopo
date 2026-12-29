# Stage 3: a tree for the crossing check, built

Part of [Making setPositions faster](../2026-12-28-faster-set-positions.md). Built on 2026-12-28, in a pull request of its own.

- **What it does:** when at least half of a mesh's triangles have to be compared with everything around them, the check for crossing faces builds a tree over the boxes of all triangles, searches in it, and drops it. Smaller edits use the
  editor's grid, as before.
- **What it gives:** meshes with narrow bands, separate boxes or large polygons are 1.5 to 5 times faster when all corners move. Ordinary shapes gain up to 20 %.
- **Marks:** [run] was measured or tested, [read] is from the code.

## What was built

- **`TriangleTree`** (`topo/triangle_tree.h`) is a class of its own. It holds the triangles that it is given and doesn't know the mesh, so two of them can stand side by side.
  - Each node's entries are halved, along the axis on which the middles of their boxes spread furthest. So the tree is balanced however the triangles lie.
  - Entries with the same middle are ordered by face and triangle, so the tree is the same on every compiler, and in whatever order the triangles were added.
- **The boxes are doubles.** `double`, `float` and `Lattice` coordinates all convert to double exactly [read], so nothing has to be rounded outwards, at any distance from the origin. The middle of a box is a sum of two halves, which can't overflow.
- **The rule** is `tree_pays` in `validate_grid.cc`. A tree is built if all of these hold:
  - At least 64 triangles are searched for. Faces in `ValidateFilter::kept` don't count, so nothing is built if there is nothing left to check.
  - They are at least half of the triangles in the mesh. A loose wire counts as a triangle.
  - There are at least 64 triangles beside those of the largest face searched for, because a face isn't compared with itself.
- **Deciding is cheap.** If the mesh has more than twice as many faces as triangles are searched for, no face is looked at. Otherwise the counting stops as soon as there are too many triangles.
- **Changed since:** faces that may cross each other have a tree of their own, and the rule has a second case for them ([crossing sheets, stage 4](../2026-12-28-crossing-sheets/stage-4-speed.md)).
- **The reports are the same,** issue by issue, except for [old faults of unlisted wires](../2026-12-28-crossing-sheets/stage-4-speed.md#limits). What the tree finds goes through the same exact tests as before.
- **For tests:** `ValidateFilter::search` forces the tree or the grid. `CrossingWork` also counts trees, and the triangles, faces and wires that were looked at.

## What differs from the plan

- **From half of the mesh on, not from a quarter or an eighth.** With short, wide faces the tree is up to 25 % slower than the grid at a quarter (below).
- **The boxes aren't rounded outwards,** as they are exact.
- **Loose wires are found from their own side.** The plan was to ask the grid for the wires near each triangle, but that is the slow search that the tree replaces. Instead, each wire's segments are looked up in the tree once, after the faces.

## Where the tree starts to pay

The check alone, by `bench_crossing_tree`: milliseconds with the grid → with the tree, for a connected part of the mesh of that size. Lowest of 3 to 9 runs, the ways in turns, on the processor's fast cores, clang-cl in RelWithDebInfo [run].

| Shape | Triangles | 1/16 | 1/8 | 1/4 | 1/2 | All |
|---|---|---|---|---|---|---|
| Ball | 25,280 | 12 → 27 | 26 → 36 | 59 → 56 | 185 → 104 | 353 → 188 |
| Flat grid | 25,088 | 31 → 42 | 61 → 61 | 123 → 101 | 255 → 182 | 509 → 355 |
| The same at 5,000,000 | 25,088 | 35 → 47 | 68 → 68 | 138 → 120 | 285 → 214 | 556 → 408 |
| The same with 6,400 wires | 25,088 | 32 → 43 | 62 → 63 | 126 → 103 | 270 → 188 | 541 → 355 |
| Bent plate | 25,596 | 23 → 37 | 48 → 54 | 98 → 87 | 196 → 148 | 390 → 285 |
| Box of squares | 25,392 | 23 → 41 | 45 → 61 | 92 → 102 | 185 → 188 | 373 → 353 |
| Flat squares with 16 corners each | 24,696 | 12 → 29 | 24 → 39 | 50 → 62 | 102 → 106 | 202 → 196 |
| Box with narrow bands | 8,004 | 141 → 12 | 283 → 17 | 544 → 26 | 1,114 → 46 | 2,323 → 86 |
| The same, bent into an arch | 8,004 | 89 → 23 | 162 → 33 | 300 → 51 | 549 → 77 | 1,160 → 157 |
| 2,083 separate boxes | 24,996 | 61 → 33 | 122 → 44 | 236 → 66 | 485 → 114 | 929 → 196 |

Large polygons, where one moved corner lists a whole polygon:

| Shape | One corner moves | Share of the triangles | Everything moves |
|---|---|---|---|
| One of 2,000 corners, and 8 small triangles | 147 → 145 | nearly all | 146 → 145 |
| Three of 2,000 corners, and a small triangle | 434 → 284 | 1/3 | 1,067 → 845 |
| Seven of 2,000 corners, and a small triangle | 768 → 294 | 1/7 | 3,698 → 2,042 |
| Two of 2,000 corners, and 2,000 walls between | 352 → 316 | 1/4 | 797 → 638 |

- **With the rule, no shape is noticeably slower.** The largest loss is about 3 % of the check, for the squares when just half is listed.
- **Small meshes** behave the same. Of 100 to 250 triangles, the tree takes 0.3 to 0.85 times the grid's time when all are listed. That is less than a millisecond, or two for boxes, so the limit of 64 triangles isn't noticed.
- **Listed triangles that are spread over the mesh** suit the tree a little better than a connected part.

### What the rule doesn't win

- **Bands, separate boxes and a few large polygons gain from a tree at 1/16 already,** bands even at 1/64, but the rule leaves them to the grid. They are as slow as before.
- **Why:** the shares can't tell them from the squares. Something would have to tell how crowded the grid's cells are. One way is to start with the grid and go over to a tree once it has looked at far more entries than there are triangles.
  That depends on counts only, so it would be the same on every machine. It isn't built, and wouldn't help the large polygons, where the time goes into visiting cells.
- **Rods along a diagonal,** whose boxes all overlap, can't be won by any tree of boxes. 25,000 triangles took 102 s after 153 s, on a busy machine.

## The whole command

`ubertopo.complex.setPositions` in milliseconds, master `7659fc5` and this stage run in turns, the lowest of 3 to 24 calls each, on the fast cores [run].

| Shape | Triangles | Call | Before | After |
|---|---|---|---|---|
| Ball | 25,280 | all corners | 886 | 752 |
| Ball | 25,280 | half of the corners | 455 | 389 |
| Flat grid | 25,088 | all corners | 768 | 720 |
| The same at 5,000,000 | 25,088 | all corners | 781 | 748 |
| Bent plate | 25,596 | all corners | 909 | 739 |
| Box of squares | 25,392 | all corners | 551 | 555 |
| Prisms with 64 corners | 25,000 | all corners | 1,114 | 1,098 |
| 2,083 boxes | 24,996 | all corners | 1,057 | 728 |
| 8,333 boxes | 100,000 | all corners | 6,070 | 3,911 |
| Sheets close above each other | 25,000 | all corners | 1,922 | 765 |
| Box with narrow bands, four-cornered faces | 8,000 | all corners | 865 | 165 |
| Arch | 8,000 | all corners | 857 | 283 |
| Arch | 25,000 | all corners | 6,714 | 1,411 |
| Seven polygons of 1,000 corners | 7,000 | all corners | 1,077 | 387 |

- **A quarter or a seventh of the corners, and a single one,** take as long as before for the ball, the grid, the plate and the boxes. The grid finds the neighbours there.
- **A small triangle moved beside seven large polygons** takes under 0.1 ms, as before. With the prototype it took 118 ms.
- **The grid at 5,000,000,** on which the prototype hung, behaves like the one at the origin.

## Tests

- **`test_crossing_check`** compares each random mesh with the old check three times: by the rule, with the grid and with the tree. It also asks that grid and tree lead to the same number of pairs. Its meshes now also have the largest coordinates that
  the kernel takes: 2^200 for `double`, nearly 2^128 for `float`, 2^26 for `Lattice`.
- **`test_crossing_tree`** compares the tree with a plain loop, also with sizes near the largest `double`. It counts when a tree is built, for small edits, kept faces, wires, an empty mesh and large polygons, and what is looked at on bands
  (1,293,632 entries with the grid, 43,896 with the tree).

Mistakes built in one at a time, and taken out again [run]:

| Mistake | `test_crossing_check` | `test_crossing_tree` |
|---|---|---|
| Boxes rounded to the nearest `float` | fails | fails |
| Kept faces aren't found by the tree | fails | passes |
| A face counts as one triangle, in the mesh | fails | fails |
| A face counts as one triangle, among those searched for | fails | fails |
| The last triangle of each face is missing | fails | fails |
| A pair of two listed faces is tested from neither side | fails | fails |
| Wires near a moved face are forgotten | fails | passes |
| Wires near any face are checked | fails | passes |
| One large polygon with little around it gets a tree | passes | fails |
| A node's box misses its last entry | fails | fails |
| The middle of a box can overflow | passes | passes |

- **The last one can't give a wrong answer.** An infinite middle only makes the halves less compact, and coordinates that the kernel takes don't get that large.

## Not measured

- Calls through forgedcc, times with `float` and `Lattice`, and other compilers.
- **Memory** while the check runs: about 120 bytes for each triangle in the mesh, 12 MB for 100,000 [read].
