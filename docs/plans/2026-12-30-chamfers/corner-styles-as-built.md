# Chamfers, corner styles: as built

What was built of [the corner styles](corner-styles.md), step by step, with measurements, tests and what is missing.

## Step 1, as built

- **Files:** `corner_style.{h,cc}` has `solve_corner_style`. `corner_way.{h,cc}` has what it shares with `solve_corner`, which gives the same results as before.
- **Data for step 2:** `CornerWay::patch` has the patch faces, `CornerPlaneKind::Patch` with a number names their planes, and `CornerWay::Point::rays` lists the rays that end at a point.
- **Two selected edges are the least.** With fewer, the solver refuses with `BadInput`, so the operator has to use `solve_corner` there.
- **A style that doesn't fit** is no refusal. `misfit` says why, and nothing is logged.
- **"Decided for all faces at once" in rule 2 changes nothing.** An edge that ends behind the vertex has a selected edge beside it, so at most one of its faces lies between
  two kept edges. The code goes through the faces one by one.

### What the measurements confirm

- **The faded limit passes the exact check.** About 21,600 random corners in both styles, 2,400 of them with a nearly straight edge, gave no difference between the solver and a second
  version of the rules in the tests. In 257 results where one of four selected edges was nearly straight, the two lines of a face ended at different points.
- **The fade removes jumps.** At four edges, one of them nearly straight, a sweep of one distance has 0.35 to 0.43 jumps on average if all edges are selected, and 0.92 to 0.96 with a hard limit.
  With some edges selected it is 0.23 to 0.25 instead of 0.50 to 0.57.
- **Factor 1 in rule 4 is good enough for the share that fits and for jumps.** Factor 3 fits at almost the same share of corners. The largest difference was at five edges that can't be seen from one side: 464 of 800 with factor 1, 488 with factor 3.
  Factor 3 has slightly fewer jumps at corners with some edges kept: 0.13 to 0.23 instead of 0.16 to 0.26 at five edges.
- **Corners with three edges** always fit and never jump in the random sweeps. Cube corners with more edges have 0.1 jumps in a sweep.
- **`flat` adds no material** at 300 corners with three edges whose selected edges are all convex, and removes none where they are all concave.
- **With four edges and some kept, it happens more often than the 5% above.** That number fits corners that can be seen from one side: 43 of 600 with `flat` and 38 of 600 with `square`.
  At random corners of any shape it was 124 and 151 of 600, by at most half the largest distance. With all four edges selected, and with `point`, it never happened.
- **`PatchCrosses` is rare but real:** 13 of 39,710 results. In each of them a division exists, but the shortest one crosses itself.
- **`NoFan` never happened.** The check stays as a safeguard.

Share of corners that fit, in the long form of `test_ops_chamfer_style_random`:

| Corner | Selected | `flat` | `square` |
|---|---|---|---|
| 3 edges, and cubes | all or some | 100% | 100% |
| 4 edges, mixed | all | 99.9% | 99.8% |
| 4 edges, mixed | some | 97.4% | 99.1% |
| 4 edges, seen from one side, mixed | some | 93.4% | 99.0% |
| 5 edges, mixed | some | 88.6% | 92.1% |
| 5 edges, not seen from one side | some | 59.1% | 75.3% |
| 6 edges, mixed | some | 85.5% | 88.0% |
| 4 edges, one nearly straight | some | 95.5% | 97.4% |


## Step 2, as built

`ops::chamfer` has the styles: input, result, IDs, fallback and the edit. Values of patches came with step 3.

### Files

All in `ops/chamfer/`:

| File | What it has |
|---|---|
| `chamfer_planner.h`, `chamfer_read.cc` | Split off from `chamfer_plan.cc`, first as a pure move: the class `Planner`, and the part that checks and reads the input |
| `chamfer_plan.cc` | Chooses the style of each corner, computes exact coordinates, names the new elements and makes the patch faces |
| `corner_join.{h,cc}` | `join_points`: makes one point of points that rounding has put in one place |
| `corner_log.{h,cc}` | Also writes and reads a corner whose style doesn't fit, with the style and the reason |
| `corner_style.{h,cc}` | The solver, with the changes below |

