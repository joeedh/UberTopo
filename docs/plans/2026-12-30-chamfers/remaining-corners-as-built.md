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
- **The corner log didn't have `square`.** Step 3 added it.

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

## Step 3: open sheets

Built on 2026-12-31. A chamfer can end at the rim of an open sheet, in all four styles and with `double`, `float` and lattice coordinates. Straight rims on the lattice, which the plan left open, work too, so
the refusal that the plan had as a fallback isn't needed.

### What was built

- **The ring has a gap.** `read_ring()` walks around the vertex, and at a rim it goes back to the start and walks the other way. `ChamferCorner::open` is the index of the gap, and `CornerPlaneKind::Rim` with the vertex's ID is the name of its plane.
- **The solver makes the stand-in plane** (`rim_normal` in `corner_ring.cc`) as the plan describes. The tests for faces that cross leave it out, and no end face uses it.
- **`OpenEdge` now means** that a selected edge is itself part of the rim. The message names that edge.
- **New edges at a rim** get the marks and other values of the old rim edge, on the face that the chamfer or end face follows.
- **Lines go on along a rim** if only two planes meet at the vertex, counting the gap. Rim edges have no side A of their own and don't count as the edge with the smallest ID.
- **The corner log** has the gap (`open` and its index) and `square`, as optional words at the end of a line. Older lines can still be read.

### Straight rims on the lattice

Rounding bends a straight rim a little, and then `a × b` is only rounding error. Three things together solve it (`straight_rim()` and `corner_of()` in `chamfer_plan.cc`):

- **The line:** a rim counts as straight if it bends by no more than rounding allows, from the lengths of its two edges. Both edges then get exactly the direction of the line through their far ends.
- **The faces beside it:** their normals are turned so that both faces contain this line. The sum that gives the plane's direction then has no part from rounding.
- **Nearly parallel faces:** if the two normals still differ only by rounding, they are made equal or exactly opposite. A Z-shaped sheet needs this, because the sum is zero there.

