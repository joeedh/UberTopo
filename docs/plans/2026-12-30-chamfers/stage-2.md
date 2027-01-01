# Chamfers, stage 2: the operator

Part of [the plan for chamfers](../2026-12-30-chamfers.md). Status: **both halves built on 2026-12-30**: the operator (2a), and values and
material (2b). Numbers were measured with clang-cl in Release on one machine, unless a line says otherwise. The sections on rounding,
the sweeps, the 39 deliberate mistakes and the times are from 2a.

## What was built

- **`ops::chamfer<C>(editor, input, result)`** in `source/ubertopo/ops/chamfer/chamfer.h`, for `double`, `float` and `Lattice`. It chamfers any
  set of straight edges between flat faces, with `point` corners.
  - The input has two distances and, if wanted, the face that is side A for each edge, a chosen way for any corner, and a seed.
  - The result lists the new face of each edge, in the input's order. For each corner it lists the new vertices, the end face if there
    is one, all ways, which one was used, and whether a chosen way fell back.
- **It has two parts.** `chamfer_plan.cc` checks the input, solves all corners and computes everything new, without changing the body.
  `chamfer.cc` makes the edit from that plan, in one transaction.
- **`Editor::set_side_regions(face, regions)`** gives a new face the regions of the face that it replaces, so that a solid stays solid.
  - It is only allowed while the regions are out of date. Without a column for Solid and Empty it does nothing.
  - A new chamfer or end face gets none. The faces around it are enough to decide.
- **Refusals** have 30 names (`ChamferRefusal`, 6 of them for materials), a message, and the element that they are about. All but `Edit` are found before anything changes.
  - `TooLong` gives the largest scale that fits. It keeps a margin for rounding: 2 steps on the lattice, 4 with `float` and `double`.
  - `Edit` means that the editor or the validation refused. If two faces would cross, both are named.

## What differs from the plan

- **An end face's ID** comes from the old vertex and the plane it lies in, not from its vertices' IDs. So it stays the same when a neighbouring corner of it
  changes. With `point` corners there is at most one for each vertex. The triangles of `flat` corners will need the plan's rule.
- **Side hints are never turned.** A new face gets its front on the same side as the face it follows, so the hints fit as they are.
- **The whole content hash is the same for any order of the edges,** not only the IDs, as everything is made in the order of IDs.

## Four faults from rounding, fixed

All four refused chamfers for which there is room. They were seen only on the lattice, and only at some sizes and turns. The first two are in the corner solver of stage 1.

- **Equal chamfers on a pyramid** (solver), refused as `TooManyPlanes`: 283 of 3,000 regular pyramids with 4 to 12 sides and all edges at the top
  chamfered.
  - The chamfers meet in one point, but rounding the pyramid's corners spreads it over a few steps. Some of these points became one
    and others didn't.
  - `find_convex` now tries again and merges points up to 16 steps apart, but never more than a fifth of the largest distance. All 3,000 work
    (`test_lattice_pyramids`).
- **The corner where a tower stands on an L** (solver), refused as crossing faces or "a chamfer doesn't fit on this face": 9 of about 2,300 calls at vertices
  of turned towers, all with an edge at that corner. In another test with 300 turns it never happened.
  - Opposite faces lie in one plane there, but rounding turns them against each other by about 0.0001. The solver took a way in which
    a face has a strip 0.006 steps wide, and rounding turned the strip inside out.
  - The search for ways now leaves out outlines that run back along themselves with less than a rounding step in between (`Outline::simple`).
    It then finds the way that joins the two faces (`test_opposite_faces`).
  - If that leaves no way, narrow strips are allowed again. Corners whose edges are all convex, or all concave, have only one way and
    always allow them. The first version of this fix had no such exceptions, and the edge of a thin wedge was refused (`test_narrow_strips`).
- **Two equal chamfers on neighbouring edges** (operator), refused as "a chamfer doesn't fit on this face": 16 of 4,000 sizes at a tip of a turned star-shaped
  prism.
  - The chamfers and the edge between their other faces meet in one point. The solver had two points there, 0.01 steps apart but in
    different lattice cells. Making the coordinates exact moved both to the same place, so an outline had an edge of no length.
  - `join_points` (now in `corner_join.cc`) makes one point of neighbouring points in the same place. If other points are in the same place,
    the corner is refused with `BadCorner` (`test_one_point`, `test_same_place`).
  - Since the fix for the tower, the solver itself avoids most of these cases. In a search with 1.3 million calls, 311 still had points to join, and none
    was refused for it. `test_same_place` has six bodies from such a search, among them a square block with sloping sides.