- **`point` gives the same results and IDs as before.** 3,303 lines of output, for the bodies in the tests with several distances and coordinate types, are the same before and after.
- **`TooLong` says that `Point` may fit** if there is a patch at an end of the edge that is too short.

### Changes to the solver

Whole bodies needed three changes that the solver's own tests hadn't shown.

- **Triangles that lie on each other or on a face.** Several contact lines can lie in one plane. After rounding, the triangles between them seem to share only an edge. The solver now
  refuses a triangle that is folded back onto its neighbour (`folded`), or that lies on another corner of the patch (`covers_corner`). Both allow for one rounding step.
  - Divisions with folded neighbours are left out from the start, like triangles that cross a face. In step 1 they counted, and the corner fell back to `point` if the shortest one was folded.
    So a few more corners fit now. The second version of the rules in the tests has the same rule.
  - For each part of the patch, the search now keeps the best division for each triangle at its border. The first version kept only one, and the long random test found
    diagonals that were longer than necessary.
- **Narrow strips.** On the lattice, `square` fell back to `point` at about 950 of 53,000 corners. The reason was a strip narrower than a rounding step, or points so close together
  that rounding changed their order. The solver now tries again: first it allows such strips, then it makes one point of points up to 2, 4, 8 and 16 steps apart. `solve_corner` does the
  same. Now it is 3 of 54,000.
- **Only triangles:** the parameter `triangles` divides a patch even if it is flat. The operator uses it if the complex takes only exactly flat faces and rounding has bent the patch.

### Measurements

The long sweep with one seed. "OK" and `TooLong` count calls on the usual bodies, upright and turned. No refusal was caused only by the lattice's step.

| Style | Type | OK | `TooLong` | `Edit` | Patches | Fell back |
|---|---|---|---|---|---|---|
| `point` | double | 1,106 | 23 | 2 | | |
| | float | 968 | 26 | 7 | | |
| | lattice | 967 | 28 | 7 | | |
| `automatic` | double | 1,117 | 14 | 0 | 1,157 | 0 |
| | float | 981 | 20 | 0 | 1,005 | 0 |
| | lattice | 983 | 19 | 0 | 1,109 | 0 |
| `flat` | double | 1,117 | 14 | 0 | 6,192 | 0 |
| | float | 981 | 20 | 0 | 6,087 | 0 |
| | lattice | 983 | 19 | 0 | 6,568 | 0 |
| `square` | double | 1,113 | 18 | 0 | 6,817 | 0 |
| | float | 978 | 23 | 0 | 6,712 | 0 |
| | lattice | 980 | 22 | 0 | 7,038 | 0 |

- **Other bodies in the sweep:**
  - Random convex hulls: `flat` fell back at 2, 1 and 1 corners (double, lattice, float), `square` at 0, 1 and 0.
  - Random blocks of cubes: no corner fell back, with about 12,000 patches for each type with `flat` and 14,800 with `square`.
- **More seeds:** with 8 other seeds, `flat` had no fallback in about 49,000 patches for each type, and `square` none in about 53,000.
- **There is no reach limit.** 275 combinations of walls that are almost flat, selections and distances gave either a result or `TooLong`, and `scale` was right each time.
- **`flat` can be too long where `point` fits.** A search found 10 such bodies, all with four edges at a tip. The other way round is more common.

### Limits

