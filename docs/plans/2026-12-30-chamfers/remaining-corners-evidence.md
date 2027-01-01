# Evidence for the review of the remaining corners

This file has the numbers and test bodies behind the review in [remaining-corners.md](remaining-corners.md) (2026-12-31). All runs were made with the code on master at
38373521 or with the plan's prototype. The programs are not in the repository. The sections "as built" were added when the steps were built. "Steps" are lattice steps, 1024 for each unit. The shared checks allow a chamfer point to be 4.04 steps off its plane.

## Two errors on master

### A dividing edge with a wrong direction

- **Smallest body found:** a prism on the hexagon (4, 0), (2, 3.5), (-2, 3.5), (-4, 0), (-2, -3.5), (2, -3.5), 5 high, on the lattice, with projectable faces allowed. Its top is divided from the first corner to the
  fourth. It is turned with `turned(5.891)` from `chamfer_bodies.h`.
- **Call:** one chamfer with distance 1 on the top edge from the first corner to the second. No setting for the style.
- **Result:** accepted. The point on the dividing edge is 8.41 steps off the chamfer's plane.

  | Corner | Lattice coordinates |
  |---|---|
  | Top, 1 to 6 | (5917, -2569, 11005), (5150, 1426, 10303), (1343, 2637, 9400), (-1698, -148, 9198), (-932, -4143, 9899), (2876, -5353, 10802) |
  | Bottom, 1 to 6 | (6879, -3259, 6023), (6113, 736, 5322), (2306, 1947, 4419), (-735, -837, 4217), (31, -4832, 4918), (3838, -6043, 5821) |

- **How often,** with 6,000 turns for each distance:

  | Distance | More than 4.04 steps off | Worst |
  |---|---|---|
  | 0.2 | 0 | 1.93 |
  | 0.5 | 4 | 4.31 |
  | 1 | 43 | 8.41 |
  | 1.5 | 52 | 12.21 |
  | 2 | 56 | 16.38 |

- **Cause:** `edge_direction()` in `chamfer_plan.cc` crosses the normals of the two halves. They differ by a few 1e-4, so the direction of the cross product is rounding error. If it happens to be within 0.02 of the
  edge, it is used. In the body above it is 0.019 off. `place_points()` then projects the point onto the real edge, 22 steps away.
- **Not affected:** a divided box whose halves are triangles, because a triangle always contains its edge exactly.
- **Trials of a fix:**
  - Using the edge's own direction if the faces are within the solver's flat angle repaired this body and changed none of about 2,690 ordinary bodies for each kind of coordinates. It misses narrow triangles, because
    `unsure` is 0 for them although their normals are rounded.
  - Placing the point where the edge meets the chamfer's plane also repaired narrow triangles. Of 3,200 random prisms with a divided top, 17 were wrong before and 3 after. It changed 11 (lattice) and 16 (`float`) of
    900 prisms without a divided top, and the last digits of many results with `double`.
- **Worst case found:** 29.9 steps, with one chamfer 225 steps wide (random prism 6159 with a divided top).

### Joined points far from their planes

- **Body:** a closed prism on the lattice without divided faces (random prism 9933). Three edges meet at (1758, -4973, 6128) and go to the points in the table. All have the distances 204.8 and 322.0, and
  the style is `Automatic`.

  | Edge to | Side A |
  |---|---|
  | (7093, -6678, 9350), (-3289, -3747, 3289), (-6, -2580, 10299) | the default |

- **Result:** accepted. The point (540, -4366, 5275) is 11.65 steps off the plane of the first chamfer. With `double`, `flat` doesn't fit at this corner, and `point` is used.
- **How often:** 5 of 24,000 random prisms were 4.4 to 11.7 steps off: seeds 9933, 22443, 14907, 17516 and 13602. No random convex hull of 7,500 was.
- **Cause:** the patch solver in `corner_style.cc` tries again with points 2, 4, 8 and 16 steps apart joined. With that switched off, all five bodies gave correct results.
- **A lower limit:**

  | Joins at most | Corners that fall back to `point`, in 19,500 calls | The five prisms |
  |---|---|---|
  | 16 steps (now) | 65 | wrong |
  | 4 steps | 76 | one wrong, 4.46 steps |
  | 2 steps | 80 | correct |
  | never | 336 | correct |

