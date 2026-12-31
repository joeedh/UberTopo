# The remaining corners, as built

This file says what was built for each step of [remaining-corners.md](remaining-corners.md), and where that differs from the plan. The numbers are in the
[evidence](remaining-corners-evidence.md).

## Step 0: two errors that exist already

Built on 2026-12-31.

The numbers and the changed results are in the [evidence](remaining-corners-evidence.md#step-0-as-built).

- **A point on an old edge** is moved to where the edge goes through the chamfer's plane (`Planner::along_edge`), as the plan says. It is moved only if the chamfer's plane would
  otherwise be missed by more than 2 lattice steps, 8 `float` steps, or a billionth of the coordinates.
  - The plan's trial did this only if the edge crosses the plane at more than about 6 degrees. That limit left 68 of the 76 random prisms wrong that the trial didn't repair. The other 8 had joined points.
- **Joined points:** a patch is refused if joining moves one of its points more than 3 steps out of a plane. The solver then goes on as before, usually with `point`.
- **Every new point is checked after rounding** (`Planner::in_place`): its chamfers, its faces, and the old edges that end there. This check covers `find_convex()` and the retry in `plan_and_edit()`, so
  neither has one of its own. It allows 4 steps on the lattice and 16 with `float`. Otherwise the refusal is `BadCorner`.
- **`float` had both errors too,** which the plan didn't know. A chamfer was up to 0.075 units off its plane.
  - Two triangles that differ by less than the merge distance now count as one plane, if the edge between them isn't selected. Before, two old edges could get the same end.
  - Points closer than 8 `float` steps become one, not 16.
- **The shared checks:** the end face as planned. The check for contact lines also took a narrow half of a divided face for another face, if rounding tilted it by more than 0.001. The limit is now 0.003.
- **Result:** no wrong result is left in about 320,000 random calls. One chamfer that the checks accepted is now refused. It is about 15 steps wide and was 3.4 steps off. With `double`, nothing changed.
- **Tests:** `test_ops_chamfer_lattice`. It has 2 seconds of cases in the push tier, and 20,000 random prisms with `--long`. Eleven deliberate mistakes in a copy of the code each made it fail.
- **Run in Release with clang-cl, all passed:** the short chamfer tests, `test_ops_chamfer_csg --long`, `test_ops_chamfer_lattice --long`, and the long sweeps of all four styles. Not run: the long versions of
  `test_ops_chamfer_corner`, `test_ops_chamfer_style_random` and `test_ops_chamfer_style_jumps`, other compilers, and sanitizers.

## Step 1: edges in one line, the solver

Built on 2026-12-31. `solve_corner()` handles a vertex in the middle of a straight edge. `ops::chamfer` went on refusing such a vertex until step 2.

### What was built

- **Two groups of faces** (`corner_ring.cc`): `make_ring()` accepts them if the caller asks for it, and only `solve_corner()` does. `solve_corner_style()` refuses them as before.
- **The edge across** (`end_of_edge_across()` in `corner_search.cc`) follows the plan's rule.
- **A dividing edge that nearly meets a corner of the step** ends there (`Divider::near_corner()` in `corner_divide.cc`).
- **Distances that cross** give `EdgesInLine` with the ID of the vertex, and nothing goes to the log.
- **`in_straight_edge()`** in `corner.h` is new. It says whether a vertex is in the middle of a straight edge, which faces are on each side, and which edges are the two parts. It works without a selected edge.
- **The operator** calls it in `Planner::solve()` and refuses.

### What differs from the plan

- **The limit for the edge across is 1.01 times the largest distance,** not exactly the distance. Many dividing edges run at 45 degrees and end at exactly 1, so rounding would have decided.
- **If two dividing edges end equally far from the vertex** on opposite sides, the one with the smaller edge ID counts. The plan didn't say. This gives a mirrored corner the mirrored result.
- **How near is "nearly":** two steps on the lattice, and two merge distances with `double` and `float`. On the lattice the merge distance doesn't count here, because it grows when the operator tries again.
- **All corners that dividing edges are moved to are found before the first cut.** The prototype looked for them after each cut. If two edges were close together, a cut along a moved edge changed what the next one met
  ([debugging entry](../../debugging/numerics.md#a-dividing-edge-ends-in-the-wrong-place-after-its-neighbor-was-moved)).
- **`EdgesInLine` for faces that are all in one plane** can't occur in `solve_corner()`. A selected edge there gives `FlatEdge`, and without one the answer is `NothingSelected`. This was so before.
- **The styles:** the solver has the new result only for `point`. Step 2 has to use it for all four styles. The tests check that `Flat` and `Square` still refuse, and that the operator refuses in all four.

### What step 2 has to know

- **Remove the refusal** in `Planner::solve()`, right after `corner_of()`. The four styles must all lead to `solve_corner()`.
- **Compare the distances before calling the solver.** On the lattice it accepts distances that cross by less than the merge distance, as the plan says. The solver's message is "the chamfers of the two parts of a straight edge
  cross", and the plan has another text for users.
- **Whether a vertex is in the middle of a straight edge depends a little on the distances.** Two faces count as one plane if their angle is smaller than the merge distance divided by the largest distance. So a retry with a larger merge distance can
  change the answer. For a vertex without a selected edge, pass the largest distance of the line to `in_straight_edge()`. With 0, only `ChamferCorner::flat` decides.
- **`in_straight_edge()` isn't a promise** that `solve_corner()` succeeds. Distances can cross, or an edge can be too far from the line where the planes meet.
- **The order of the sides:** the side with the smallest face ID comes first. Its faces go counter-clockwise from part `edges[0]` to part `edges[1]`, and the faces of the other side go back.
- **There is always one way at most,** and its name stays the same if all distances grow by the same factor. It changes if the distances become equal or stop being equal, so a saved choice falls back then.
- **A short part:** the edge across can end up to 1.01 times the largest distance along a part. If the part is shorter, `TooLong` is possible although an edge square across would fit. Step 2 tried it and [fixed it](#what-differs-from-the-plan-1).

### Tests

- **`test_ops_chamfer_line`** runs in 0.4 s in Release. The expected outlines are computed in the test, in the plane of each side, without functions of the solver.
  - Every row of the plan's table with its exact points, and 14 more cases like them. Each with the settings for `double`, `float` and the lattice, and with 8 orders of the IDs.
  - 6,000 random corners with convex and concave edges, in turned positions, with up to 3 dividing edges on each side. Half of the dividing edges are within 0.002 of square. In half of the `float` and lattice cases, directions are off as
    rounded coordinates make them.
  - For each corner: all outlines, the end face and its normal, new edges, planes of the points, length, the same bits from another start, the mirrored result, and `in_straight_edge()`.
  - Ties between dividing edges, how far a dividing edge is moved, wrong input, and faces that are tilted by 1e-5.
  - A corner is skipped if it is too close to a limit to say what is right: 240 of the 6,000, most of them on the lattice.
- **Changed tests:** the refusal in `test_ops_chamfer_corner_rules` now has distances that cross. `test_ops_chamfer_refuse` asks for the refusal in all four styles.
- **Deliberate mistakes:** 16 of 17 made a test fail ([list](remaining-corners-evidence.md#deliberate-mistakes)). The other one doesn't change any result.
- **Run in Release with clang-cl, all passed:** all short chamfer tests, `test_ops_chamfer_corner --long` and `test_ops_chamfer_style_random --long`. Not run: the other long chamfer tests, other compilers, and sanitizers. So the
  new test has no `san_slow` label yet.

## Step 2: edges in one line, the operator

Built on 2026-12-31. `ops::chamfer` chamfers edges with a vertex in the middle, also beside divided faces, in all four styles and with `double`, `float` and lattice coordinates. The rules for the line, for side A, for the
automatic material and for refusals are those of the plan.

### What was built

- **`chamfer_line.cc`** is new. It finds the line that each chamfered edge belongs to, with its unselected parts, and sets side A, the followed side and the areas (`read_lines()`, `follow_line()`, `use_line()`).
  - Vertices of the line without a selected edge are read too, but only for this. They don't become part of the plan.
  - Lines start from the chamfer with the largest distance, because the distance has a small influence on what counts as one plane. So the order of the input doesn't matter.
- **The style** at such a corner is always `Point`, and `could_be_flat()` skips it.
- **Distances that cross** are refused before the solver is called, with the plan's message.
- **`chamfer.h`** describes side A, the automatic material, the styles and the refusal as they are now.

### What differs from the plan

- **All faces on a side get one plane for the solver,** that of the largest face (`make_straight()`), and dividing edges keep their own direction in it. The plan didn't have this. Without it, the direction of an edge between two
  nearly coplanar faces was up to 0.019 off, and the solver refused good corners
  ([debugging entry](../../debugging/numerics.md#a-divided-face-makes-the-corner-solver-refuse-an-edge)).
- **Almost equal distances on one side of a line become equal:** those that differ by at most one lattice step, or by four `float` steps, or by a billionth. Otherwise chamfers that are meant to be equal could cross by a rounding error. This is
  done for the whole line at once. At one vertex alone it bent the chamfer, because its other end kept the old distance.
- **The edge across can be square** (`ChamferCorner::square`). This answers the open question of step 1: a part of length 1.005 with distance 1 was refused as `TooLong`, because the edge across followed a dividing edge past the end of the part. If a part
  is too short, the corners at its ends are now solved again with the edge across at the vertex. Only if that doesn't fit either is the call refused. The suggested scale is the better one of the two.
- **`in_straight_edge()` allows edges to be out of their faces' planes** by the flat angle of the corner. Otherwise rounding broke lines on the lattice. `solve_corner()` is as strict as before.
- **Values of the edge across:** it gets those of a dividing edge only if the two followed halves are neighbours. With a wedge between them, it gets defaults.
- **The retry on the lattice** keeps the lines, sides and distances of the first plan. If joining close points makes a corner straight that wasn't before, that try ends with `BadCorner`, and the call returns the first refusal.
- **The tolerance for narrow end faces in the shared checks** is 5 rounding steps, not 4. One of 300,000 `float` results missed the old limit by 6%.
- **The sweep has divided bodies already.** The plan had them in step 5.

### Limits

- **Exactly flat faces that rounding has tilted.** The angle up to which two faces count as one plane comes from how far their corners are from flat. If all faces of a line are exactly flat, as triangles always are, that angle is almost 0. On a turned lattice
  body, two triangles that divide a flat side can then count as two planes.
  - Such a vertex is handled as an ordinary corner, as it was before step 2. Usually the chamfer is right. But the line ends there, so side A and the material can differ between the parts, and rare cases are refused
    ([numbers](remaining-corners-evidence.md#bodies-with-edges-in-line)).
  - A looser test changed the results of ordinary corners in the prototype, so the plan ruled it out.
- **An end face only a step or two wide** can be refused with `Edit` on the lattice. This is rare: at most 3 of 300,000 calls.
- **Strict bodies:** if a complex takes only exactly flat faces, rounding can refuse a chamfer with "this face wouldn't be flat after rounding", as at other corners.
- **The corner log doesn't have `square`.** A logged corner of this kind is solved again without it.

### What the next steps have to know

- **Step 3, open sheets:** a line stops at a rim, because `read_other_ring()` wants two faces at every edge. If a line should go on along a rim or through a vertex on it, that is the place to change.
  `make_straight()` expects two groups of faces and must not see the stand-in plane.
- **Step 4, several fans:** a line also stops at a vertex with several fans. `corner_at_` gives one corner for each vertex, and `follow_line()`, `check_lengths()` and `Follow` use it.
- **Both:** `Expected` in `tests/support/chamfer_sides.h` computes side A and the followed side without the operator's code. It has to learn the new rules too.

### Tests

- **`test_ops_chamfer_in_line`:** every case that the plan lists.
  - The rows of the plan's table on a real body, in four styles with the same hash.
  - Side A for all six orders of the three vertex IDs, also with one part selected and with `side_a` on one part, on two that disagree, and on the outer two of three.
  - The followed side with divided faces, wedges, unselected parts, equal areas, and three parts in all combinations.
  - Crossing distances, short parts, marks of dividing edges, UVs, seeds, and the order of the input.
- **`test_ops_chamfer_in_line_random`:** random divided boxes and prisms, 100 for each kind of coordinates and 4,000 with `--long`. Each refusal needs a reason that the test finds by itself.
- **Changed tests:** `test_ops_chamfer_refuse` now chamfers what it had refused. `test_ops_chamfer_sweep` has a divided box and a divided L. `test_ops_chamfer_line` covers `square`.
- **The shared checks** (`wrong_result` in `chamfer_run.h`) have the new rules for side A and the followed side. Where rounding decides whether faces are in one plane, a result may fit either reading. They still undo and redo every chamfer
  and compare the content hash.
- **Deliberate mistakes:** 19 errors, each in a copy of the code, all made a test fail ([list](remaining-corners-evidence.md#deliberate-mistakes-in-the-operator)).
- **Run in Release with clang-cl, all passed:** all 16 short chamfer tests in `ut_tests_ops`, `test_ops_chamfer_sweep --long --style automatic` and `test_ops_chamfer_csg --long`. The new random test ran as a separate program with far more
  bodies than `--long` has. Not run: the long sweeps of the other three styles, the long versions of the other chamfer tests, other compilers, and sanitizers.
