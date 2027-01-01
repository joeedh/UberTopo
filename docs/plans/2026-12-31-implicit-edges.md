# Plan: clean sharp edges from the implicit mesher

Status: **built** on 2026-12-31, after the owner agreed to draft 2. All limits hold, see the [outcome](#outcome). "Now" and "today" below mean the mesher before this change.
Draft 1 was changed after a [review by a fresh agent](#review-of-draft-1).

The [mesher](2026-12-30-implicit-mesher.md) makes sharp edges jagged if they lie at an angle to the grid. The [trial of the language](2026-12-31-implicit-language-trial.md) found this, and smaller
cells don't help: the error stays the same share of a cell. This plan removes most of it.

## The cause

- **A vertex belongs in the corner or on the edge,** where the planes of its crossing points meet. The mesher calculates that place.
- **Then it moves the vertex back into its cell** (`CyclePoints::place` in `contour.cc`). If the edge passes just outside the cell, the vertex misses it.
- **Edges under about 25° have a second cause.** The calculation leaves out directions about which the planes hardly say anything (`kCutoff`, 0.05 of the largest eigenvalue). For an edge with
  the angle a, this ratio is tan²(a/2), so a 20° edge (0.031) falls below the cutoff.

## First measurements

A throwaway version of the mesher let vertices leave their cells. The [code and the scripts](2026-12-31-implicit-edges-data/README.md) are saved.

**Seven shapes with known edges,** each in 12 random positions. The numbers are distances in cells from the true edge to the mesh, as 95 % / 99 % / largest:

| Shape | Now | Up to 1 cell outside, repair first |
|---|---|---|
| Box | 0.18 / 0.27 / 0.60 | 0.01 / 0.01 / 0.01 |
| L with a hollow edge | 0.18 / 0.29 / 0.63 | 0.01 / 0.01 / 0.05 |
| Wedge of 62° | 0.26 / 0.40 / 0.84 | 0.01 / 0.01 / 0.13 |
| Wedge of 40° | 0.29 / 0.53 / 1.05 | 0.01 / 0.02 / 0.47 |
| Wedge of 20° | 1.31 / 1.82 / 2.60 | 1.32 / 1.82 / 2.60 |
| Plate, 1.5 cells thick | 0.23 / 0.38 / 0.62 | 0.01 / 0.34 / 0.59 |
| Star with 7 points | 0.41 / 0.69 / 1.19 | 0.07 / 0.29 / 1.01 |

**What to do where triangles then cross:**

- **Nothing but today's repair:** it failed on 6 of 12 stars and 1 of 12 wedges of 40°. Today's mesher fails on 1 star.
- **Putting the vertices back first** loses much of the gain: 0.10 instead of 0.01 for 99 % of the box's edges.
- **The repair first, and putting vertices back only if it fails,** is the best. No shape failed.

**The trial's 12 models,** with the last variant:

- All became bodies, as now. No model needed vertices put back.
- 0.3 to 10 % of the vertices leave their cells. The time stays the same within the noise.
- Repairs rise from 85 to 180 in all. The largest rise in one model is from 32 to 82 (o2).
- The part of the surface that is more than 0.1 cells off falls where edges are slanted (h2 from 0.26 to 0.04 %, o2 from 0.69 to 0.19 %). Elsewhere it stays the same, within 0.13 percentage points.
- **The largest distance of a vertex from the surface** falls in some models (h2 from 0.44 to 0.26 cells) and rises in others (q1 from 0.40 to 0.55).
- **More triangles are folded back** (they face the wrong way) without crossing anything: 273 instead of 124 in all. That is at most 1 in 1,000 triangles, but in a picture they can show as dark specks.

**A lower cutoff of 0.02** improves the 20° wedge to 0.42 / 0.77 / 1.50, but one of 12 couldn't be repaired, and there are more repairs in 7 of the 12 models.

## The change

Two steps, which can be merged one after the other.

### A. Better diagonals

- **Today** each quad is split along the diagonal whose middle is closer to the surface. On flat faces both are equally close, so noise decides.
- **New:** if the two differ by less than 0.01 cells, and the flattest triangle of one diagonal is less than half as high as the other's, the other diagonal is taken.
- **Why:** three corners often lie almost on a line along an edge. Rounding can then turn that thin triangle over, which the repair has to mend.

### B. Vertices on the edge

1. **Two places for each vertex:** the calculated one, kept within 1 cell of its own cell on each axis, and today's. The mesh starts with the calculated ones.
   - Two cells change little for most shapes. They bring 95 % of the star's edges within 0.01 cells, but its largest error rises to 1.38. This was measured with a lower cutoff.
2. **Which pieces are solid** is always decided from today's places and diagonals. Otherwise small pieces can get the wrong sign.
3. **Repair as now.** It counts as failed if it reports any fault, including wrong nesting, or if it drops a piece.
4. **After a failure,** the vertices within 2 cells of that place go half the way back to today's place, the next time half again, and then all of it. At most 5 rounds.
   - Edges elsewhere don't change.
5. **If that doesn't help, the whole mesh is made as today:** places, diagonals, rounding and pieces. So a model that works now can't fail because of this change.
6. **The cutoff stays at 0.05,** so edges under 25° stay as they are. A lower one also moves vertices on rough surfaces and needs its own measurements.

**What stays the same:** cells, crossing points, the connections between vertices, the keys of vertices and triangles, and their owners.

**What doesn't:** the vertices' places and some diagonals. So the saved results of the tests change.

## Measurements of the new draft

"Now", A alone, and A with B. The code is `prototype-2.diff`.

| | Now | A | A and B |
|---|---|---|---|
| Box, 99 % / largest | 0.27 / 0.60 | 0.27 / 0.60 | 0.01 / 0.01 |
| L with a hollow edge | 0.29 / 0.63 | 0.29 / 0.63 | 0.01 / 0.05 |
| Wedge of 62° | 0.40 / 0.84 | 0.40 / 0.84 | 0.01 / 0.13 |
| Wedge of 40° | 0.53 / 1.05 | 0.53 / 1.05 | 0.09 / 0.38 |
| Star | 0.69 / 1.19 | 0.69 / 1.19 | 0.33 / 1.01 |
| Rim of a cylinder, radius 6 cells | 0.26 / 0.37 | | 0.01 / 0.02 |
| Bore, radius 3 cells | 0.25 / 0.32 | | 0.06 / 0.07 |
| Half a ball on a plate | 0.27 / 0.40 | | 0.10 / 0.13 |
| Box with 6 / 10 / 20 grid steps in a cell, 99 % | 0.26 / 0.25 / 0.25 | | 0.09 / 0.06 / 0.03 |
| 12 models: repairs | 85 | 22 | 84 |
| 12 models: folded triangles | 124 | 66 | 132 |
| 12 models: time | 10.7 s | 10.8 s | 9.1 s (so the noise is over 10 %) |
| 1,200 random graphs: bodies | 910 | 910 | 910 |
| The same: time, slowest graph | 33 s, 1.0 s | 31 s, 0.8 s | 40 s, 4.6 s |
| 1,200 with 6 grid steps in a cell: bodies | 892 | 892 | 893 |

- **No graph fails that didn't before, and none loses more pieces.** Of the 2,400 graphs, 61 went back at some place, and 34 of them were made as today in the end.
- **None of the 12 models** had to go back.
- **Walls of 1.1 and 0.7 cells** stay as bad as they are now.

## Tests

| Test | What it checks |
|---|---|
| `test_implicit_mesh` | The edges of a box, an L, a wedge of 62°, a cylinder and a bore in several positions, and a box with 6 grid steps in a cell, against E1 |
| `test_implicit_mesh`, threads | The same mesh with 1, 2 and 8 threads, with vertices outside their cells |
| `test_implicit_repair` | A place that the repair can't solve at first. One that drops a piece. Edges further away don't change. A mesh that is made as today in the end |
| `test_implicit_random`, whole | 3,600 random graphs: none fails or loses a piece that doesn't now |
| Existing tests | `test_against_prototype` compares with the Python prototype. It gets a switch for today's places and diagonals, so this independent check stays. (Built without a switch: the mesher makes both meshes anyway, and both are compared) |

## When it is good enough

| | Limit |
|---|---|
| E1. 99 % of the edges of the box, L, wedge of 62° and cylinder | Within 0.05 cells and half a grid step |
| E2. 95 % of the star's edges | Within 0.15 cells (now 0.41) |
| E3. Models, shapes and random graphs that fail or lose a piece, but don't now | None |
| E4. Folded triangles in the 12 models | A: at most 80. B: at most 150 (now 124) |
| E5. Time | 12 models: at most 5 % more, as the best of 5 runs. 3,600 random graphs: at most 30 % more, and none over 10 s |
| E6. Largest distance of a vertex from the surface, for each model | At most 0.2 cells more than now (q1: 0.55 instead of 0.40) |

- **If E3 fails, the change isn't merged.** If another limit fails, the owner decides with the numbers.
- **E4 to E6 were set after the measurements above.** They keep the change from getting worse than the prototype, and don't prove anything new.

## Steps

1. A, with E4 for the 12 models and the random graphs.
2. B without going back, which means straight to today's mesh after a failure. E1, E3.
3. Going back near the place. E2, E3, E5.
4. The manual's section "How exact the built surface is", the comments that say a vertex stays in its cell, the debugging guide, E6 and the outcome here.

## What this plan doesn't do

- Edges under 25°, and walls thinner than 1.5 cells.
- Preventing every folded triangle.
- Joining the triangles of flat faces.

## Review of draft 1

By an agent that hadn't seen how the plan came about. It built the plan as written and ran about 4,000 random graphs. I checked the findings marked with * again with its code.

| Finding | Change |
|---|---|
| 1. The repair drops pieces and still reports success, so going back never started. One graph lost a piece 32 cells wide (* in the code) | A dropped piece counts as a failure. E3 covers pieces |
| 2. Restoring only the places isn't today's mesh: small pieces had the wrong sign, and one graph still failed (* in the code) | Signs from today's mesh. The restart repeats diagonals, rounding and pieces |
| 3. Draft 1's rule against folded triangles looks before the rounding, but most folds are thin triangles that the rounding turns over | Better diagonals instead, as step A * |
| 4. That rule also wasn't well defined, since undoing one vertex can fold another triangle | Dropped. It made edges worse: 99 % of the star 0.45 instead of 0.33, and the largest error of the 62° wedge 0.28 instead of 0.13 * |
| 5. Going back place by place took up to 57 rounds and 21 s | At most 5 rounds *. E5 limits the time of random graphs |
| 6. E1 can't hold for very small cells | The limit includes half a grid step * |
| 7. New reference data would lose the comparison with the Python prototype | A switch for today's places |

**Its answers to the questions of draft 1:**

- **The mesh made as today is needed as a last resort.** Going back doesn't always end well.
- **Code that relies on vertices in their cells:** the signs of the pieces, solved above, and the test in `pieces.cc` for pieces that are smaller than a cell. Such a piece can now be wider, which then
  counts as a failure and goes back. `small_places.cc` and the repair's limit of half a cell aren't affected.
- **The gain holds for cells of 6 to 20 grid steps** *.

**A simpler way that it proposed:** no going back, only today's mesh after any failure. I measured it: 5 of 12 wedges of 40° and all stars then stay as jagged as now *. So going back stays, but as the last step of the work.

**Not checked by anyone yet:** `check_body` on the results, other compilers, memory, and how the folded triangles look in a picture.

## Outcome

Measured with the finished code on Windows (clang-cl, Release). "Before" is the mesher without A and B.

| | Limit | Before | After |
|---|---|---|---|
| E1. 99 % of the edges: box / L / wedge of 62° | 0.056 cells | 0.27 / 0.29 / 0.40 | 0.007 / 0.007 / 0.008 |
| E1. Cylinder, radius 6 cells | 0.056 | 0.26 | 0.010 |
| E2. 95 % of the star's edges | 0.15 | 0.41, and 1 of 12 stars failed | 0.11, none failed |
| E3. New failures: 12 models, 60 shapes, 3,600 random graphs, 2,400 with 6 grid steps in a cell | None | | None, and one graph that failed before works |
| E3. The same, with more dropped pieces than before | None | | None |
| E3. The 22 test models on all five grids (`test_implicit_models`) | No failure, no piece lost | | Holds for all 110 |
| E4. Folded triangles in the 12 models | A: 80, B: 150 | 124 | A: 66, B: 132 |
| E5. Time of the 12 models, best of 5 runs | 5 % more | 6.44 s | 6.50 s (0.9 % more) |
| E5. Time of the 3,600 random graphs, slowest | 30 % more, 10 s | 76 s, 3.5 s | 90 s (18 % more), 4.0 s |
| E6. Largest distance of a vertex from the surface | 0.2 cells more | | At most 0.15 more (q1) |

The wedge of 40° went from 0.53 to 0.07 for 99 % of its edges.

**Changes to the design while building:**

- **All rounds share one budget for the repair:** 300 changes and 100 tries that don't help. Without it the random graphs took more than twice as long, and one took 14 s. Its surface can't be repaired
  anyway, and each round tried for 2 s. The first 1,200 graphs, which the draft was measured with, don't have such a case. The test models on all five grids need 112 changes at most.
- **A triangle without any area counts as folded** when a diagonal is chosen. Before, only noise said whether it was.
- **The Python prototype can do the same,** as options. The mesher agrees with it for both meshes of all eight shapes and of q6C. Two shapes needed a number of their own before.

**Found while building:** in two of four positions, the grid cuts off the tip of the 62° wedge's corner as a piece of 12 triangles. The mesher did that before too, and this change doesn't affect it.

**Not checked:** how folded triangles look in a picture, and memory. The second mesh needs 48 bytes more for each vertex and 24 for each triangle while the mesh is made, and the way back needs a copy of the rounded mesh.