### End faces that miss the vertex

- The check "an end face's plane misses the vertex" fails for correct results if the end face is narrow. In 20,000 prisms, 28 end faces were more than 4 steps off, up to 85 steps.
- Off × narrowest width / distance of the farthest point from the vertex was at most 0.80 steps. So one rounding step at each corner of the face explains all of them.

## Step 0 as built

Both versions ran on the same random bodies, with the corrected checks. "Wrong" means that the shared checks found a mistake.

| Coordinates | Bodies | Wrong before | Wrong now | Refused before, chamfered now | Changed hashes |
|---|---|---|---|---|---|
| `double` | 28,416 | 0 | 0 | 0 | 0 |
| `float` | 28,416 | 12 | 0 | 10 | 272 |
| lattice | 71,320 | 192 | 0 | 1 | 309 |

- **The bodies:** convex hulls, blocks of cubes, divided boxes, prisms, and prisms with a divided top. Nearly all of the changes are in prisms. Divided boxes and blocks didn't change.
- **What was wrong on the lattice:** 191 chamfers off their planes, by up to 76 steps, and one old face. 183 of the chamfers are on prisms with a divided top. Now the farthest point is 3.2 steps off.
- **What was wrong with `float`:** 6 chamfers, 4 old faces and 2 trimmed edges.
- **Wrong results that are refused now:** 2 on the lattice. In one, a chamfer was 72 steps off, and with right points two faces would cross. In the other, a chamfer doesn't fit.
- **Right results that are refused now:** none here. In another 100,000 `float` and lattice bodies with other widths there was one, a chamfer about 15 steps wide whose point was 3.41 steps off its plane.
- **Changed hashes on the lattice:**
  - 190 were wrong and are right now. 16 of them use `point`, because the patch that was asked for only fitted with points joined too far apart.
  - 116 were right and still are. Points that were 2 to 4 steps off are now closer, and 7 of them use `point` more often.
  - 2 are refused now, and 1 was refused and works now.
- **Changed hashes with `float`:** 250 were right and still are. Mostly, points 8 to 16 steps apart are no longer joined. The others are the 12 wrong ones and the 10 refused ones.
- **Hexagonal prism above:** no chamfer is more than 4.04 steps off at 6,000 angles, with distance 1 (43 before) and 2 (56 before). The worst is 2.0 steps.
- **The trial of the first fix** on 30,000 prisms with a divided top: 183 wrong without it, 76 with it, and 8 if its limit for the angle between edge and chamfer is removed. All 8 have joined points. The first
  3,200 had 21 wrong ones here and 9 with the trial, not 17 and 3, so these aren't quite the review's runs.

## Step 1 as built

### Results that must not change

The old and the new code ran on the same random input. Everything they returned was compared bit by bit.

| Input | Compared | Different |
|---|---|---|
| Corners that aren't in the middle of a straight edge, with `solve_corner()` and `solve_corner_style()` | 164,144 | 0 |
| Corners in the middle of a straight edge, only with `solve_corner_style()` | 2,113 | 0 |
| Calls of `ops::chamfer` with `double` | 7,971 | 0 |
| The same with `float` | 7,971 | 0 |
| The same on the lattice | 7,971 | 0 |

- **The corners** come from the generators in the existing tests, with divided and hidden faces, and have settings for all three kinds of coordinates. Points, IDs, normals, names, messages and the lines of the log were compared.
- **The bodies** are convex hulls, blocks of cubes, divided boxes and prisms, half of them with faces removed. The content hash and the refusal's name and message were compared. 10,484 of the 23,913 calls succeeded, and 2,228 were refused with
  `EdgesInLine`.

### New results

3,465,539 random corners from the test's generator, 12 seeds with 300,000 each, gave the expected outlines without exception. Another 134,461 were skipped because they are too close to a limit.

### Deliberate mistakes

Each was made in a copy of the code, one at a time. All were found by `test_ops_chamfer_line`, except the one in the operator, which `test_ops_chamfer_refuse` found.