The sheet of the review gives the points of `double` within 0.001 units in all 1,200 calls, and none is refused ([numbers](remaining-corners-evidence.md#straight-rims-on-the-lattice)).

### What differs from the plan

- **The gap is joined with every group in its plane,** not only with its neighbours. Otherwise some block bodies were refused with `NoWay`, where a face on the other side of the vertex lies in the gap's plane. In such a joined group, the
  real faces give the name and the exact normal.
- **`PlanFace::rounding`** is new: how far rounding can have turned a face. The existing `unsure` is almost zero for faces that are exactly flat, but rounding turns those too.
- **The choice between several ways** needed no new rule. A sheet has no solid side, so only the length of the new edges decides between several ways.
- **The refusal test** for `OpenEdge` was rewritten, because a corner at a rim isn't refused any more.
- **The sweep has open bodies already.** The plan had them in step 5.

### Limits

- **A rim that is really bent,** but by little more than rounding, is not straight. Its plane then follows the bend, and the result can jump by more than the chamfer's width. The plan names this limit.
- **`FoldedFaces`:** if the two faces at the ends of a rim lie in the gap's plane and have opposite fronts, the gap can't match both, and the chamfer is refused.
- **Several ways of nearly the same length:** the lattice can take another way than `double`, as at closed corners ([numbers](remaining-corners-evidence.md#random-fans-with-a-straight-rim)).
- **Very thin fans:** where neighbouring faces differ by less than 0.1 in their normals and the body is small, 8 of about 13,300 lattice results failed the shared checks, mostly with "a chamfer follows the wrong face". Step 4 showed that
  [the results are right](#very-thin-fans-from-step-3) and the checks were too strict.

### What step 4 has to know

- **`read_ring()` reads one fan** and refuses if it hasn't seen every edge at the vertex. `PlanCornerRing::open` is already kept by ring, and open and closed fans can be handled the same way.
- **The name of the gap's plane is the vertex's ID.** Two open fans at one vertex would have the same name for two planes. Whether new elements could then get the same ID has to be checked. If so, the name needs one more part.
- **Everything that is looked up by vertex** has to be by fan: `corner_at_`, `Follow`, and the chosen ways and styles.
- **`Expected::meeting()`** in `chamfer_sides.h` says "not straight" if there are more than two rim edges at a vertex. That matches the operator, whose lines stop at several fans.

### Tests

- **`test_ops_chamfer_rim`** (new, 7 s, and 93 s with `--long`):
  - Every row of the plan's table, with points worked out by hand, in four styles.
  - A straight rim, a Z-shaped sheet, and one of triangles at 200 angles, the lattice compared with `double`.
  - Random hulls, divided boxes and prisms without some of their faces, compared with the closed body. The missing faces have no chamfered edge and don't touch each other, so all other faces must be the same.
  - Lines behind a rim with shuffled IDs, all sets of edges at a corner of six faces without one of them, ways chosen by name, marks, towers without a bottom, `FoldedFaces`, the solver with a gap, and the log.
- **`test_ops_chamfer_sweep`** also has open bodies: 6 in the short run and 200 in the long one, with one to three faces removed.
- **`--part i/n`** makes the sweep use every n-th body. All bodies are still made, so that the random numbers stay the same. In the short run, the counts of three parts add up to the whole.
  CTest has four parts for each style instead of one long run.
- **The shared checks** know the gap, rim edges and lines behind a rim, without using the operator's code. They also know now that outside is where the body isn't solid. Before, they took the front of the face with the smaller ID. That was wrong for a closed box
  inside an open one.
- **Deliberate mistakes:** 16, each in a copy of the code, and each made `test_ops_chamfer_rim` fail ([list](remaining-corners-evidence.md#deliberate-mistakes-at-rims)).
- **Run in Release with clang-cl, all passed:** all 17 short chamfer tests in `ut_tests_ops`, and `test_ops_chamfer_csg --long`. `test_ops_chamfer_rim --long` and the open bodies of the long sweep passed in separate programs with the same code.
- **Not run:** the long sweeps as a whole, the long versions of the other chamfer tests, other compilers, and sanitizers. So the time of one part of the sweep isn't measured.

## Step 4: several fans

Built on 2026-12-31. A chamfer can end at a vertex where several groups of faces touch only in that vertex, in all four styles and with `double`, `float` and lattice coordinates. `SeveralFans` is removed.

### What was built

- **Each fan with a chamfered edge is a corner of its own.** `read_corner()` finds these fans, `read_ring()` reads one of them, and `ring_at(vertex, edge)` finds the ring of an edge. `Plan::corners` is sorted by the vertex's ID and then by the fan's
  smallest face ID, so the rings at one vertex are next to each other.
- **Fans without a chamfered edge aren't read.** They can have curved edges or edges with three faces, and they don't change. A wire at the vertex is still refused.
- **The old vertex stays** if a fan without a chamfered edge uses it, or if a fan has a point in exactly the same place. `ChamferResult::Corner::vertex_stays` says so and is the same for all fans at the vertex.
- **Settings for a vertex:** a style and a material count for all fans. A chosen way goes to the fan that has all its faces and edges. If no fan has them, or the name is empty, it goes to all fans.
- **The gap's name** at a rim is still the vertex's ID. The ID of every new vertex, end face and patch also contains a face or edge of its own fan, so two open fans at one vertex can't get the same ID. The test counts the IDs.

### What differs from the plan

- **Lines:** the plan lets a line go on through a vertex if the line's own fan has two groups of faces there. As built, a chamfer must also end in this fan at the vertex. Otherwise the line stops there, as before.
  - Without this rule, chamfers that don't touch such a vertex would have changed: 280 of 1,500 bodies made for this case got another side A or followed another face.
  - Before step 4, chamfers that do end there were refused, so nothing that worked has changed.
- **The vertex stays in a common case** that the plan doesn't name: only one part of a straight edge is chamfered, and something else touches its end. The end face has a point exactly there.
- **`fell_back`:** if a name has the planes of one fan, but that fan has no such way, only that fan reports it.

### Very thin fans, from step 3

All 8 results are right, and the checks were too strict. For each, the same chamfer with `double` follows the same faces, and the points agree within 0.7 to 6 steps.

- **Seven cases** (seeds 673, 3758, 4222, 4769, 6333, 7890 and 14452): the check took the gap to be in one plane with the face beside it if they differed by less than 5 times the rounding. They differ by 2.7 to 4.7 times the rounding, so both
  readings are possible. The check now accepts either, as it already did for other pairs of faces.
- **One case** (5958): a contact line crosses the edge between two halves of a divided face, which rounding has tilted against each other by 0.0068. The check allowed 0.003. The new edge lies within half a step of both planes. The check now asks whether
  the edge lies in the plane of the face that the chamfer is measured on.
- **A third kind turned up in more seeds,** also with `double` and with the code of step 3: if the gap lies in one plane with a face that isn't beside it, an old edge can go on along its line behind the vertex. The check didn't know that. With a real face
  in the gap, the results have the same faces.
- **Afterwards,** 120,000 seeds of random thin fans gave no failure. Another 40,000, with faces exactly in one plane, gave one (seed 30125). There the test program's own face is bent by 3.7 steps, and `double` refuses it as
  `BentFace`. The 16 deliberate mistakes of step 3 are still found with the changed checks.

### Limits

- **Chamfers of two fans that touch or cross** are refused with `Edit`, also if each of them fits alone. The plan says so.
- **Merged points on the lattice:** if an edit fails because new points are too close together, the operator tries again and merges such points, for the whole body. So a fan can get a slightly different corner if another fan needs this. It happened in 5
  of 26,884 bodies. Two corners far apart have always affected each other in this way. All five results pass the checks.
- **A line that stops** at a vertex with several fans makes side A and the followed face depend on where chamfers end. In the same body, chamfering one more part of the line can switch them.

### What step 5 has to know

- **The sweep has touching blocks already,** besides the divided and open bodies of steps 2 and 3: 3 in the short run and 50 in the long one. The plan had them in step 5.
- **Still to do:** the divided box in `test_ops_chamfer_csg`, the run with `-DUT_WHOLE_SWEEPS=ON`, and the times of the sweep's parts. `test_ops_chamfer_fans` takes 216 to 386 s under sanitizers in CI.
- **Two mistakes from the list in the plan** belong to step 4 and were tried: the vertex is removed although a fan uses it, and only some of the fans are read.

### Tests

- **`test_ops_chamfer_fans`** (new, about 11 s on a machine that was three times as slow as usual):
  - Two cubes that touch in a corner, closed or with a rim at the corner, with all sets of their six edges.
  - A cone on a box's edge: one part, both parts, an edge of the cone, or both. The box's chamfers must be the same as without the cone. Also a line that stops at a cone.
  - A fan with a curved edge and one of three triangles at an edge, which stay as they are.
  - Styles, materials and ways for a vertex with two fans, and two chamfers that touch each other.
  - Random pairs of bodies, open and closed. Each has to get the same faces as alone, bit for bit: 20 pairs, and 500 with `--long`.
- **Changed tests:** `test_ops_chamfer_refuse` now chamfers two boxes that touch. `test_ops_chamfer_material` and `test_ops_chamfer_in_line_random` work by fan.
- **The shared checks** look for fans, kept vertices and the vote for a patch's material without using the operator's code. Every chamfer is still undone and redone.
- **Deliberate mistakes:** 15, and all are found ([list](remaining-corners-evidence.md#deliberate-mistakes-with-several-fans)).
- **Run in Release with clang-cl, all passed:** all 18 short chamfer tests in `ut_tests_ops`, and `test_ops_chamfer_csg --long`. The touching blocks of the long sweep (100 of them, in all styles) and `test_ops_chamfer_fans --long` (2 minutes on the slow machine) passed in separate programs with the same code.
- **Not run:** the long sweeps as a whole, the long versions of the other chamfer tests, other compilers, and sanitizers.

## Step 5: sweeps and documents

- **Most of it came with steps 2 to 4:** the sweep has divided boxes, open bodies and touching blocks, and all deliberate mistakes that the plan lists for step 5 were tried and found.
- **`test_ops_chamfer_csg` has a divided box:** all edges of the box, or some of them, are chamfered, with up to five points that divide its edges and faces. The Booleans cut the same wedges from the box without divisions. The volumes must agree, and
  the chamfered body must have every point of the Booleans' result. 4 boxes, and 60 with `--long`.
- **One wedge for each whole edge:** with a wedge for each part, rounding tilts the wedges slightly against each other, and one of 60 boxes kept a sliver whose points are 33 steps from the chamfer's corner, though within 0.01 steps of its plane.
- **Two bodies that touch in a vertex** have the same volume and area as both of them chamfered alone: 29,898 random pairs in all three kinds of coordinates, closed and open. One lattice pair has two faces less than the bodies alone: points that are one step
  apart became one ([merged points](#limits-2)).
- **The long sweep** (all 16 parts, seeds as in CTest) passed in Release with clang-cl: about 138,000 chamfered bodies, none refused only because of the lattice's step. Each part took 132 to 173 s with eight at a time.
- **All other long chamfer tests** passed too, except that `test_ops_chamfer_lattice --long` rejected one of 20,000 prisms (lattice, seed 2539). The chamfers were right, within 0.65 steps of their planes, and the check was too strict:
  - Two walls with a bend of 0.005 (0.3°) meet at a vertex where the divided top has a narrow half. The operator has one limit for all faces at a vertex, which the narrow half raises, so it counts the two edges as one line with one side A.
  - The check looked only at the two walls, and its limit was 0.00498. Now it also takes the most tilted face at the vertex. Where rounding leaves both readings open, it still accepts only a result that fits one of them as a whole.
  - Afterwards, 32,000 more lattice prisms and 12,000 with `float` passed, and three deliberate mistakes about side A and the areas were still found.
- **Not run:** other compilers and sanitizers.