- **Exactly flat faces with uneven distances.** This is about `float` and the lattice, if the complex doesn't allow projectable faces. Of 900 random upright bodies (box on a slab, notch, tower):

  | Type | `point` refused | `automatic` refused | `flat` refused | `square` refused |
  |---|---|---|---|---|
  | float | 900 | 899 | 0 | 0 |
  | lattice | 900 | 899 | 1 | 1 |
  | double | 0 | 0 | 0 | 0 |

  - The refusal is `Edit`, "this face wouldn't be flat after rounding". `point` had this limit before the styles. `automatic` shares it because it uses `point` where all edges are convex.
  - The owner decided (2026-12-30) that `automatic` then uses `flat` at all its corners: see [below](#automatic-uses-flat-if-rounding-bends-a-face). The numbers for `automatic` in the table are from before that.
  - The one refusal with `flat` had two contact lines less than one step apart. The solver makes one point of their ends, and that bends a chamfer.
- **`scale` can be slightly too large with `square` on convex hulls.** The patches at both ends of a short edge can cross just below it. The refusal is then `Edit` instead of `TooLong`. It happened once
  each for double and the lattice.

### Differences from the plan

- **The solver has the stricter checks and the second try** described above.
- **A repeated plan** after rounding keeps the styles of the first plan, as planned. That includes a fallback: a corner that fell back to `point` stays there.
- **The material vote for patches is already complete,** with `corner_materials`, because it is the same code as for end faces.

### Tests

| Test | What it checks | Time in Release |
|---|---|---|
| `test_ops_chamfer_corners` (new) | Known results of `flat` and `square`, 12 bodies, fallback with its log line, choices, IDs, order of the input, undo, exactly flat faces, lengths, 444 edges at once, `join_points` | 4 s |
| `test_ops_chamfer_sweep` | All styles and types. The short run leaves out `automatic` | 6 s |
| `test_ops_chamfer_sweep_{point,automatic,flat,square}_long` | The same with more bodies | 2 to 4 minutes each |
| `test_ops_chamfer_csg` | Also `flat` at a box corner as one more cut of the boolean | 0.4 s |
| `test_ops_chamfer`, `_material`, `_refuse`, `_style` | Extended for patches | 6, 2, 0.1 and 2 s |

- **Deliberate mistakes:** 39 of 44 are caught. These survive:
  - a repeated plan chooses the style again. No body was found where that gives another style;
  - patch faces without the exact coordinate of a level face. No body was found where the contact lines that end at the point don't already give it;
  - a patch face's ID without the style. The IDs of its vertices already contain the style;
  - a patch face's ID with its vertices in the outline's order. No test starts the outline at another vertex;
  - wider joins also without a lattice. No corner was found where it matters.

### Not tested

- Sanitizer builds, and compilers other than clang-cl.
- Holes in the faces around a patch, except for one frame.
- Open sheets and several fans at a vertex came later, with all styles ([step 3](remaining-corners-as-built.md#step-3-open-sheets) and [step 4](remaining-corners-as-built.md#step-4-several-fans)). Edges in one line came later too and always count as
  `point` ([as built](remaining-corners-as-built.md#step-2-edges-in-one-line-the-operator)).

## Step 3, as built

Corners of patch faces have values, and the tests cover the materials of patches. Shapes, IDs and the results of `point` are unchanged: the code for end faces is the same as before.

### The rule for corner values

- **The first face of the patch** is the one that has an edge with the chamfer in `PlanEnd::chamfer`, the longest edge if there are several. It is unfolded about that edge, together with the chamfer.
- **The other faces** are unfolded about their diagonals, each from a neighbour that already has its place. A patch is a polygon divided by diagonals, so each of its points has exactly one place, and the
  order makes no difference.
- **Side A and side B:** the chamfer is unfolded as if it followed the same face as the patch, even if it follows the other one. In the layout, the patch then touches the followed face at the contact
  line, but not the chamfer. A custom material changes only the value in the material column, so the patch is where it would be with `Automatic`.
- **Where the patch touches the chamfer or the trimmed face,** it has their values, to the last bit.
- **If the patch has no edge with that chamfer,** because rounding made a point of it, each corner of the patch is projected into the chamfer's plane and isn't turned. This never happened (see below).

The code is `Mixer::of_patch` in `chamfer_values.cc`. `chamfer.h` has the rule for users.

### Difference from the plan

- **A patch is laid directly into the plane of the followed face.** End faces are first turned into the chamfer's plane, and then unfolded with it. The first version did the same with patches, and that
  changed lengths beside a very narrow chamfer: the edge is then only a few rounding steps long, so its direction is wrong, and it stands out of the planes.

  | Largest error of a length, chamfers 1 to 20 steps wide beside wide ones | First version | Now |
  |---|---|---|
  | float, steps of 0.00001 | 0.003 | 0.00002 |
  | float, steps of 0.000001 | 0.04 | 0.000004 |
  | lattice | 4 steps | 1 step |

- **End faces still have this error,** because the results of `point` must not change here.

### Materials and edges

- **Nothing had to be fixed.** One vote gives all faces of a patch the same material and followed face, with all five kinds of settings.
- **Diagonals** get default values, and all other edges follow the existing rule.
- **Limit: a seam can have gaps at corners with four or more edges.** If the faces that two neighbours follow have no old edge between them, the new edge gets default values. It then isn't marked as a
  seam, even if the two faces belong to different islands. The command `ubertopo.complex.chamfer` [marks such edges](stage-4-as-built.md#step-4b-the-command-marks-uv-seams). `ops::chamfer` alone doesn't.
  - In 72 random bodies with such corners (tower and pyramid, one of three labels per face) this was the case at 122 edges.
  - The rule is from stage 2, and `point` has the same limit: 12 of the 122 lie between two chamfers, or between a chamfer and an old face.

### Measurements

- **The chamfer with the vote always had an edge with the patch,** at more than 70,000 patches: double, float and lattice, chamfers from one rounding step to one unit wide. It was never more than one edge.

### Tests

| Test | What it checks | Time in Release |
|---|---|---|
| `test_ops_chamfer_patch_values` (new) | Nine bodies, `flat` and `square`, all types, upright and turned, some faces looking inwards, side A and side B, narrow chamfers: the map of trimmed faces, lengths, orientation, one piece, the place beside the chamfer. Also columns that can't be interpolated, rules, faces without values, order of the input | 5 s |
| `test_ops_chamfer_material` | New: the vote for patches against a second implementation, with all settings (160 bodies). Diagonals, and seams at corners with four or more edges | 3 s |

- **The second implementation** of the vote is `count_votes` in `tests/support/chamfer_values.h`. The checks of UVs are in `tests/support/chamfer_uv.h`.
- **A check of the old tests was too strict:** where a face is divided in its plane, a contact line can end beside the other half (`one_plane` in `chamfer_run.h`).
- **Deliberate mistakes:** 20 of 22 are caught. These survive:
  - the shortest edge with the chamfer instead of the longest. There was never more than one;
  - another place for a patch without an edge to its chamfer. No body was found that has one.

### Not tested

- Sanitizer builds, and compilers other than clang-cl.
- Patches beside faces with curved edges away from the corner.

## `automatic` uses `flat` if rounding bends a face

Asked "Should automatic switch to flat corners when sharp ones would be refused because of rounding?", the owner answered "yes" (2026-12-30).

- **When:** the complex takes only exactly flat faces, the chamfer was refused as `NonPlanarFace`, and `automatic` has used `point` at a corner with at least two chamfers.
- **What:** the whole chamfer is made again, with `flat` at all corners that are `automatic`. Corners with a chosen style keep it.
- **`ChamferResult::flat_for_rounding`** says that this happened. If `flat` doesn't work either, the first refusal stays.
- **Why it helps:** with `flat`, a chamfer ends at four points on two parallel lines, and a patch can consist of triangles.
- **IDs:** when a changed distance makes a chamfer switch, the small elements at its corners get new IDs.
- **Measured** on 900 random bodies for each type (box, box on a slab, notch, tower, uneven distances): it switched at all 900 with `float` and with the lattice, and at none with `double`. None was refused.
- **Tests:** `test_flat_for_rounding` in `test_ops_chamfer_corners`. Four of six deliberate mistakes are caught. These survive:
  - trying again where `automatic` has no corner that could change, which gives the same refusal;
  - giving the second refusal instead of the first. No body was found where they differ.