- **Dividing edges at the corners of the step:** never moved; moved only half as far; the reach grows with the merge distance; moved to corners that aren't where the edge first meets the outline.
- **The edge across:** always at the vertex; the other side is ignored; the other side is asked first; no limit; a limit just below 1; the farthest dividing edge instead of the nearest; ties decided by order.
- **The rest:** the code stays `NoWay`; `solve_corner_style()` accepts these corners; the two sides aren't sorted; `in_straight_edge()` ignores its distance; the operator doesn't refuse.
- **Not found:** the vertex itself also counts as a corner that an edge can be moved to. This changes nothing, because an edge that gets that far ends at the vertex anyway. The condition only matters for distances of about two lattice steps.

## Step 2 as built

### Results that didn't change

The operator from before step 2 and the new one ran on the same 128,152 random bodies: convex hulls, blocks of cubes, divided boxes, prisms, and prisms with a divided top.

| Coordinates | Compared | Chamfered | Different | Refused with `EdgesInLine` before |
|---|---|---|---|---|
| `double` | 27,395 | 25,005 | 0 | 1,021, all chamfered now |
| `float` | 27,394 | 25,005 | 0 | 1,022, all chamfered now |
| lattice | 70,133 | 65,055 | 0 | 1,187, of which 1,172 are chamfered now |

- **Compared** were the content hash, the refusal's name and message, and how far the chamfers are from their planes.
- **The other 15 lattice bodies** are prisms with a divided top and many chamfered edges: 6 `TooLong`, 4 `FoldedFaces`, 2 `FacesCross`, 2 `Edit`, 1 `BadCorner`. In the 7 with
  `FoldedFaces`, `FacesCross` and `BadCorner`, the refused corner isn't on a line. A dividing edge runs almost along a chamfered edge there, or a wall is nearly flat. Of the 6 `TooLong`, 4 fit with half the distance.
- **Distance from the plane** for the bodies that were refused before: at most 1.14 steps on the lattice, and 0.8e-6 units with `float`.

### Bodies with edges in line

Random boxes and prisms with vertices in their edges and divided faces, turned by random angles, with one to all parts selected and equal, nested, crossing or unrelated distances. `test_ops_chamfer_in_line_random` made them. No result was wrong, and no refusal was
without a reason that the test found by itself.

| Result | `double` | `float` | Lattice |
|---|---|---|---|
| Calls | 100,000 | 300,000 | 300,000 |
| of them seeds 1 to 100,000, which the next rows count | 100,000 | 100,000 | 100,000 |
| Chamfered | 70,210 | 70,211 | 71,953 |
| Distances cross | 27,542 | 27,541 | 25,708 |
| `TooLong` | 1,939 | 1,939 | 1,978 |
| "a chamfer doesn't fit on this face" | 309 | 309 | 278 |
| Rounding tilted exactly flat faces | 0 | 0 | 81 |
| "a chamfer would make two faces cross or touch" | 0 | 0 | 2 |

- **Distances that cross:** about a fifth of the bodies are made to have them, and others get them by chance.
- **Doesn't fit on this face:** the chamfer runs over an edge of the face that isn't at its ends. The test confirms this each time.
- **Rounding tilted exactly flat faces:** `BadCorner`, `FacesCross`, `FlatEdge` or `Edit`, about 80 in 100,000. The line isn't recognized there, which is a [limit](remaining-corners-as-built.md#limits). About 4,700 bodies in 100,000 have
  such a line and are chamfered correctly.
- **Faces that cross or touch:** 2 in the table, seeds 32100 and 98289. The test accepts this if an end face is less than two steps wide, or if the body has other chamfered edges, which can be too close. Which of these it was here wasn't looked at.
  Seed 258776 is another case like this, refused with `LoopIntersection`. Its end face would be one step wide.
- **`float` seeds 200,001 to 400,000** ran with the final code, seeds 1 to 100,000 too. With a limit of 8 `float` steps for joining distances, 3 of these bodies had a chamfer 1.5e-5 units off its plane. With 4 steps, none has.
- **The retry with joined points:** 33 of 11,200 lattice bodies had a straight corner in a retry. 2 of the retries succeeded, and the results passed the checks. The others kept their refusal.

