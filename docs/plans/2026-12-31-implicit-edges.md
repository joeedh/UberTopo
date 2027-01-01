# Plan: clean sharp edges from the implicit mesher

Status: **draft 1, not reviewed yet.** Nothing is built.

The [mesher](2026-12-30-implicit-mesher.md) makes sharp edges jagged if they lie at an angle to the grid. The [trial of the language](2026-12-31-implicit-language-trial.md) found this, and smaller
cells don't help: the error stays the same share of a cell. This plan removes most of it.

## The cause

- **A vertex belongs in the corner or on the edge,** where the planes of its crossing points meet. The mesher calculates that place.
- **Then it moves the vertex back into its cell** (`CyclePoints::place` in `contour.cc`). If the edge passes just outside the cell, the vertex misses it.
- **Edges under about 25° have a second cause.** The calculation leaves out directions about which the planes hardly say anything (`kCutoff`, 0.05 of the largest eigenvalue). For an edge with
  the angle a, this ratio is tan²(a/2), so a 20° edge (0.031) falls below the cutoff.

## Measurements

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
- **More triangles are folded back** without crossing anything: 273 instead of 124 in all. That is at most 1 in 1,000 triangles, but in a picture they can show as dark specks.

**A lower cutoff of 0.02** improves the 20° wedge to 0.42 / 0.77 / 1.50, but one of 12 couldn't be repaired, and there are more repairs in 7 of the 12 models.

## The change

1. **Two places for each vertex:** the calculated one, kept within 1 cell of its own cell on each axis, and today's.
   - Two cells change little for most shapes. They bring 95 % of the star's edges within 0.01 cells, but its largest error rises to 1.38. This was measured with the lower cutoff.
   - Only vertices whose places differ need memory for the second one.
2. **Folded triangles:** a vertex takes its calculated place only if no triangle around it is turned over by that. A triangle counts as turned over if its normal points against the slope at its
   crossing point, and didn't at today's place.
   - The choice is made for all vertices at the same time from the calculated places, so it doesn't depend on the order or the number of threads.
   - The diagonals of the quads are chosen afterwards, from the final places.
3. **Repair as now.** If it can't repair a place, the vertices that took part go half the way back to today's place, then half again, then all of it.
   - Only the vertices near the place that failed go back, so a fault doesn't change edges elsewhere. The prototype still did this in the whole mesh.
4. **If a place still fails, the whole mesh starts again with today's places.** So no model that works now can fail because of this change.
5. **The cutoff stays at 0.05.** Edges under 25° stay as they are. A lower one is a question of its own, since it also moves vertices on rough surfaces.

**What stays the same:** cells, crossing points, the connections between vertices, their keys, and the owners of triangles. Saved references to faces therefore stay valid. Only the vertices' places and some
diagonals change.

## Tests

| Test | What it checks |
|---|---|
| `test_implicit_mesh` | The edges of a box, an L, and wedges of 62° and 40° in 12 positions each, against the limits below |
| `test_implicit_repair` | Vertices that go back: a place that the repair can't solve at first. Edges further away don't change |
| `test_implicit_mesh`, threads | The same mesh with 1, 2 and 8 threads, with vertices outside their cells |
| `test_implicit_random`, whole | 3,600 random graphs: every result a clean body or an error |
| Existing tests | References to meshes are made again, after a look at the differences |

## When it is good enough

| | Limit |
|---|---|
| E1. 99 % of the edges of the box, L and wedge of 62° | Within 0.05 cells (now 0.27 to 0.40) |
| E2. 95 % of the star's edges | Within 0.15 cells (now 0.41) |
| E3. Models, shapes and random graphs that fail, but don't now | None |
| E4. Folded triangles in the trial's 12 models | At most as many as now, 124 |
| E5. Time of the 12 models together | At most 5 % more |
| E6. Largest distance of a vertex from the surface, for each model | At most 0.1 cells more than now. The prototype misses this on q1 (0.15) |

- **If E3 fails, the change isn't merged.** If another limit fails, the owner decides with the numbers.

## Steps

1. Both places, the folded triangles and the diagonals, with the tests of edges. E1, E2, E4.
2. Going back after a failed repair, and the restart. E3.
3. Time, random graphs, the manual's section "How exact the built surface is", the debugging guide and the outcome here. E5, E6.

## What this plan doesn't do

- Edges under 25°, and walls thinner than 1.5 cells.
- Joining the triangles of flat faces.
- Rounding to the grid. In cells of 6 grid steps, rounding alone moves a vertex by up to 0.14 cells.

## Open questions for the review

1. Is the restart with today's places needed, or does going back always end there?
2. Does anything rely on a vertex lying in its cell: `small_places.cc`, the nesting of pieces, or the limit of half a cell in the repair?
3. Does the gain hold with cells of 6 to 20 grid steps? All measurements so far had 82 steps.