- **Equal chamfers at the tip of a tilted pyramid** (operator), found when 2a was checked with another seed: 11 of 400 were refused, as "a chamfer
  doesn't fit on this face" or as crossing faces.
  - Four points lay within half a step of each other and were rounded to different places in another order. The first fix above only helps
    if the outlines are wrong before rounding.
  - If the lattice refuses the edit, `ops::chamfer` now plans it again with points closer than 2, 4, 8 and then 16 steps made one. The
    first plan that works is used. All 400 work (`test_tilted_pyramids`).

**The first long sweep hid the tower and the star,** because it accepted any `Edit` refusal of a larger chamfer. Now it tries again with 1.01 and 1.03 times the distances
and fails if one of them fits.

## Tests

| Test | What it checks | Time |
|---|---|---|
| `test_edit_side_regions` | The new primitive: undo, redo, refusals. A solid whose faces are all made again, with the call and without | under 0.1 s |
| `test_ops_chamfer` | Fixed results for box, box on a slab, notch and tower; values, holes, flags and hints; side A; order and seed; two calls with a common face; chosen ways; an end face; exact coordinates; faces that look inwards; a face divided in two; chamfers that meet in one point; tilted pyramids; opposite faces in one plane | 10 s |
| `test_ops_chamfer_refuse` | The name and element of every refusal but `NoWay` and `SurfacedFace`, with the content hash unchanged | 0.2 s |
| `test_ops_chamfer_sweep` | 15 usual bodies, random convex bodies and random blocks of cubes, turned at random, with all three coordinate types | 5 s |
| `test_ops_chamfer_csg` | Convex bodies on the lattice against the Boolean: the body minus one wedge for each chamfer | 1 s |

- **The sweep's check doesn't use the operator's plan** (`tests/support/chamfer_run.h`). It checks each chamfer's plane against its two distances,
  that old faces and edges have stayed in their planes and lines with their neighbours, that nothing else is new, the full validation, that every solid is still there, and
  undo and redo.
- **If a chamfer is too long,** the sweep tries again with 0.998 and 1.002 times the reported scale. The first must fit and the second must not.
- **On the 15 usual bodies,** chamfers of up to 0.5 have to work for any set of edges. The shortest edge is 3 long, the smallest gap 4.
- **The long runs** need `-DUT_WHOLE_SWEEPS=ON`. The sweep takes 3 minutes, the comparison with the Boolean 10 seconds.
  - Sweep: passes with seeds 1 and 7 on 2a, and again with seed 1 after 2b: about 15,500 chamfers each. One call was refused only because of the
    lattice's step.
    Earlier runs found the star-shaped prism, the thin wedge and, with seed 7, a very blunt corner. That one led to the tilted pyramids.
  - Boolean: 297 of 300 were compared and agree. The other 3 were too long to chamfer.

### Deliberate mistakes

39 mistakes were made one at a time in a copy of the sources: 37 in the operator and the solver, 2 in `set_side_regions`. The copy without a
mistake passes all the tests. **36 are caught, 3 aren't.** The fourth fix came later. Without it, `test_tilted_pyramids`
fails.

- **Six of the 36 were caught only after a test was added for them:**
  - only one of a chamfer's two long sides is checked for its length
  - which way is best is decided as if all faces looked outwards
  - an end face's ID isn't checked for being taken
  - the allowance for faces that rounding has turned a little is left out
  - points in the same place aren't joined, or the joined point's ID is made from the planes of only one of them. The fix for the tower made such points
    much rarer, so that the first test for them no longer met any