### Deliberate mistakes in the operator

Each was made in a copy of the code, one at a time. `test_ops_chamfer_in_line` or `test_ops_chamfer_in_line_random` found all of them, except the last, which `test_ops_chamfer_refuse` and `test_ops_chamfer_sweep` found.

- **Side A:** each edge by itself; from the smallest selected edge instead of the smallest edge of the line; `side_a` counts only for its own edge; the last explicit `side_a` decides instead of the first.
- **The followed side:** only the faces beside the edge count; wedges don't count, on one side or on the other; equal areas are decided by the face beside the edge.
- **The line:** it stops after one vertex; it goes only through vertices with a selected edge.
- **Distances:** no check for crossing; the check compares the wrong sides; almost equal distances aren't joined; all distances are joined.
- **The corner:** it keeps its own style; faces of one side keep their own planes; the edge across is never square; it is always square.
- **The retry** doesn't copy the faces of the first plan.

Two of these first went unnoticed: the last explicit `side_a`, and the faces' own planes. A third was found only for one arrangement: equal areas. Each got a test. One more change had no effect on any result: trying `Flat` for these corners after a refusal because of rounding,
which only repeats the refusal.

## Straight rims

The sheet has the points (0, 0, 0), (8, 0, 0), (-8, 0, 0), (8, 8, 0), (4, 8, 0), (-4, 8, 8), (-8, 8, 8) and three faces: 0-1-3-4, 0-4-5 and 0-5-6-2. Its rim goes straight through point 0.

- **With `double`, one rim edge bent,** edges 0-4 and 0-5 chamfered with distance 1:

  | Bend | Result |
  |---|---|
  | 0 | the second chamfer ends on the rim at (-1.061, 0, 0) |
  | 0.5e-4 | accepted, but the shared checks find a chamfer off its plane |
  | 1.01e-4 and -1.01e-4 | the point is at (-1.787, 1.452, 1.452) instead |

- **On the lattice, turned by 200 angles,** three styles, one or both edges chamfered, 1,200 calls:

  | Limit for "in one line" | Refused, but not with `double` | A point more than 10 steps from `double` |
  |---|---|---|
  | 1e-4 (prototype) | 0 | 80, up to 2.18 units |
  | from the lengths of the rim edges | 30, "an edge doesn't lie in the planes of its faces" | 66, up to 1.18 units |

- The 66 all have one chamfered edge. The lattice takes another of several possible ways there. Why the choice switches wasn't examined.

## Rims

Bodies with a rim at a corner, seeds 1 to 1,000 for each kind of body, without the prototype's chain rule:

| | `double` | `float` | Lattice |
|---|---|---|---|
| Chamfered and checked | 2,633 | 2,633 | 2,629 |
| `Edit` or `BadCorner` | 0 | 0 | 2 |
| Accepted, but a chamfer is off its plane | 0 | 0 | 2 |

- **Seed 88** (divided box): the distances are 204.8 and 213.8 steps, and the two parts have opposite sides A. The points were joined at 8 steps.
- **Seed 688** (prism): joined at 16 steps. Without joining, `point` is used and the result is correct.
- **Seeds 485 and 18** (prisms): the refused corners have no rim. Among 20,000 closed prisms, master refused 2 with the message of seed 485 and 41 with the message of seed 18.

## Dividing edges close together

- Two dividing edges on the top of a box, 0.5 to 9 steps apart at the corner of the step, 1,296 bodies for each kind of coordinates.
- They ended in the same point 108 times with `double`, 18 times with `float` and 94 times on the lattice. The shared checks accepted all of these with `double` and `float`.
- On the lattice, the edit joined points up to 16 steps apart in one body, and a dividing edge ended 8.84 steps off its old line.
- With `float` and on the lattice, about 1,000 were refused with `FacesCross`, because the wedge between the edges is too narrow. This is an existing limit.

## Two fans with a new point in the same place

