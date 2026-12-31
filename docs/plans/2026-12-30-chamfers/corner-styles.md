# Chamfers: the styles of a corner

Part of [the plan for chamfers](../2026-12-30-chamfers.md), first part of its stage 3. Status: **step 1 is built** ([as built](#step-1-as-built)), steps 2 to 4 are open. A prototype has tested the rules, an agent
with fresh context has reviewed the plan, and its findings are worked in. [The measurements and the review](corner-styles-evidence.md) have a file of their own.

- **[measured]** marks what the prototype showed. **[assumed]** marks what nobody has tried.
- Lengths in the tables are in units of the largest distance at the corner, unless they say otherwise.

## Decided (owner, 2026-12-30)

After seeing pictures of the corners in `ops::chamfer`, Blender and OpenCASCADE ([research](../../research/chamfer-corners.md)):

> "yes the triangle is a good default, also include any other good options"

- **Mixed corners,** where chamfered edges are both convex and concave, get a flat triangle by default.
- **Corners whose edges are all convex or all concave** keep the `point` style as the default, as decided on 2026-12-29.
- **Other good solutions** can be chosen for each corner.
- **The flat patch is used wherever it fits.** Asked whether to drop the condition of 2026-12-29, by which a corner used `point` if another chamfer cut away
  a point of the patch: "yes drop it".

## The styles

| Style | The corner |
|---|---|
| `automatic` (default) | `flat` at a mixed corner if it fits, otherwise `point` |
| `point` | No patch. The chamfers' planes meet each other. If there are several ways, one can be chosen, as now |
| `flat` | A triangle between the points where the chamfers' borders meet on the faces. With more than three points: one flat face if they lie in one plane, otherwise several triangles |
| `square` | Each chamfer ends square to its edge, and the patch fills what is left. On a box on a slab it has four sides, as in OpenCASCADE. If its points don't lie in one plane, it is made of triangles, never of a curved face |

- **A patch needs at least two chamfers at the vertex.** With one chamfer, every style gives the same as `point`.
- **Sometimes there is no patch,** because the chamfers' ends already meet. Examples with `flat`: two chamfers at a box corner, or only the two foot
  edges of a box on a slab. This isn't a fallback, and the result says that the style was used.
- **Round patches** aren't a style of chamfers. They belong to fillets.
- **`flat` and `square` can add a little material although all chamfers are convex,** or remove some although all are concave, if some edges at the vertex are kept.
  `point` never does. With four edges and some of them kept, it happened at 6 to 7% of the random corners that can be seen from one side, and at 21 to 25% of those of any shape [measured, step 1]. `automatic` isn't affected, as it uses `point` there.
- **No further style is proposed.** The prototype tried four other ways to end the borders in `flat`. None was better, and none looked different enough
  to be offered as a style.

## The rules

### Terms

- **Contact line:** a border of a chamfer, on one of the two faces beside its edge.
- **Kept edge:** an edge at the vertex that isn't chamfered.
- **Ray:** a contact line or a kept edge, seen as a line that leaves the corner. Around the vertex, faces and chamfers alternate with rays, so each face and each chamfer
  lies between two rays.
- **Position on a ray:** the distance along the edge's direction, measured from the vertex. It is negative behind the vertex.
- **Meeting:** the point where the two rays of one face cross.

**Both styles only decide where each ray ends.** Everything else follows from that:

- Every face and every chamfer keeps its plane and its two rays. At the corner, its outline goes straight from the end of one ray to the end of the other.
- The patch is the polygon through the ends of all rays, in their order around the vertex. Equal points are counted once. With fewer than three points
  there is no patch.

### `flat`

1. **A face between two chamfers:** both contact lines end at their meeting.
2. **A kept edge** ends at the farthest meeting on it, counting only meetings with contact lines on its two faces. If there are none, it ends at the vertex.
   If a face lies between two kept edges and both would end behind the vertex, both end at the vertex. This is decided for all faces at once, from the ends before this sentence.
3. **A contact line beside a kept edge** ends at its meeting with that edge, if the edge ends there too.
4. **If the edge ends farther out than that meeting,** the contact line goes on along its own line. It goes on by the distance between the
   meeting and the edge's end, but at most until it is square to the meeting of the same chamfer's other border. It never moves back.

- **Rule 4 is there to avoid jumps.** The first draft always went on to the square position. Then the end jumped when two contact lines swapped places as the
  farthest one. With rule 4 it moves gradually from one position to the other.

### `square`

1. **Each chamfer** has two contact lines, each with a meeting on its face. Both end at the larger of these two positions, so the chamfer ends square to its edge.
2. **A kept edge** ends as in `flat`.

### For both styles

- **Parallel rays have no meeting.** Rays count as parallel if the sine of their angle is below 1e-9. A contact line without a meeting ends at position 0. Rule 4 doesn't apply to it, and `square` counts it as 0.
- **Meetings far behind the vertex count less and less.** Unless both positions of a meeting are in front of the vertex, both are multiplied by a weight. The weight is 1 up to 5 times the
  largest distance from the vertex, falls evenly to 0 at 10 times, and stays 0. The larger of the two positions' sizes decides.
  - A hard limit at 10 times made the surface jump at nearly straight edges [measured].
  - After this, the two lines of a face may no longer end in one point. Then each ends at its own position, and the patch gets both points.
  - The solver's tests have to confirm this rule with the exact check, which had the hard limit in the prototype.
- **One face or triangles:** if all points of the patch lie in one plane, it is one face. Otherwise it is divided into triangles.
- **Which triangles:** the valid division with the shortest diagonals, but **measured on the same corner with all distances equal.** Ties go to the
  smallest IDs of the planes at the diagonals' ends.
  - So the diagonals hardly depend on the distances. With the real lengths, they often swapped when a distance changed.
  - The triangles got no narrower by this [measured].
- **Neighbouring faces in one plane** are joined first and divided again afterwards, as for `point` [assumed: the prototype didn't divide them again].
- **End faces and joined faces** are never used with a patch.

### When a style fits

The corner is checked like a way of the `point` style, in this order:

1. Each face and each chamfer has a simple outline.
2. No two of them cross or touch away from their common points.
3. There is a patch that is simple and touches the others only at its border.
4. The faces around each new vertex form one fan.

If one of these fails, the corner uses `point`, and the result says why. If `point` has no way either, the chamfer is refused as now.

### Where the rules define nothing

- **They always give points,** for any number of edges and any selection of at least two. What can happen is that the result doesn't fit.
- **They say nothing about** curved edges, surfaced faces, wires, edges with three or more faces, and vertices with several fans. The operator refuses these before it comes to
  styles, or stage 3 handles them by itself. Open sheets use the stand-in plane of the main plan [assumed].

### Examples

A box on a slab with the vertex at (4,4,4). The upright edge goes towards (4,4,8), the foot edges towards (8,4,4) and (4,8,4). All distances are 1 unless
the table says otherwise. All rows are [measured].

| Chamfered | `flat` | `square` |
|---|---|---|
| All three | (5,4,5) (4,5,5) (3,3,4) | (5,4,5) (4,5,5) (3,5,4) (5,3,4) |
| Upright and (8,4,4) | (5,4,5) (4,5,4) (5,3,4) | (5,4,5) (4,5,5) (4,5,4) (5,3,4), two triangles |
| The two foot edges | No patch | (4,4,5) (3,4,4) (4,3,4) |
| All three: upright 1.7, foot 0.7 | One triangle | Four sides in one plane, one face |
| All three: upright 1, foot 0.6 and 1.4 | One triangle | Two triangles or more; OpenCASCADE makes a curved face here |

- **The inside corner of an L** gives the same with solid and empty swapped.
- **A box corner with three chamfers:** both styles give the usual triangle if all distances are equal. With distances 1, 3 and 1, `flat` is still one triangle.
- **A box corner with two chamfers:** `flat` has no patch. `square` has two triangles.

## The code

### In the solver

- **`solve_corner_style(corner, style)`** in new files `corner_style.h` and `.cc` in `ops/chamfer/`. It uses `make_ring`, `Outline` and `one_fan_each`, and returns the points, the outlines
  and the patch in the form of a `CornerWay`, with a list of patch faces.
- **`solve_corner_style` must also check the original faces** (`faces_apart`). Today only `solve_corner` does that, and it gives the refusal `FacesCross`.
- **`solve_corner` stays as it is.** The operator calls it only for corners that use `point`, so `automatic` doesn't pay for both.
- **Listing ways:** `ChamferResult::Corner::ways` is only filled for `point`. A tool that wants to offer the ways at a `flat` corner has to ask for them with the solver.
  Stage 4's query does that.

### Dividing the patch

- **First the best division,** found by the usual dynamic programming over the polygon. Triangles that cross a face or a chamfer are left out from the start. Its time grows with the third
  power of the number of points.
- **If two triangles of the result cross each other,** the style doesn't fit (`PatchCrosses`). This happened at 2 of 16,484 patches, both with `square` [measured], so there is no further search.
- **A patch has at most** as many points as there are rays: with all k edges chamfered, k for `flat` and 2k for `square`.

### In the operator

- **The style is chosen for each corner** in `Planner`, before `solve()`. Lengths, exact coordinates and the edit follow as for `point`.
- **The scale in `TooLong` stays right,** because a style's points move in proportion to the distances. It is computed with the style that the corner uses.
- **`automatic` doesn't change the style because of lengths.** A few corners reach farther with `flat`, so a chamfer that fits with `point` can now be refused as `TooLong`.
  The message should then say that the `point` style may fit. This is rare: `automatic` allowed a shorter chamfer than `point` in 15 of 1,244 bodies, and a longer one in 288 [measured].
- **Exactly flat faces:** a triangle is always flat. If a patch with more points isn't exactly flat after rounding, and the complex requires it, the patch is divided into triangles. [assumed]
- **Rounding on the lattice:** a repeated plan uses the same style. If all repetitions fail, the chamfer is refused as now. Trying `point` instead would help 3 of 23 bodies [measured], and refusals don't name
  a corner.
- **File sizes:** `chamfer_plan.cc` has about 3.6 KB left under 40 KB. Split it first.
- **Existing data that assume one end face per corner,** and need a change:
  - `CornerWay::end`, `end_plane` and `join_points` handle one end face, and `followed()` recognises it by its plane. Patch faces get a `CornerPlane` kind of their own, with a number.
  - `make_verts` takes exact coordinates and IDs from `CornerWay::Point::planes`, and relies on no two points having the same planes. `Point` also gets the list of rays that end there. Joining points joins both lists.

### API

```cpp
enum class ChamferCornerStyle : uint8_t { Automatic, Point, Flat, Square };

struct ChamferCornerChoice {
  topo::VertRef vertex;
  std::optional<ChamferCornerStyle> style;  /* instead of ChamferInput::corner_style */
  std::optional<CornerWayName> way;         /* only with Point, or without a style */
};

struct ChamferInput {
  /* ... */
  ChamferCornerStyle corner_style = ChamferCornerStyle::Automatic;
};
```

- **A way without a style means `point`,** so a stored choice keeps its meaning. A way together with `Automatic`, `Flat` or `Square` is refused as `BadChoice`.
- **A choice with neither** does nothing.

`ChamferResult::Corner` changes as follows:

| Field | Meaning |
|---|---|
| `style` | The style that was used: `Point`, `Flat` or `Square`, never `Automatic`. `Point` at a corner with one chamfer, and that isn't a fallback |
| `fell_back` | As now, and also if the wanted style didn't fit. With `Automatic` it is set if a mixed corner couldn't be `flat` |
| `why` | Why the style didn't fit: `None`, `FacesCross`, `FaceNotSimple`, `PatchCrosses`, `NoFan` |
| `closing` | A list of the corner's small faces, each with its ID, the face that it follows, and its kind: end face or patch. It replaces `end_face` and `end_follows` |
| `ways`, `used` | Only for `point`, otherwise empty |

- **Nothing outside this branch uses these fields yet,** so replacing `end_face` costs only changes in the tests.
- **`automatic` will change existing results** at mixed corners. The fixed results in `test_ops_chamfer` for box on a slab, notch and tower get `corner_style = Point`, and new ones are added
  for `flat`.

## IDs and names

- **A new vertex** can't be named by the planes through it alone. The gradual and square ends lie on two planes only, and two points of one corner could get the same
  name when points are joined.
  - Its ID comes from the old vertex, the style, and the sorted set of the rays that end there. A ray is named by its two planes, as in `CornerPlanePair`.
  - So it stays the same when a distance changes, unless points fall together or come apart.
- **A patch face** gets its ID from the old vertex, the style, and its own vertices' sorted IDs. That is the main plan's rule for corner faces.
- **Chamfers, trimmed faces and edges** are named as now. New edges use `edge_id`.
- **When a corner changes its style,** its small elements all get new IDs. The chamfers and the old faces keep theirs.
- **`flat` and `square` have one way each,** so they need no names for ways. The style's name is what a record stores.
- **Diagonals can't be chosen.** If someone needs that later, a diagonal can be named by the two rays that it joins, in the same way as a `CornerWayName`.

## Values and materials

All of this is [assumed]. It extends the rules of [stage 2](stage-2.md).

- **One vote for the whole patch:** all its faces follow the same face and get the same material, because a triangle in the middle may touch no chamfer. The vote is that of end faces,
  among all chamfers at the corner. Each of them shares an edge with the patch.
- **`corner_materials`** applies to patches as it does to end faces, including side A, side B and custom.
- **UVs:** the patch is unfolded about the edge that it shares with the chamfer in `PlanEnd::chamfer`, together with that chamfer. With side A or side B there may be no chamfer that
  follows the same face, so the rule can't ask for one. Further triangles are unfolded about their
  diagonals, starting from that one. So the patch is one piece in the layout. It can overlap other faces there, as chamfers can.
- **New edges:** the existing rule covers the edges between patch and chamfer and between patch and face. Diagonals have the same followed face on both sides and get default values.
- **New vertices** copy the old vertex's values.
- **Occupancy:** patches get no regions of their own, like chamfers.

## Steps

1. The rules and the division into triangles in the solver, with the solver's tests.
2. The style in the operator: input, result, IDs, fallback. The checks in `chamfer_run.h` are extended.
3. Values and materials of patches.
4. Pictures of the usual bodies in all styles for the owner, before the pull request is merged.

The other parts of stage 3 (open sheets, edges in one line, several fans) come afterwards and must name what they do with each style.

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

### Tests

- **`test_ops_chamfer_style`:** the examples, symmetry, the tent, corners that don't fit, points that are almost in one place, refusals, material.
- **`test_ops_chamfer_style_random`:** the exact check and the shares. **`test_ops_chamfer_style_jumps`:** the sweeps. Both have a long form.
- **Deliberate mistakes:** 37 of 42 are caught. These survive, all of them safeguards that no corner reached, also in the long random form:
  - without `one_fan_each`;
  - without the check for a point that comes twice in the patch;
  - without the check that a patch face has a simple outline;
  - no lower limit for a triangle's area except zero;
  - without clearing the way after a misfit, which is still empty at that point.

### Not tested

- Sanitizer builds and compilers other than clang-cl.
- A step or a lattice at random corners. Only fixed corners have them.

### For step 2

- **Two points can have the same `planes`,** so exact coordinates and IDs have to use `rays` as well.
- **Patch planes have no ID** (`kNoId`), only their number.
- **An edge between faces in one plane** can end on a side of the patch. A triangle then has a fourth corner on one of its sides.
- **There is no limit like `kMostReach`.** Two rays that are almost parallel can meet very far in front of the vertex, so only `TooLong` stops such a chamfer.

## Tests

- **Fixed examples:** every row of the table above, with exact coordinates, for the box on a slab and the L.
- **Random corners** with 3 to 6 edges, every kind of selection, checked by the solver and again in exact arithmetic. The exact check from the prototype becomes a part of
  `chamfer_exact.h`. The share of corners that fit must not fall below the measured values by more than a set margin.
- **Jumps:** a sweep of one distance. At corners with three edges, `automatic` must have none. With four edges, their number has a limit that fails if rule 4 is replaced by the square position, or if the
  diagonals are chosen by their real lengths.
- **Order and symmetry:** other IDs, another first edge, mirrored input. The points must be the same. The diagonals may only differ in ties.
- **Bodies:** `test_ops_chamfer_sweep` runs with each style, for `double`, `float` and the lattice, upright and turned.
  - `wrong_result` now assumes one end face per corner whose plane goes through the old vertex, and counts the new faces accordingly. For patches it has to check instead that each vertex
    lies on the contact line or kept edge that it belongs to, and that the patch's border is made of the ends of chamfers and faces.
- **Exactly flat on the lattice:** upright blocks with `flat`, without projectable faces. A small share may be refused, as measured.
- **More than 12 planes:** the tent with eight edges works with `automatic` and is refused with `Point`.
- **Fallback:** a corner with four edges where `flat` doesn't fit gives `point`, `fell_back` and the reason.
- **Choices:** a style for one corner, a way without a style, and each combination that is refused, with the content hash unchanged.
- **Boolean:** with `flat` at a box corner, the volume is that of the body minus the wedges and one more cut.
- **Values:** a linear map on each face stays the same map on trimmed faces. A patch keeps its lengths when unfolded. The vote is compared with a second implementation.
- **Deliberate mistakes,** as in stage 2: at least one for each rule above.
- **Test tiers:** the random corners get a short form for the push tier.

## Risks

- **Corners with four or more edges and some kept** can still jump between `flat` and `point`. The jump is about a fifth to a half of the largest distance in the median. A user can choose `point` for
  such a corner, but `point` jumps more often.
- **Rule 4 is harder to explain** than "square" or "at the edge". The points it gives aren't round numbers, so exact coordinates on the lattice are lost there.
- **Very narrow triangles** are possible. Later operations may not like them, and on the lattice they can collapse.
- **`TooLong` in new places,** as described under "In the operator".
- **Blunt corners on the lattice** can still be refused, about as often as with `point`.

## Not tested

- The API, the IDs, and values and materials of patches: they are only planned here.
- Open sheets, vertices with several fans, and edges in one line with a kept edge between faces in one plane.
- `float` coordinates, except for the turned bodies in the pressure test.
- More than six edges, except for the tent's top with eight.
- Holes near a corner. Short edges were tried in the pressure test.
- What users think of the look. The owner saw pictures of the ideas, not of these rules at corners with four or more edges.
