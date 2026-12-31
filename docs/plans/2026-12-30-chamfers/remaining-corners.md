# The remaining corners of stage 3

Status: **draft 2 (2026-12-31), reviewed. Step 0 is built, steps 1 to 5 are not.** This is the plan for the three kinds of corners that `ops::chamfer` still
refuses: `EdgesInLine`, `OpenEdge` and `SeveralFans`. It replaces their rows in the table "Special corners" of
[the main plan](../2026-12-30-chamfers.md#special-corners).

- **Marks:** [run] was shown by a program, [read] was seen in the code, [assumed] was not checked.
- **The prototype** is a changed copy of `source/ubertopo/ops/chamfer/`, outside the repository. The checks after each call are those of
  `tests/support/chamfer_run.h`: planes, old faces and edges, full validation, regions and solids, undo and redo.
- **Words used here:**
  - A *part* is one of two edges that lie in one straight line and meet at the vertex.
  - A *dividing edge* is an unselected edge between two faces in one plane.
  - The *rim* is made of the edges that have one face.
  - A *fan* is a group of faces around the vertex that are connected by edges at the vertex.
  - A *step* of the lattice is the distance between two neighbouring coordinates.
- **Evidence for the review:** [remaining-corners-evidence.md](remaining-corners-evidence.md).

## Main decisions

- **Edges in one line:** the existing solver handles them after a small change. It has to accept two groups of faces, not only three or more [run].
- **One part selected, or different distances:** an end face across the edge closes the step. This works in every case except distances
  that cross, which stay refused.
- **Open sheets:** a stand-in plane through both rim edges closes the ring. It gives the same result as ending the chamfer on the rim edges, also
  if they are slanted [run]. The tests for faces that cross must leave it out.
- **Several fans:** each fan with a selected edge is solved alone. The old vertex stays if another fan still uses it.
- **Corners that work today don't change.** With `double` and on the lattice, the prototype gave the same content hash as the current code for about 2,800 random
  bodies each [run]. Three prisms differed, because the prototype's test for "in one line" was too loose. Step 2 has a stricter one.
- **Two errors on master come first.** On the lattice, a chamfer can be up to 30 steps off its plane today, also in closed bodies without these corners [run]. See
  [step 0](#step-0-two-errors-that-exist-already).

## Edges in one line

### Results

The body in this table is a box with its front at y = 0, its top at z = 5 and a vertex at (4, 0, 5) in the middle of the top front edge. A
distance pair is (front, top). All rows are [run] with `double` and on the lattice, in the styles automatic and `point`. For `flat` and `square` see
[below](#the-four-styles).

| Case | New points | End face |
|---|---|---|
| Both parts, distance 1, no dividing edge | (4, 0, 4), (4, 1, 5) | none |
| The same, top divided square across | the same two; the dividing edge ends at (4, 1, 5) | none |
| The same, dividing edge slanted to (6, 6, 5) | (4.33, 0, 4), (4.33, 1, 5) | none |
| The same, front and top both divided at a slant | (3.6, 0, 4), (4.33, 1, 5) | none |
| The same, three dividing edges on top | (4, 0, 4) and one point for each dividing edge | none |
| Only one part | (4, 0, 4), (4, 1, 5), and one at the old place (4, 0, 5) | a triangle |
| Distances 1 and 1.5 | (4, 0, 4), (4, 1, 5), (4, 0, 3.5), (4, 1.5, 5) | one with four corners |
| Distances (1, 1) and (1, 1.5) | (4, 0, 4), (4, 1, 5), (4, 1.5, 5) | a triangle |
| Distances (1, 1.5) and (1.5, 1): they cross | | refused |

A slanted dividing edge adds one more point to the rows with an end face, unless it ends in one of the points listed.

### Geometry

- **Two faces, not one.** With equal distances, the two chamfers lie in one plane and an edge runs across between them. So each chamfered edge has its own
  face, ID, material and values, as in all other results.
- **The edge across goes to the end of the dividing edge.** On each of the two faces, it ends where the dividing edge nearest to the vertex meets the contact
  line.
  - If only one of the faces is divided, both ends of the edge across are at that position along the edge.
  - Without a dividing edge, or if it ends farther from the middle than the chamfer's distance, the edge goes square across at the vertex.
  - Without this rule, a slanted dividing edge would leave a short extra piece of contact line between its end and the edge across [run].
- **An end face is always square across the edge, at the vertex.** The planes for it are in the solver's list already [read].
- **A dividing edge that nearly ends in a corner of the step ends there.** "Nearly" means within two merge distances or two lattice steps, whichever is larger.
  - If the operator tries again and joins points that are farther apart, this limit stays the same (finding 6).
  - Without this rule, `Edit` refused 4% (`float`) and 7% (lattice) of the random boxes with an end face. With it, none [run].
  - It applies only at corners with two groups. If it applied everywhere, 3 of about 980 ordinary bodies would change with `float` [run].
  - Two dividing edges can end in the same corner. The result is valid [run].
- **Distances that cross** are larger on one face for one part, and larger on the other face for the other part.
  - The solver finds no way, because it allows one end face and this needs two triangles that touch in a point.
  - The operator compares the distances itself and refuses them before it calls the solver. On the lattice, the solver accepted 11 of 227 such corners, because it joined the
    points, and the chamfers were off their planes [run].
  - A body with two such triangles, made by hand, is valid [run]. So it could be built later, with lists of end faces.
- **The old vertex is always removed.** If one part stays, a new vertex with a new ID is at the same place. This is how `point` works today [read].

### The four styles

- **The corner counts as `Point` in every style,** with `why` = `None` and `fell_back` = false, like a corner with one chamfer. A patch has nothing to fill between
  two chamfers in one line. So all four styles give the same result.
- **This needs a rule, because the solver for `flat` and `square` accepts these corners too.** In the prototype it closed every row of the table, but it gave the
  points other IDs, listed no ways, and left the short extra piece at a slanted dividing edge [run].
- **`flat_for_rounding`** must not try `Flat` for these corners. `could_be_flat()` counts selected edges only, so it needs a condition.

### Side A and the distances

- **The current default is wrong for parts.** Without `side_a`, side A depends on which end of an edge has the smaller ID [read]. So two parts of one line
  get opposite sides A whenever the shared vertex has the smallest or the largest ID of the three. With (1, 2) for the whole call, the distances then cross.
  - It happened in 227 of 1,000 random boxes, and in none with the prototype's rule for selected parts [run].
- **The line.** The rules for side A and for the material look at the whole straight line that an edge belongs to, not only at its selected parts.
  - From the edge, go on through a vertex if the fan there has exactly two groups of faces by the solver's own test. The line then continues with the only other edge between
    the two groups. A looser test of angles changed ordinary corners in the prototype [run].
  - Stop everywhere else: at a fan that can't be read (an edge with more than two faces, a curved edge, a bent face), at an edge that was passed already, and until step 3 at a rim.
  - Unselected parts belong to the line, so that the result for one part doesn't depend on which others are selected (finding 3). Nothing that works today changes, because a selected edge
    that goes on in a line is refused now.
- **The two sides of a line** are the two groups at each vertex that it passes. They are the same two sides along the whole line, whatever the fronts and IDs of the faces are.
- **The rule for side A:**
  - If selected parts of the line have an explicit `side_a`, the parts without one use the same side as the explicit part with the smallest edge ID.
  - If there is none, all parts use the side where the edge with the smallest ID in the line has side A by today's rule.
  - An explicit `side_a` is never changed, also if two of them disagree. Then the distances may cross.

### Which face a chamfer follows

- **Automatic compares single faces today,** so a dividing edge changes the material [run]:
  - On a box 8 × 6 × 5, the chamfer follows the top (48 against 40). If the top is divided in two, both parts follow the front (24 against 40).
  - On a box 8 × 6 × 4 whose top is divided into 36 and 12, one part follows the top and the other the front.
- **The rule** (not in the prototype): automatic compares the total areas of the two [sides of the line](#side-a-and-the-distances). Every selected part then follows its own face on
  the winning side. A line can be a single edge, and that gives today's result.
  - A side has the two faces beside each part, selected or not, and all other faces of its groups at the vertices that the line passes. So a wedge between two dividing edges counts,
    although it touches the line only in one vertex.
  - Each face counts once. The areas are added in the order of the face IDs, so that the sum doesn't depend on the input.
  - Sides are equal if they differ by at most 1e-9 of the larger one, as today. Then the side with the smallest face ID wins.
- **An explicit material on an edge** counts for that edge only. Its faces still count for the areas of the sides, so it changes nothing for the other parts. `Custom` picks the face
  by the same rule as automatic.
- **What the rule doesn't cover:** divisions that don't reach the line. If a roof is divided parallel to the chamfered edge, only the strip beside the edge counts, as today.

### Values and marks

- **UVs work without a change.** The existing check of all corners, with a separate map on every face, passed for 954 random boxes with `double`. About two
  thirds of them have a corner of this kind [run].
- **The edge across** gets the values of the dividing edge if the two chamfers follow the two halves, so a seam goes on across the chamfer. If both follow the
  same face, it gets defaults [read].
- **Several dividing edges can lie between the same two followed faces** only if a face touches itself around the vertex, which isn't possible in one fan. So
  `between()` needs no change [assumed].
- **An end face** is chosen by the existing vote and unfolded about its longest edge with that chamfer [read].

### Refusals

- `EdgesInLine` stays only for distances that cross by more than a step of the lattice, or by more than the merge distance. The message: "two parts of a straight edge have distances that cross; give both parts the same distances".
- `FlatEdge` stays for a selected edge between two faces in one plane.

## Open sheets

### Results

| Case | What happens | Evidence |
|---|---|---|
| Two walls, level rims | Each contact line ends on its wall's rim. A new rim edge joins the two ends | [run] |
| Slanted rims, uneven distances, or a wall that turns back sharply | The same. Each end is where the contact line meets the rim edge | [run] |
| One wall goes on straight past the end of the edge | A triangular end face, so the rim runs where it did before | [run] |
| Three or more faces at the vertex | As in a closed body. The stand-in plane is one more face of the ring | [run] |
| Rim edges in one line | The same, with the plane described below. On the lattice this isn't solved yet (finding 2) | [run] with `double` |
| The rim lies in one plane with a neighbouring face | Both are one group, and the rim edge is treated like a dividing edge | [run] |
| The rim edge itself is selected | Refused as `OpenEdge` | [read] |

### Geometry

- **The stand-in plane contains both rim edges.** So a contact line on a face at the rim meets the stand-in plane exactly on the rim edge. That is why no
  special case is needed for slanted rims.
- **Its direction:** for the last rim edge `a` and the first one `b`, counter-clockwise, its normal is `a × b`. If a neighbouring face lies in the same plane with the opposite normal,
  the normal is turned.
- **If the rim edges are in one line,** the plane contains the line and the direction that points away from both faces at the rim.
  - That direction is minus the sum of the two directions that point from the rim into those faces. If the sum is zero, it is the normal of the first face.
  - "In one line" must mean "as straight as rounding allows": `|a × b|` is at most two rounding steps × (1/length of `a` + 1/length of `b`), and at least 1e-9.
    The fixed limit of 1e-4 in the prototype is too large for `double` and too small for the lattice (finding 2).
  - The solver refuses edges that are more than 1e-4 away from their plane. So both rim edges have to be turned into the plane before it gets them [run].
  - A rim that is bent by more than that is a real bend, however small. The result can then jump by more than the chamfer's width compared with a straight rim. This is a limit.
  - The sum of all normals, as in the main plan, fails if it is zero or lies along the rim. That happened in 6 of 1,000 random block bodies [run].
- **The stand-in plane is left out of the tests** for outlines that aren't simple and faces that cross. Nothing is there, so nothing can cross it. With the
  tests, 4 of the same bodies were refused as `FacesCross` although they are fine [run].
- **It is never an end face's plane,** and it never gives a group its name or its smallest ID.
- **It counts as a face** for the limit of 12 planes at a mixed corner.
- **A line can go through a vertex at a rim.** If a face beside one of two parts is missing, the stand-in plane lies in the plane of the other face. The corner has two groups, so the rules for
  side A and the material apply. The prototype didn't do that, which explains one of its four failures (finding 5).
- **Odd rims behave** [run]: walls almost folded back onto each other, and two walls whose fronts disagree, give a valid result. Chamfers wider than the walls are refused as `TooLong`, and edges with
  three faces as `ManyFaces`.
- **Material side:** an open sheet has none, so `CornerMaterial::None` is used. Then only the length of new edges decides between several ways.

### The four styles

- **All four work,** and `flat` and `square` build their patches as in a closed body. Of about 1,950 random open bodies with several selected edges, 5
  had a corner at the rim where the style didn't fit, and `point` was used [run].
- **With one selected edge** the corner is `Point`, as everywhere.

### IDs, values and marks

- **`CornerPlaneKind` gets the value `Rim`,** with the vertex's ID, after `Patch`. In any other place it would change the IDs of new points and what `is_end()` returns [read]. It is part of the hash for a new point's ID and appears in the names of ways, so that a way can
  be chosen by name.
- **The rim has no face.** The new rim edge has one face, which is the chamfer, an end face, a patch face or a trimmed old face.
- **The new rim edge gets the values of the old rim edge** of the face that the face beside it follows [run]. `between()` finds it, if the open sector counts as a
  neighbour.
- **The two rim edges keep their IDs** and get shorter or longer along their lines.
- **UVs** passed the same check as above in about 2,700 random open bodies [run].

### How reliable it is

About 2,630 random open bodies for each kind of coordinates passed the checks. The lattice had four [failures](remaining-corners-evidence.md#rims), which finding 5 explains [run].

## Several fans

- **Each fan with a selected edge gets its own ring,** open or closed. All cases below are [run] in all styles and with all three kinds of coordinates:
  - two cubes that touch in a corner, with one, two or three edges selected on one cube, or on both;
  - a cone that stands on the middle of a box's edge, with one part, both parts, an edge of the cone, or a part and an edge of the cone selected.
- **The old vertex stays, with its ID,** if it is still used:
  - by a fan without selected edges, or
  - because a solved fan has a point at exactly that place. Otherwise there would be two vertices in one place.
- **At a vertex with one fan** nothing changes: a point at the old place still gets a new ID.
- **Two chamfers of different fans can still hit each other** farther out, or have new points in the same place. The check at the commit finds that, as for all other parts of the body. A pyramid whose tip and a room's corner got the same new point was refused with `Edit` [run].
- **Lookups:** the plan finds a ring by its vertex today. It has to use the vertex together with the face or the edge. A face is at a vertex only once [read], so
  this is unique.
- **Checks of edges and faces** apply only to the fans with a selected edge. So a fan that isn't touched can have curved edges, or edges with three faces [assumed].
- **Settings for a vertex:** a style and a material apply to all its fans. A chosen way applies to the fan that has the planes in its name. The other fans use
  their best way and don't report `fell_back`.

### What the result says

- **`ChamferResult::corners` has one entry for each fan,** sorted by the vertex's ID and then by the fan's smallest face ID.
- **New field `Corner::vertex_stays`:** the old vertex still exists.
- **`Corner::verts`** contains the old vertex's ID if one of the fan's points is that vertex.
- **`closing`** still has at most one end face.

### Refusals

- `SeveralFans` is removed, since nothing returns it any more. The command of stage 4 isn't built, so no caller depends on it [assumed].
- `WireEdge` stays for any wire at the vertex, also one outside the solved fans. The wire would be left hanging where the corner was.
- `ManyFaces` stays for an edge with three or more faces in a fan that is solved.

## Steps

Each step is for one agent and ends with a green push tier. After steps 1 to 5, the content hashes of a fixed set of ordinary bodies must be the same as before the step. The set
needs at least 4,000 closed bodies of each kind with `float` and on the lattice, because the prototype's snapping changed only 1 to 3 in 4,000 [run].

### Step 0: two errors that exist already

This step is independent of the rest and should be merged on its own, because the errors are on master. Both occur with a closed body on the lattice [run].

- **A dividing edge gets a wrong direction.** `edge_direction()` replaces it by the line where the planes of its two faces meet. If they are almost in one plane, that line is mostly rounding error, and the new
  point leaves the chamfer's plane when it is moved to the real edge.
  - Fix: put the point where the real edge meets the chamfer's plane, if that is more than two steps from the solver's place. With `double`, compare with the merge distance, or ordinary results change in their last digits [run]. In a trial, this repaired all 99 wrong runs with the test body and
    14 of 17 wrong random prisms. The step has to explain the other 3.
- **Joined points are accepted anywhere.** If nothing fits, `find_convex()` and the patch solver join points up to 16 steps apart, and nobody checks how far those are from their planes.
  - Fix: accept such a result only if every point is within three steps of all its planes. Otherwise go on as if it didn't fit. The operator's own retry in `plan_and_edit()` needs the same check.
- **Tests:** the two bodies in the [evidence](remaining-corners-evidence.md#two-errors-on-master), and random prisms with a divided top.
- **The shared checks:** an end face may miss the vertex by 4 × (its farthest point's distance from the vertex) / (its narrowest width) steps, and at least by what is allowed now. Rounding explains all 28 larger
  misses in 20,000 prisms this way.
- **The hashes** of a few lattice and `float` bodies change here, on purpose. The step lists them.

#### As built (2026-12-31)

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

### Step 1: edges in one line, the solver

- `corner_ring.cc`: accept two groups, but only for `solve_corner()`. `solve_corner_style()` still answers `EdgesInLine`, so that no caller gets the other points and IDs. `CornerCode::EdgesInLine` stays for a corner whose faces are all in one plane.
- `corner_search.cc`: the place of the edge across, for a loop with two chamfers in one plane.
- `corner_divide.cc`: a dividing edge ends in the corner that it nearly meets, only with two groups.
- `corner.cc`: if a corner with two groups has no way, the code is `EdgesInLine`, not `NoWay`, and nothing goes to the log of refused corners.
- A function that says whether a corner has exactly two groups, and which faces are in each, for step 2. It must work without a selected edge, which `make_ring()` refuses today [read].
- The operator keeps refusing these corners until step 2, by calling that function.
- **Tests,** in a new file `test_ops_chamfer_line.cc`: every row of the table, with exact points; random dividing edges, half of them within 0.002 of square; the same
  result whichever face the ring starts at; mirrored input. `test_ops_chamfer_corner_rules.cc` has a test that expects the refusal and has to change.

### Step 2: edges in one line, the operator

- The style is always `Point`, and `could_be_flat()` skips these corners.
- Lines, side A and the followed side. Today `finish_chamfers()` sets them before the corners are read [read], so the order has to change.
- Each corner still starts at the face with the smallest ID. `place_points()` lets the last edge or face win, so another start could change coordinates [read].
- Distances that cross are compared here and refused. The text in `chamfer.h` for `ChamferEdge::side_a` and `ChamferMaterial::From` changes too.
- **Tests:** two parts with (1, 2) for each order of the three vertex IDs; the two boxes under [Which face a chamfer follows](#which-face-a-chamfer-follows); a line
  of three parts; one part selected and then both, with the same side A and the same followed side; a wedge between two dividing edges that decides which side is larger; `side_a` on one of
  two parts; UVs on both halves; the mark of a dividing edge goes on across the chamfer; crossing distances are refused by name; seeds and IDs in any input order.
- **The shared checks:** `wrong_result` in `chamfer_run.h` computes the old default for side A, and needs the new one, written independently. The larger
  tolerance for end faces from step 0 also covers the 9 (`float`) and 13 (lattice) of 2,338 boxes that failed there [run].
- The refusal tests for `EdgesInLine` in `test_ops_chamfer_refuse.cc` become tests that succeed.

### Step 3: open sheets

- `chamfer_read.cc`: read a fan by walking from a selected edge. At a rim, walk back the other way. More than one fan is still refused.
- `ChamferCorner` gets the index of the open sector, `CornerPlaneKind` gets `Rim`, and the plane is made in the solver, not in the plan. `Outline::simple()` and
  `Outline::meets()` skip it, and so does `list_end_planes()`.
- All places in `chamfer_plan.cc` that look up a ring's face need a guard for the open sector.
- The rules for a line also at vertices with a rim. Seeds 88 and 1145 of the random boxes are tests for this.
- **Straight rims on the lattice** need a solution first. With the new limit alone, 30 of 1,200 calls were refused and 66 still differed
  [run]. If none is found, refuse a straight rim on the lattice when three or more faces are at the vertex, and tell the owner.
- `corner_log.cc` writes and reads the open sector. Old lines must still be readable.
- **Tests,** in a new file `test_ops_chamfer_rim.cc`: every row of the table; walls with the exact ends on slanted rims; rims in one line, among them a Z-shaped sheet
  whose normals add up to zero; the same straight rim at 200 angles, where the lattice must give the points of `double` within a few steps; the mark of the new rim edge; a tower with all vertical edges chamfered down to an open bottom; random bodies with faces removed.
- **The shared checks:** the one for "a new face looks to the wrong side" adds up all areas, and must skip bodies with a rim. It gave 13 false alarms in 4,000 bodies [run]. The check for side A
  fails with "an edge has no side A" if fronts disagree, and must take the side from the outline of either face [run].
- After step 0, seed 688 must pass. Seeds 485 and 18 stay refused, as such closed corners are today.

### Step 4: several fans

- One ring for each fan, also in `Follow` and in the lists of chosen ways and styles, which are by vertex today [read]. Lookups by vertex and face or edge, and the old vertex kept where it is used.
- The new field in the result, the settings for a vertex, and the removal of `SeveralFans`.
- **Tests,** in a new file `test_ops_chamfer_fans.cc`: the two lists above; which vertex IDs exist afterwards; an untouched fan with a curved edge; a way chosen for one of two
  fans; an open and a closed fan at one vertex; undo and redo.
- **The shared checks:** the number of corners, which old vertices are gone, and the vote for a patch's material must work by fan. The last one complained about 3 bodies [run]. That
  the check is wrong there, and not the result, is [assumed].

### Step 5: sweeps and documents

- `test_ops_chamfer_sweep.cc` gets divided boxes, bodies with faces removed, and blocks of cubes that touch in a corner. The whole sweep is `long`, and the push tier gets a sample.
- `test_ops_chamfer_csg.cc` gets a divided box with all edges chamfered. Its volume must be the same as without the division.
- Deliberate mistakes, each of which must make a test fail: side A by the old rule, side A and the areas from selected parts only, the stand-in plane inside the tests, the vertex killed although a fan uses it, the dividing edge
  not snapped, and `between()` without the open sector.
- The run from `docs/building.md` for `ops/chamfer/` with `-DUT_WHOLE_SWEEPS=ON`, the text in `chamfer.h`, the status in the main plan, and the limits as built.

**Test tiers:** each new file gets a sample that runs for a few seconds in Release. Files that use the exact check get the label `san_slow`, with the measured time, because they are 25 to 80 times
slower under sanitizers. Whole random runs are `long`.

## Risks

- **The material changes** for a divided edge, as the owner has [decided](#questions-for-the-owner). Bodies without divided edges aren't affected.
- **Faces that are nearly in one plane:** whether a corner has two groups or more depends on the solver's flat angle. Near that limit, a small change of the body can switch
  between the rules here and the ordinary ones. The geometry then changes little, but side A and the material can change.
- **Edits far along the line** can change the material or side A, because the whole line counts.
- **Strict bodies:** if faces have to be exactly flat, rounding on the lattice can refuse a chamfer with `NonPlanarFace`, as for closed bodies.
- **The checks were changed together with the prototype.** Steps 2 to 4 have to write them independently of the operator.

## Questions for the owner

All three are answered. The owner's answer: "Yes to all 3" (2026-12-31).

1. **Two parts of one straight edge become two chamfer faces in one plane,** not one face. Each edge keeps its own face, ID and material.
2. **Automatic material compares the whole sides of a divided straight edge,** not single faces.
3. **Distances that cross may stay refused.** After the rule for side A, they occur only if somebody asks for them.

## Review

Reviewed on 2026-12-31 by an agent that hadn't seen the work behind the plan. The text above contains the changes, and the
[evidence](remaining-corners-evidence.md) has the details.

1. **Master returns wrong chamfers on the lattice today** [run], also with a single chamfer on a hexagonal prism with a divided top. *Change:* step 0.
2. **Straight rims don't work on the lattice** [run]. Rounding bends them, so the plane's direction is rounding error. In 80 of 1,200 calls with turned sheets a point was up to 2.2 units away from the
   result with `double`. *Change:* a limit from the edges' lengths, and an open task in step 3.
3. **The rules for a chain depended on the selection and had gaps** [read]. With a divided top, one selected part followed the front, and both together the top. Wedges between dividing edges weren't mentioned, nor what an explicit `side_a` means for the other parts. *Change:* the rules use the whole line and all faces of its sides. This
   keeps the owner's answer to question 2.
4. **Distances that cross by a few steps were accepted on the lattice** and gave wrong chamfers, 11 of 227 [run]. *Change:* the operator refuses them itself.
5. **The lattice failures are explained** [run]. None comes from the stand-in plane. Seed 688 has joined points. Seed 88 has distances that cross by 9 steps. Seeds 485 and 18 fail at closed
   corners between walls almost in one plane, as closed prisms do on master. The two boxes with an end face have the wrong direction of finding 1.
6. **Snapping could pull a dividing edge off its line,** by up to 32 steps [read] and by 8.8 in a run, because its reach grew with the distance at which points are joined. *Change:* a fixed reach.
7. **Working corners don't change, if four things are kept** [read]: snapping only with two groups, the start of the ring, the place of `Rim` in the enum, and `solve_corner_style()` without two groups.
   Without the chain rule, nothing that master accepts changed in 11,900 bodies with `double` [run]. *Change:* all four are in the text.
8. **Some shared checks fail on correct results** [run]: narrow end faces, and sheets whose fronts disagree. *Change:* steps 0 and 3.
9. **Several fans hold up.** New points of two fans in one place are refused [run]. Their IDs can't collide, because each contains IDs of faces of its own fan [read].
10. **The plan's numbers were right where they were run again** [run]: side A, rims, and the three changed prisms.