A pyramid stands with its tip in the corner of a room. All three edges of both are chamfered with the style `point`. The pyramid's distance is 0.3, and the room's is chosen so that both new points are at
(4.392, 4.392, 4.392). The call was refused with `Edit`, "a chamfer would make two faces cross or touch". With 0.9 times the room's distance, it was accepted and correct.

## What the main plan got wrong or left open

- **"The vertex stays where it is needed"** isn't what `point` does. It makes a new vertex at the same place. Only several fans need the old one.
- **"One chamfer runs through"** would need a rule for which edge's ID and material the single face gets. Two faces avoid that.
- **An end face at one of two parts** does work, which the main plan left open. It doesn't work for distances that cross.
- **Side A and the automatic material** weren't considered for divided faces.
- **The sum of the normals** isn't a safe choice for rims in one line.
- **The stand-in plane** has to be left out of the tests between faces, which the main plan doesn't say.

## Step 3 as built

### Closed bodies don't change

The operator from before step 3 and the new one ran on the same 89,698 random closed bodies: hulls, blocks of cubes, divided boxes, prisms, and prisms with a divided top, in all three kinds of coordinates. 82,797 were chamfered. The content
hash, the refusal and its message were the same every time.

### Random open bodies

The same kinds of bodies without some of their faces. No result was wrong.

| | `double` | `float` | Lattice |
|---|---|---|---|
| Bodies | 19,291 | 19,285 | 19,287 |
| Chamfered and checked | 16,806 | 16,797 | 16,734 |
| Largest distance from a chamfer's plane | below 1e-10 units | 4.7e-6 units | 2.35 steps |
| `ManyFaces`, only in blocks of cubes | 1,730 | 1,730 | 1,730 |
| `SeveralFans`, which step 4 covers | 526 | 526 | 526 |
| `TooLong` | 194 | 195 | 248 |
| `FoldedFaces` | 24 | 22 | 29 |
| A chamfer doesn't fit on a face, or would make two faces cross | 6 | 8 | 10 |
| `NoWay` | 5 | 7 | 5 |
| `BadCorner` or `FacesCross` | 0 | 0 | 5 |

- **The last four rows** were looked at with fewer and fewer selected edges. Almost all are at vertices without a rim, or in prisms with a divided top, where a dividing edge can leave very thin or overlapping faces.
- **The prototype's random program** (seeds 1 to 1,000, four kinds of bodies) gives no wrong result either. Seeds 688, 88 and 1145 are chamfered now. Seeds 485 and 18 are refused as before, as the plan expected.

### Compared with closed bodies

Faces were removed that have no chamfered edge and don't touch each other. All other faces must be the same as on the closed body.

| | Compared | Different |
|---|---|---|
| No missing face touches a corner of a chamfer, `double` and lattice | about 4,600 each | 1 |
| Missing faces may touch it, `double` and `float` | 5,228 each, 4,207 with a rim at a corner | 0 |
| The same on the lattice | 5,228 | 6 |

- **The one difference in the first row** is a vertex with four equally good ways. IDs decide there, and the two bodies have different IDs.
- **The six on the lattice:** three have equally good ways, and rounding decides. In one, a point is exactly as far away as the solver looks (`kFarReach`). In two hulls with `square`, a patch has two points only 2 and 7 steps
  apart, and it is divided into triangles in another way.
- **All others on the lattice** agree within 3.74 steps.

### Straight rims on the lattice

