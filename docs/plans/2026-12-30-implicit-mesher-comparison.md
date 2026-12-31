# Comparison of two meshers for implicit surfaces

Status: **done** (2026-12-30). **The rule chooses manifold dual contouring (MDC),** and the owner agreed, with a repair step in the C++ mesher. See [Result](#result-2026-12-30).
[Reviewed](#review-by-a-fresh-agent-2026-12-30) once before it ran, all 13 findings adopted. The owner approved this plan, the review and the runs.

- Design: [implicit-surfaces.md](../design/implicit-surfaces.md), sections "From distance function to body" and "Why manifold dual contouring". This is its stage 3.
- Evaluator that both prototypes use: [2026-12-30-implicit-evaluator.md](2026-12-30-implicit-evaluator.md).

## Result (2026-12-30)

**MDC passes the three safety conditions and has two clear wins and no clear loss.**

| | MDC at h | MS, as many triangles | By the rule |
|---|---|---|---|
| S1 closed and manifold, 24 models | all | all | holds |
| S2 places that cross before rounding | 0 | 0 | holds |
| S3 all such places repaired | none to repair | | holds, but **only because there are none** |
| B1 distance from the true surface, 99.9 % | 0.36 of MS's | 1 | **MDC wins,** in each of the 12 models |
| B2 bad cells after rounding | 155 | 1,136 | **MDC wins** |
| B3 time for values, all cells | 2.65 s | 3.74 s | 0.71 |
| B3, cells skipped by a bound of 1.5 | 2.65 s | 2.31 s | 1.15, so no win for either |
| B4 thin sheets | | | no win for either (see "Changes after stage 2") |
| B5 wrong topology, 11 models | 0 | 1 | no win for either |

The 12 models of the first pilot agree: 0.31 for B1, and 0 against 120 bad cells. They are only about 6 different shapes.

### Crossings need a repair step

**S3 was meant to show that smaller cells repair crossings. They don't always.**

- **At the models' cell size** there were no crossings on the planned grid. On four other grids there were 12 in 96 runs, and cells of h/2 repaired all of them.
- **At half that size** there were 5 on the planned grid. One, on a sharp edge of q1D, is still there with cells 2, 4, 8 and 16 times smaller, since new crossings appear along the edge.
- So the mesher can't count on smaller cells alone.
- **Decided by the owner (2026-12-30):** MDC is used, and stage 4 gets a repair step that works on the finished mesh. Rounding makes such a step necessary with either method, and MDC leaves it about a seventh of the work.
  A place that it can't repair is an error that names the place, as the design already says.

### What could change the outcome

- **How bad cells are counted.** The plan counts piercing and touching alike, since a body allows neither. By piercing alone MS would win B2: 45 cells against 0. Then each method has one win, and MS stays.
- **The grid's place.** On four grids moved at random, MDC wins B1 each time (0.37 to 0.42) and B2 three times. The fourth has 452 bad cells against 834, which isn't a clear win.
  Most of them are in q3 and q4, where a flat face lies right at a border between two layers of cells.
- **Counting B4 against MDC,** by visible openings, gives two wins to one. MDC still wins.

### For the C++ mesher (stage 4)

- **Walls need more than 1.3 cells.** Thinner sheets get tunnels in MDC, and below 1.1 cells visible holes or loose pieces. The experiment's cell, a third of the smallest detail, leaves a margin of about two.
- **Place the grid so that large flat faces lie in the middle of a cell.** On the worst of the five grids, one such face at a border between layers caused most of the bad cells of q3C and q4C,
  the two models looked at. Placing the grid this way hasn't been tried yet.
- **Vertices stay in their cells.** Without that, 164 places cross instead of 0, and the distance is only about 5 % better.
- **On steep edges the clamp shows:** the edge of the 20° wedge is visibly jagged (1.3 h off), and MS is better there (0.4 h).
- **The correction of the 18 cases is needed.** Without it the mesh isn't manifold.
- **The prototype is kept** as a reference: `2026-12-29-implicit-experiment-data/prototype/mdc.py`, with `common.py` and `test_shapes.py`.

### Other observations

- **MS at h,** with 4 times the triangles, is closer to the surface (MDC's distance is 1.8 times as large), but has 3,008 bad cells and needs 3.5 to 6 times the time.
- **MS never crossed itself before rounding,** in any run. That agrees with its proof.
- **MS's triangles:** 2 to 5 % have an angle below 1°. For MDC it is at most 0.1 %.
- **MS makes tiny false bubbles and tunnels** at edges. In q5C its reference at h/2 has them too, so that model is left out of B5.
- **Triangle counts** were within 10 % in all models.
- **Times** come from a computer with other work on it. Single runs varied by up to a factor of 2, the ratios of B3 by 0.004 over four rounds.

## Goal

- **Choose the method for the C++ mesher** (stage 4), by a rule that is fixed before the first measurement.
- **The two methods:**
  - **MS:** Manson and Schaefer 2010, [Isosurfaces Over Simplicial Partitions of Multiresolution Grids](https://people.engr.tamu.edu/schaefer/research/iso_simplicial.pdf).
    Proven not to cross itself before rounding.
  - **MDC:** Schaefer, Ju and Warren 2007, [Manifold Dual Contouring](https://people.engr.tamu.edu/schaefer/research/dualsimp_tvcg.pdf).
    About two triangles for each cell with surface, but it can cross itself.
- **The code is thrown away** afterwards. This document, the parameters of the test shapes and, if MDC is chosen, its prototype as a reference stay in the repo.

## What the design left open

The design says: MS stays unless MDC "crosses itself only rarely and smaller cells repair every such place", and that MDC makes far fewer triangles.

1. **"Rarely" had no number.**
2. **MS has a cleanup step** that the prototype lacks. In the authors' example it leaves a third of the triangles.
3. **The same cell size isn't a fair comparison.** MS places vertices on edges and faces too, so it samples one level finer. Its authors compare it on cells twice as large.
   In the reviewer's trial, MS with cleanup at 2h made as many triangles as MDC at h, within 8 %. So the "far fewer triangles" of the design may not be an advantage at all.
4. **Rounding.** A finished body lies on a grid of 2⁻¹³ m (0.12 mm). MS's proof holds only before rounding, and in the trial MS had more bad places after it than MDC.

## Models

- **The 12 programs of the second pilot decide** (q1 to q6, C and D). The 12 of the first pilot are reported.
- **Cell size h:** as in the experiment, about a third of the smallest detail. Lengths are converted to meters before rounding.
- **MDC runs at h. MS runs at the size that gives as many triangles:** first at 2h, then once more at a corrected size if the counts differ by more than 10 %. MS at h is reported too.
- **Test shapes with known edges:** the turned box with a hole, the thin sheet, the cone, the blend, and the upright box, all from the experiment's mesher
  test. The upright box also runs on a grid where its faces lie exactly on grid planes. New ones are a wedge of 20° and two boxes that touch along an edge after a turn. Their parameters are saved in
  `2026-12-29-implicit-experiment-data/prototype/` first.

## The prototypes

### Shared

- **Values come from the C++ evaluator,** through a small library with a C interface that is built outside the repo. It takes points and gives values on 4 threads.
  The 12 models of the first pilot are exported in the same way as the others.
- **Same slopes** (central differences at 1e-4 of the cell) and the same root search to 1e-7. Cells of all blocks that the bounds don't rule out are used.
- **Free vertices stay inside their own cell,** 2 % of its size from its border.
- **Exact crossing test** in the same library, using `geom/tri_meet.h` and `geom/predicates.h`, which are exact for `double` too.
  - Pairs without a common corner: do the closed triangles meet?
  - Pairs with one common corner: does the side opposite to it in one triangle meet the other triangle? Tested both ways.
  - Pairs with a common side: do they lie in one plane, on the same side of it?
  - Collapsed triangles are counted separately, before this test.
  - **Piercing and touching are counted separately.** A pair pierces if the insides of both triangles share a point and their planes differ. All others touch, also overlaps in one
    plane and a surface that passes exactly through a side or corner of another. Both are refused in a body.

### MS with cleanup

- `mesher2.py` from the repo, reading values from the library, then section 4.1 of the paper. The variant without cleanup is only a check.
- **Moving a free vertex onto the surface:** toward the vertex on the border of its cell, face or edge that has the opposite sign and the smallest error of the paper's equation 1.
  The place is found by bisection.
- **Order:** cells, then faces, then edges.
- **Allowed only if** the ends of an edge have opposite signs, the border of a face has exactly two changes of sign, or the border of a cell falls into two connected parts.
- **A value of 0 counts as outside.** Triangles that collapse are removed.

### MDC

- **On equal cells:** a cell gets one vertex for each cycle of its marching cubes case, and each grid edge with a change of sign gives one quad.
- **Cycles come from a rule, not a table:** on a face with four changes of sign, the two corners inside the surface are kept apart, and the neighbor cell applies the same rule.
- **Correction of the paper:** in 18 of the 4,096 sign cases of two neighbors, four quads share one side, although the paper rules this out. There the inside corners of the shared face are
  joined instead. The reviewer enumerated all cases: one round is enough.
- **Vertex:** the point nearest to the tangent planes at the cycle's crossing points, with unit normals. It is solved in 3D from the mean of these points, leaving out
  eigenvalues below 0.01 of the largest, and clamped to the cell. 0.05 is tried on the test shapes. The better one is fixed before the models run.
- **Quad to two triangles:** a diagonal whose two triangles face opposite ways is dropped. Of the others, the one whose middle is nearer to the surface is taken. If the values differ
  by less than 1e-6 h, the shorter one, then the one with the smaller vertex number.

### Rounding, the same for both

1. Round every vertex to the grid.
2. Collapse sides of length 0, wherever the mesh stays manifold (the link condition). Repeat until nothing changes.
3. A triangle with three different corners on one line: flip its longest side, if both new triangles have an area.
4. Count what is left: collapsed triangles, places that pierce, places that touch. Two vertices at the same grid point that couldn't be merged count as touching.

## Measured

| What | How |
|---|---|
| Closed and manifold | Every side has two triangles in opposite directions, and the triangles at every corner form one fan |
| Places that cross | Before and after rounding. Crossing pairs that share a triangle or lie within two cells form one place. Per 10,000 cells of size h with surface, for both methods |
| Bad cells after rounding | Cells of size h that hold a collapsed triangle or a point where a pair pierces or touches. The same grid of cells is used for both methods |
| Repair before rounding | See below |
| Triangles | In all, and for each cell of size h with surface |
| Shape of triangles | Smallest angle: share below 1° and 10° |
| Distance from the true surface | Value divided by steepness at points spread evenly by area, in units of h: 99.9 % and maximum |
| Distance from known edges | On the test shapes, in units of h: 95 % and maximum |
| Topology | Pieces and Euler characteristic, compared with MS at h/2 |
| Thin sheets | Turned sheets of 0.3 h to 3 h: thickness from which no holes appear |
| Work | Values, slopes and root searches for each model, and the time that these take in C++ on 4 threads. Python's own time isn't compared |

### Repair by smaller cells (before rounding)

- **For each place that crosses,** its cells and two rings around them are meshed again with cells of h/2. Where crossings remain, the same is done with h/4, then h/8.
- **Repaired** means no crossing in the whole patch, except at its cut border. New crossings elsewhere in the patch count.
- **Cost of a level:** a patch of 7³ cells becomes 2,700, 22,000 or 176,000 cells.
- **Not after rounding:** the smallest models have 11 to 14 grid steps per cell, so h/8 would be less than two steps. Smaller cells make rounding worse. How stage 4 repairs its effects
  is a question for both methods, and the counts here show how large it is.
- **What this can't show:** whether the seam between small and large cells crosses. That needs cells of different sizes.

## The rule

MDC must be safe, and it must be better. **It is chosen if all three safety conditions hold and it has more clear wins than clear losses.** In every other case MS stays.

### Safety, before rounding

| | Condition for MDC |
|---|---|
| S1 | Closed and manifold in all 24 models |
| S2 | At most 1 place that crosses for each 10,000 cells with surface, in the 12 models together, and at most 3 in any one of them |
| S3 | Every such place in the 24 models is repaired by cells of h/8 or larger |

### Better, with equally many triangles

| | Compared over the 12 models | Clear win for one side |
|---|---|---|
| B1 | Distance from the true surface, 99.9 %: geometric mean of the ratios | 0.8 or less |
| B2 | Bad cells after rounding, all models together | Half as many or fewer |
| B3 | Work, as time in C++, all models together | 0.8 or less |
| B4 | Thinnest turned sheet without holes | 0.8 or less |
| B5 | Models whose pieces or Euler characteristic differ from MS at h/2 | At least 2 fewer |

- **Why 1 in 10,000:** at this rate, repair at h/2 adds about a quarter to the work.
- **MS has to pass S1 as well,** and no crossings before rounding. If it doesn't, there is a fault in the prototype or in the proof, and the comparison stops until it is explained.
- **If MDC is better but not safe,** MS stays, and the result says how many places Ju and Udeshi's extra points (2006) would have to repair. Using them is a new decision for the owner.

## Checks of the comparison itself

- **MS without cleanup:** same number of triangles as the original prototype on the five old test shapes. The counts are taken and saved first.
- **The library's values** agree with the reference values of the 12 models (2.1e-16).
- **Crossing test:** known pairs (piercing, touching at a point, common corner and folded, common side and folded, one plane), and a mesh with one vertex pushed through the opposite side.
- **Planted errors in MDC,** each of which must be found: a cycle rule that differs between neighbors, one vertex per cell instead of one per cycle, no correction of the 18 cases,
  a quad with the wrong orientation.
- **A second look at the result:** pictures of the worst places of each method.

## Stages

1. The library, the crossing test and the saved test shapes, with their checks.
2. MS with cleanup, MDC and rounding, on the test shapes.
3. The 24 models, repair of the places, and the reference at h/2.
4. The rule, the result in this document, and the design updated.

Each stage goes to a fresh agent with a short brief. At most 4 processes, and commands that take about a minute. Large files are deleted when a stage ends.

## Not included

- Cells of different sizes, and the clustering of MDC that goes with them. Both methods allow it.
- Joining flat faces, names and materials, repair after rounding, C++ code of a mesher.
- Ju and Udeshi's extra points.

## Review by a fresh agent (2026-12-30)

The reviewer wrote trial versions of both methods and ran them on four shapes and five saved programs. Its numbers are indications, not results.

| Finding | Change |
|---|---|
| 1. The same cell size favors MDC. MS at 2h has as many triangles | MS runs at the size that gives equally many. The condition on triangles is gone, and MDC has to win at equal counts |
| 2. After rounding MS fails too, usually worse. The rule could choose a method that fails it | Safety is judged before rounding. Rounding is one of the five comparisons |
| 3. Smaller cells make the effects of rounding worse | Repair is tested only before rounding |
| 4. The rule for the diagonal caused crossings, since on flat faces noise decided | Folding diagonals are dropped first, and ties have a tolerance |
| 5. The repair test ignored new crossings in the patch, and its cost held only for h/2 | The whole patch counts, and the cost is given for each level |
| 6. Removing collapsed triangles wasn't a procedure | Four steps, the same for both methods |
| 7. 1 in 10,000 means none for small models | The 12 models are counted together, with a limit of 3 in any one |
| 8. Four quads at one side do occur, against the paper | The correction is part of the method |
| 9. The cleanup of MS lacked what defines it | Direction, test and the value 0 are stated |
| 10. Many tiny triangles hide errors | Points are spread by area |
| 11. Topology was compared with two different references | MS at h/2 for both |
| 12. The solver of MDC wasn't defined | Stated |
| 13. The test shapes and counts existed only in a temporary folder | Saved first |

## Changes after stage 1, before the first comparison (2026-12-30)

- **B2 counts bad cells instead of places.** Where errors are dense, places merge into a few large ones, so a worse mesh could have fewer places. S2 keeps counting places, since crossings are
  rare before rounding.
- **Piercing and touching are defined.**
- **The upright box** didn't lie on grid planes in the old test, although draft 2 said so. A second grid was added on which it does.

## Changes after stage 2, before the models ran (2026-12-30)

The two prototypes ran on the test shapes. That showed three places where the rule had two readings. **Where it does, a clear win counts only if it holds in both.**

- **B3, work.** MS works out slopes and free vertices for every cell of a block, also where no surface can be. How many of them a C++ mesher would skip isn't known. So B3 is measured with all cells,
  and with cells skipped by a steepness bound of 1.5. If that changes the mesh, a larger bound is used. (Seen before this was written: on q5C and q3C, MDC needs 0.78 and 0.79 of MS's values in the first
  reading. In the second, on one of them, it needs 1.11 times as many.)
- **B4, holes.** One reading is visible openings, the other is the right Euler characteristic on every one of 32 grids. The result is already known from the test shapes: MS wins the first clearly
  (no openings even at 0.3 h, the thinnest tried, against 1.1 h for MDC). In the second, MDC is right from 1.3 h and MS from 1.5 h, which isn't clear. **So B4 gives no win.**
- **Equal triangles:** up to three corrected sizes, until the counts are within 10 %.
- **B5, topology:** the reference is MS at h/2 only where MDC at h/2 agrees with it. Models where they differ are left out and listed.
- **MDC's cutoff is 0.05,** chosen on 7 shapes with 12 grids each: 10 places cross instead of 20, at the same distance from the surface.

- **MDC without the clamp is reported, but doesn't decide.** On the test shapes, keeping vertices inside their cells causes most of MDC's error. Without it, distance and edges are almost exact, but
  crossings rise from 0.7 to 7.6 for each 10,000 cells. On the models, its crossings and distance are measured once, at h.
- **Quads that fold with both diagonals** do occur: 3 of about 118,000 on the test shapes. The rule for the diagonal then compares both, as usual.