- **One is caught by a crash,** not by a failed check: leaving out the check for several fans (which [step 4 of stage 3](remaining-corners-as-built.md#step-4-several-fans) has replaced).
- **Two that aren't caught** are in `Planner::make_verts`, which keeps coordinates exact:
  - A new point in a level face isn't given the face's exact coordinate. The rules for old edges and for chamfers already give it, at
    least in all the bodies tested.
  - A chamfer's rule may change a coordinate that an old edge has already fixed. It was added as a precaution when a new test
    found coordinates that were off by 1e-15. The order of the two rules, changed at the same time, is what made that test pass.
- **The third** is in `find_convex`: narrow strips are left out for convex corners too. The second try then finds the same way. On about 10,000 random
  thin convex corners the results didn't differ.

## Time for one call

Median of 25 calls, with the validation at the commit, `double`. The lattice takes about as long.

| Body | Chamfered edges | Time |
|---|---|---|
| Box | 1 | 1.3 ms |
| Box | all 12 | 4.7 ms |
| House with a gable roof | all 15 | 6 ms |
| Star-shaped prism | all 24 | 12 ms |
| Blocks on a plate, 90 faces | 1 | 9 ms |
| The same | all 225 | 93 ms |

## What isn't covered

- **`NoWay` and `SurfacedFace`** are refusals that no test of the operator reaches. No body in the sweeps has a corner without a way. The solver's own tests
  have such corners.
- **`TooManyPlanes`:** a corner with convex and concave edges takes at most 12 faces and chamfers together. A pyramid over a star with seven points and all
  edges at its top chamfered is refused.
- **Faces with points or wires in them** are refused, as the plan says.
- **On the lattice and with `float`,** a body has to allow projectable faces if a chamfer's corners don't fall on the lattice. Otherwise the
  call is refused with `NonPlanarFace`. A box with equal distances works without.
- **Very blunt corners on the lattice can still be refused,** because faces would cross. A chamfer's new points are then only a few steps apart, and
  rounding is as large as the shape itself.
  - Seen in 2 of about 20,000 calls on random convex bodies 6,000 to 15,000 steps long, and in none of 32,000 on the usual convex bodies. With `double`: none of
    about 34,700.
  - The body stays as it was. A lattice 16 times finer works, and usually a distance that is 1 to 3% larger does too.
  - Such a refusal has the name `Edit` and isn't written to the log of refused corners. The sweep counts them and fails if there are more than a few.
- **A chamfer's points can be up to 4 steps off its plane on the lattice,** and up to 16 steps of the largest coordinate with `float`. If joining points at a corner moves
  one farther than that, the call is refused with `BadCorner`. That happened in 2 of about 60,000 random prisms on the lattice. Both had been refused before, for another reason.
- **A tiny edge can remain on the lattice** where several planes meet in one point, if rounding puts the points one step apart. That happened in 3 of
  1,000 calls on a turned star-shaped prism, and in none on a turned box. The body is valid, but a second chamfer
  at such an edge is refused as `TooLong`.
- **Stage 3's corners came later:** [the rim of an open sheet](remaining-corners-as-built.md#step-3-open-sheets) and [several fans at a vertex](remaining-corners-as-built.md#step-4-several-fans).
- **Edges in one line work since [step 2 of stage 3](remaining-corners-as-built.md#step-2-edges-in-one-line-the-operator),** also beside a face that is divided across the chamfered edge. `EdgesInLine`
  now only means that the distances of two parts of a straight edge cross.

## Values and material (2b)

### Which face a chamfer follows

- **`ChamferMaterial`** says automatic, side A, side B or custom. `ChamferInput::material` is for the whole call, `ChamferEdge::material`
  for one edge, and `ChamferInput::corner_materials` for the end face at one vertex.
- **The followed face gives everything:** all its columns, those of its two sides and its outer loop, its front, flags and hints.
- **`ChamferInput::material_column`** names one face column. Custom values are written to it, and the votes for end faces compare it.
- **Automatic takes the larger face** before chamfering, or the one with the smaller ID if they are equal.
  - If the edge is part of a longer straight line, or a face beside it is divided, the whole sides of the line are compared
    ([rule](remaining-corners.md#which-face-a-chamfer-follows)).
  - The plan has a comparison of the two materials first. It isn't needed for a chamfer: if both are equal, either face gives the
    right material, and the other columns still have to come from one of them.
- **An end face** follows what most of the chamfers beside it have in the named column. Custom values count too. Without a named column,
  the followed faces are counted.
  - If two values are equally common, the one with the larger total area wins, then the one with the smallest edge ID.
  - A chamfer's area here is its edge's length times its width, before corners cut it. Otherwise rounding would decide between equal
    chamfers.
  - It follows the same face as the largest chamfer with the winning value.
  - With side A or B set for the corner, the faces on that side vote. With custom, the vote is as usual and the value is then written.
- **A setting for a corner without an end face does nothing.** Whether a corner gets one is only known after solving it.
- **New refusals,** all found before anything changes: `NoColumn`, `ColumnGroup`, `BadColumn`, `ValueSize`, `CustomWithoutColumn` and
  `BadOverride`. Builtin columns, columns with references and columns with flags can't be named.

### Corners of old faces

- **An old corner that stays** keeps its value to the last bit.
- **A new corner on an old edge** gets the value along that edge, extended if the edge got longer. Two faces with equal
  values at the edge's ends get identical ones, so UV islands stay in one piece.
- **Inside a face,** the triangle that holds the corner gives the value, or the nearest triangle if rounding put it outside.
- **Only the face's own corners are used,** never a neighbour's.
- **The editor's rules for `PropEvent::Interp` apply.** A UV pin, for example, isn't copied to new corners if its rule says so.
- **Columns that can't be interpolated** copy the nearest corner: of the edge's two ends, or of the whole face.

### Corners of chamfers and end faces

- **A chamfer is unfolded about its contact line** with the followed face. On that line it has exactly the face's values.
- **An end face is unfolded about the edge that it shares with the chamfer it follows,** the longest if there are several. Then it is
  unfolded together with that chamfer.
  - There is always such an edge, while an end face often touches the followed face only in a point or not at all.
  - Lengths stay right, and the end face continues its chamfer in the layout.
  - Where it does touch the followed face away from that edge, the UVs can differ.
- **Both can overlap their neighbours in the layout,** as the plan says.

### New edges and vertices

- **A new edge gets the values of the old edge** at that corner between the two faces that its neighbours follow. If both follow the
  same face, or there is no such edge, it gets default values.
  - So the contact line on the followed side has default values, and the other one has those of the chamfered edge.
  - Seams and sharp edges stay closed lines this way: a chamfer counts as part of the face it follows.
  - The edge's tolerance isn't copied.
- **A new vertex** copies the old vertex's values.

### Where it is

- `chamfer_follow.cc`: the material settings, their checks, and which face is followed.
- `chamfer_values.cc`: which old corners each new corner is made of, and the interpolation.
- `chamfer.cc` computes all values before the edit begins. If a rule's function fails, the call is refused with `Edit` and the body is
  unchanged.

### Tests of 2b

| Test | What it checks | Release | gcc, ASan and UBSan |
|---|---|---|---|
| `test_ops_chamfer_values` | A different linear map on each face stays the same map after chamfering, also for concave faces, faces with holes and longer edges; unfolded lengths; equal values on both sides of an edge; corners without values; nearest corner; rules; a curved edge; order; joined points on the lattice | 2 s | 21 s |
| `test_ops_chamfer_material` | All settings and overrides, ties, votes for end faces against a second implementation of the rule, marks on edges, the new refusals with the content hash unchanged, undo and redo | 4 s | 45 s, so it is labelled `san_slow` |

- **Tolerance for UVs:** four steps of rounding for trimmed faces, twice that for unfolded ones. UVs stored as `float` are within 1e-5 of
  those stored as `double`.
- **Two tests of 2a were changed.** `test_ops_chamfer` expected new corners to copy the old corner's value, which was the interim
  rule. `test_ops_chamfer_refuse` leaves the six new names to `test_ops_chamfer_material`.
- **33 deliberate mistakes** were made one at a time in a copy: 32 are caught. Seven of them were caught only after the tests were extended:
  - any triangle of a face is used, not the one that holds the corner
  - corners with a weight of 0 count, so that a corner without a value spoils others
  - an end face with its own side is unfolded as if it had its chamfer's
  - points on a curved edge count as one of its corners
  - the vote for end faces goes by area only, a tie goes to the last edge, or custom values count although the corner names a side
- **The one that isn't caught** takes any old edge between two faces for a new edge's values, not the one with the smallest ID. Two such edges
  at one vertex need a corner that is refused until stage 3.

### What 2b doesn't cover

- **UVs can be torn without a seam.** If the chamfered edge was no seam, the layout is still cut along the contact line on the side that isn't
  followed, because the chamfer is wider than the strip it replaces. No edge column says so. The result lists the new faces, so a caller can
  mark the cut or unwrap them again.
- **End faces are tested on one body only,** a roof, as no other body in these tests has any.
- **Columns whose own mix needs their whole group** copy the nearest corner, as they can't be mixed outside it.
- **Very thin triangles at a chamfered edge:** the farthest corner of the face is used for unfolding instead. No test aims at this.