- **The sheet from [straight rims](#straight-rims), 200 angles, 1,200 calls:** none refused, and at most 0.001 units from the points of `double`.
- **Without the exact line,** points were 2.2 units off at some angles. Without turning the faces beside the rim, they were 1.2 units off.

### Random fans with a straight rim

24,000 random fans of 3 to 5 faces, among them Z-shaped ones, with at least 0.1 between the normals of neighbouring faces:

| | Straight rim | Bent rim, for comparison |
|---|---|---|
| Chamfered with `double` | 11,208 | 8,924 |
| `float` takes another way or refuses | 0 | not measured |
| The lattice takes another way | 18 to 31, depending on the version of the code | 24 |
| The lattice refuses | 4 to 9 | 16 |

So straight rims are no less reliable than other corners.

### Deliberate mistakes at rims

Each was made in a copy of the code, one at a time. `test_ops_chamfer_rim` found all of them.

- **The stand-in plane:** things may not cross the gap; it is treated as a real face; it is never turned to match a neighbour; the sum of the directions has a wrong sign; there is no answer if the sum is zero; it isn't joined with other faces in
  its plane.
- **Straight rims:** the edges keep their rounded directions; the faces beside the rim aren't turned; nearly parallel faces keep their normals.
- **Lines:** they stop at a rim; a rim edge can have the smallest ID.
- **The rest:** the largest face can be the gap; a sheet has a solid side; a new rim edge has no values; the log leaves out the gap; the log leaves out `square`.

Five of these first went unnoticed, and the test got a case for each. One more change had no effect on 57,472 random fans: leaving out the gap in `Patch::usable()`. `Outline::meets()` leaves it out already.

## Step 4 as built

### Old results don't change

The code before and after step 4, on the same random bodies (seeds 0 to 2,399, closed, open and divided, all three kinds of coordinates):

- **71,458 bodies:** the content hash, the refusal and its message are the same for all that weren't refused as `SeveralFans`.
- **1,081 were refused as `SeveralFans`:** 1,037 are chamfered now, 42 are `TooLong`, and in 2 a chamfer doesn't fit.
- **A line through a vertex with a cone on it, where no chamfer ends:** 1,500 bodies for each kind of coordinates, all the same.

### Random bodies with several fans

Blocks of cubes that touch, and two or three random bodies joined at a vertex. 14,000 seeds of each. All results passed the shared checks.

| | `double` | `float` | Lattice |
|---|---|---|---|
| Blocks: chamfered | 1,092 | 1,092 | 1,092 |
| Blocks: `ManyFaces`, exactly where the program expects it | 763 | 763 | 763 |
| Joined bodies | 27,992 | 27,992 | 27,992 |
| Chamfered | 26,931 | 26,936 | 26,884 |
| Two or more fans with chamfers, blocks included | 15,271 | 15,261 | 15,259 |
| The vertex stays, blocks included | 15,563 | 15,571 | 15,524 |
| A point in the old place, blocks included | 1,168 | 1,167 | 1,159 |
| Largest distance from a chamfer's plane | 6.9e-11 units | 5.1e-6 units | 3.72 steps |
| Refused alone as well | 421 | 423 | 437 |
| Each fits alone, but the two results touch or cross | 640 | 633 | 671 |
| Different from alone | 0 | 0 | 5 |

- **Compared with the bodies alone:** every chamfered joined body was compared with the chamfers of its first body alone. Faces, vertices, IDs and the description of the corner are the same, bit for bit. Only a patch that has the
  old vertex as a corner has another ID, because its ID contains that of the vertex.
- **The five differences** are results with merged points (see the [limits](remaining-corners-as-built.md#limits-2)). That was seen by printing when the operator merges.
- **"Touch or cross"** was checked by putting the two separate results into one body: the validation refuses it too. No body was refused although both results fit together.
- **The largest distance on the lattice** is in a result with points merged within 16 steps. Without merging it is 3.24 steps, and the body alone gives the same.
- **Touching blocks in the sweep,** all styles: 84,000 calls. 83,893 were chamfered and passed the checks, 69 are `TooLong`, and 38 are refused with `Edit`.

### Deliberate mistakes with several fans

Each was made in a copy of the code, one at a time. `test_ops_chamfer_fans` found all except the forgotten wire, which `test_ops_chamfer_refuse` found.

- **The vertex:** it is removed although another fan uses it; it stays although all fans are chamfered; a point in its place becomes a new vertex; only the fan with this point knows that the vertex stays; `vertex_stays` isn't reported; its ID counts as taken.
- **The fans:** only the first one is read (a crash, not a failed check); they are sorted the other way; the edges of other fans count as part of the corner; a wire at the vertex is forgotten.
- **Settings:** a way is given to all fans; a way that no fan has isn't reported; a style is only for the first fan.
- **Lines:** they go on where no chamfer ends; they stop at every vertex with several fans.

One of them, a way given to all fans, first went unnoticed, and the test got a case for it.
