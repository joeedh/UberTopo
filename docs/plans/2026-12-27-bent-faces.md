# Bending a mesh that already exists

- **Status:** draft 3. The owner answered yes to all four questions on 2026-12-27. Stage 1 (the tolerance and the holes) is built, see [Outcome of stage 1](#outcome-of-stage-1), and so is stage 2 (splitting), see [its outcome](2026-12-27-bent-faces/outcome-stage-2.md). Stage 3 (bands) is built by [a plan of its own](2026-12-27-mesh-bands.md). Stage 4 is not built. Drafts 1 and 2 were each tested by a fresh reader ([first test](2026-12-27-bent-faces/pressure-test.md),
  [second test](2026-12-27-bent-faces/pressure-test-2.md)), and this draft answers both. The upper limit of the tolerance and the command for bands are new in draft 3. Stage 1 checked the limit. Nobody has tried the command.
- **Date:** 2026-12-27, written against `26fd24b`.
- **Asked by:** the owner, through forgedcc. Agents should be able to bend, twist or smooth a mesh they have already made, and get the right shape.
- **Marks:** [run] was tried in a throwaway program for draft 2, [test] comes from the first pressure test, [test 2] from the second, [draft 1] was run for draft 1, [read] was seen in the code,
  [inferred] wasn't checked. The numbers are in [measurements.md](2026-12-27-bent-faces/measurements.md).

## Summary

- **The problem.** UberTopo refuses to move a corner if that bends a face, unless the mesh was made with the option `projectable`. Scripts have no way around it.
- **The recommendation: split the faces into triangles, and then bend.** A triangle is always flat, so every bend is allowed and the shape is exactly what the
  corners say. This needs one new command, `ubertopo.complex.triangulate`.
- **A second change removes refusals that nobody wants.** Turning a box by moving its corners is refused today, because rounding leaves its faces out of flat by
  about 1e-16. In the trial, 200 of 200 turned meshes were refused. With a small tolerance, none were, and real bends still were [run].
- **A finished mesh often has no corners where it should bend.** A box has corners only at its ends. A command that cuts a mesh into bands would add them, and scripts have
  none today. This is a question for the owner.
- **The switch of draft 1 is dropped.** It would have allowed bent faces in an existing mesh. With the two changes above it only adds a way to get a wrong shape:
  a thin plate twisted by 45° can come out ten times too thick.
- **Cutting a hole** in a bent face is refused, with advice. Today it can change the rest of the face, or accept a hole that is nowhere near it.

## For the owner

All four were answered on 2026-12-27.

1. **Should scripts get a command that splits faces into triangles?** Answer: yes.
   - Recommended: yes. It is what makes bending, twisting and smoothing possible.
   - What a user notices: a rectangle becomes two triangles, so a mesh of boxes has about twice as many faces. The new faces have new keys. Colors, materials and
     texture positions stay.
2. **Should UberTopo accept faces that are flat except for rounding?** Answer: yes ([DEC-031](../decisions.md)).
   - Recommended: yes, in every mesh with `double` numbers, which is what scripts make. A face counts as flat if its corners are within a millionth of its narrow side of one plane.
   - What a user notices: turning a shape by its corners, making a turned box, slanted extrusions and holes in slanted faces work without an option.
   - What is lost: a mistake smaller than that is no longer refused. One corner of a wall of 3 m by 3 m can be about a hundredth of a millimeter off. The limit grows with the face, and
     stops at about a tenth of a millimeter, which a square of about 35 m reaches (if a unit is a meter).
   - It changes your decision DEC-014, which says that a face must be exactly flat unless the maker of the mesh opts out.
3. **Is it right to drop the switch that allows bent faces in an existing mesh?** Answer: yes, it is dropped.
   - Recommended: yes. It can be added later if a real need appears, and draft 1's trial of it still holds.
   - What a user notices: a face can't be bent and keep its key. Meshes that are made with `projectable` work as before, except that holes in bent faces are refused.
4. **Should there also be a command that cuts a finished mesh into bands?** Answer: yes.
   - It comes first as a script command, with a plan of its own on the branch `mesh-bands` (`docs/plans/2026-12-27-mesh-bands.md`).
   - Bands in the procedural graph come later, together with ops that bend or twist, in a plan of their own.
   - Recommended: yes, as a stage of its own with a short plan first. Without it, only meshes that were made with bands can be bent well.
   - What a user notices: "twist this box" and "bend this plate here" work on a mesh that is already there. Without the command, a box twisted by 45° loses 10 % of its volume, a plate can't
     be bent in its middle, and an agent has to make the mesh again.

## Splitting, or allowing bent faces

A bent face is not a curved surface. UberTopo folds it into triangles and picks the folds itself, again after each edit. So the caller doesn't control the shape.

| What the caller wants | Today | Split first | The switch |
|---|---|---|---|
| Twist a box by 45°, 4 bands: volume divided by the right one | refused | 0.994 [run] | 1.059 [run] |
| The same for a plate 0.05 thick | refused | 0.994 [run] | 3.60 [run] |
| Move or turn the shape after it was bent | – | shape kept in 300 of 300 moves [run] | shape changed in up to 170 of 300 [run] |
| Turn a flat shape, or bend it round an axis | mostly refused | right, but splits every face for nothing | right |
| Keep the faces' keys | – | no | yes |

- **Splitting does the bending.** It is right in every row where a face really bends.
- **The tolerance does the rest.** For turns and bends round an axis the faces stay flat except for rounding, and nothing needs to be split.
- **Nothing important is left for the switch.** Its only gain is that faces keep their keys through a small bend.
- **Advice for the guides:** have bands in the shape, cut its holes, then split and bend it in one call. A box without bands has nothing to bend: twisted by 45°, it loses 10 % of its
  volume even in triangles [run].

## The command that splits faces

`ubertopo.complex.triangulate`, with a helper `triangulate(ctx, name, faces?)` in forgedcc's `geometry.ts`.

- **Inputs:** `block`, `elements` (the faces' keys) and `expectVersion`. Without `elements` it splits every face. An empty list is refused, as `extrude` does, so
  that a filter that found nothing doesn't split the whole mesh.
- **Outputs:** `faceIds`, the new triangles, and `sourceIds`, a list of the same length with the face that each came from. Also `version`. forgedcc's helper returns them as a map from old to new, because nothing else leads to the new faces.
- **Triangles are left alone** and aren't listed, so calling it twice does nothing the second time [run].
- **All or nothing:** if one face can't be split, nothing changes, and the message names that face.
- **It is one undo step,** and undo and redo are exact [run].

| What | After the split |
|---|---|
| Vertices and old edges | keep their keys and values |
| The split face's key | is gone until undo, so an object reference to it finds nothing. `sourceIds` leads to the new faces |
| New keys | follow from the old key and the cut: the same call gives the same keys, in any order of the list [run] |
| Materials and other values on faces and their sides | copied to each triangle [run]. Values that are declared as amounts are divided by area [read, `propagate.h`] |
| UVs and other values at corners | kept: all 156 corners were right [run]. The editor's rules for values do this by themselves, because a split between old corners copies their values [read, `propagate.h`] |
| Values on the new edges | the column's default [run], so a new edge is no UV seam |
| Solid and empty marks | kept [run]. A face between two solids still separates them [run] |
| Other values on a solid's inside | **can be lost** [run], because the inside is named after its faces. Splitting faces in a plugin does this already. No script command writes such values [inferred] |

### Which diagonal

- **The rule:** use the well-shaped triangulation (constrained Delaunay), but measure lengths as if space were stretched by 5 % along one fixed, slanted direction.
- **Why the stretch:** both diagonals of a rectangle are equally long, so today rounding decides. The stretch decides instead, and it depends only on the face's own shape and direction.
- **The two sides of a plate get matching diagonals,** because they are the same shape in the same direction.
- **Opposite sides of a twisted bar balance each other:** one side folds inwards and the other outwards by the same amount.
- **There is no option to choose.** The caller doesn't have to know about diagonals.

| Volume divided by the right one, twisted by 45° | 1 band | 4 bands | 16 bands | 64 bands |
|---|---|---|---|---|
| **The rule:** box of 4 × 4 × 4 | 0.902 | 0.994 | 1.000 | 1.000 |
| **The rule:** plate of 10 × 4, thickness 1, 0.2 and 0.05 | 0.902 | 0.994 | 1.000 | 1.000 |
| Bent faces: box | 1.138 | 1.059 | 1.016 | 1.004 |
| Bent faces: plate of 0.05 | 10.3 | 3.60 | 1.65 | 1.16 |
| Diagonals that alternate from band to band: box | 1.138 | 0.994 | 1.000 | 1.000 |
| The same, plate of 0.05 | 10.3 | sides cross | sides cross | 1.000 |

- All of these are [run]. The rule gives the same numbers for a base turned by 30° or 45°.
- **Alternating is no better for the box, and it breaks thin plates.** So the rule doesn't alternate.
- **Today's folds aren't good enough as a rule.** In 1,296 plates tilted and turned by multiples of 15°, 321 had a different diagonal on one side. With the rule, none had [run].
  Twisting a roof slab of one square with such a mismatch gave from −5.9 to 7.8 times the right volume. With the rule it was 0.98 each time [run].
- **Limits:**
  - **Shapes that should be symmetrical can come out lopsided.** Raising one corner of a flat 4 × 4 roof adds 2.67 or 5.33 to the volume, depending on the corner. In a roof of 8 × 8 with a sag of 1,
    left and right differ by up to 0.50 with 2 × 2 squares, 0.07 with 8 × 8 and 0.02 with 16 × 16 [test 2]. The guide says: use more squares.
  - Near a tie, rounding can still decide: 19 of 944 squares of 0.01, at 1,000 units from the origin, got different diagonals [test 2].
  - A bar with three sides has no opposite side to balance it: 0.956 to 1.031 with 4 bands, depending on how it is turned. With 16 bands, one turn gave 0.990 [run].
  - If the two sides of a plate aren't parallel (5° apart), 112 of 3,200 squares got different diagonals [run].

### A face that is bent already

- This only occurs in meshes made with `projectable`. The split follows the folds that the face has, so the shape doesn't change: 300 random boxes kept their volume to 7e-16 [run].
- The split can't repair a shape that is already too thick. The guide says: undo the bend, split, and bend again.
- A face bent only by rounding is treated as flat and follows the rule.

### Special faces

| Face | What happens |
|---|---|
| With holes | split: 2,000 random prisms with up to 4 holes in each end, all valid, with the exact number of triangles [run] |
| With corners along a straight side | split [run] |
| Very thin (100 × 1e-12) | split [run] |
| With a curved edge or a curved surface | refused by the trial's code, which wasn't run. Scripts can't make them [inferred] |
| With a point or wire on it | split if no cut meets it, otherwise refused [run]. A point left on a triangle still blocks a later bend [test] |

### Time and memory

- **20,400 faces took 16 to 18 s,** undo 0.15 s, redo 2.9 s, and the undo data 24 MB [run].
- **Most of the time is one check,** which looks for faces that cross each other: 3.1 of 3.8 s at 5,200 faces [run]. Moving every corner of that mesh costs 2.2 s today
  for the same reason [run].
- **A face with very many corners is worse:** 1,000 corners took 7.5 s, and 4,000 took 124 s [run]. Again it is the check.
- **Where the check can be skipped:** for faces that are exactly flat, and for bent faces that are split along their own folds. The surface stays the same there. The aim is under 4 s for 20,000 such faces [inferred].
- **Where it has to stay:** for faces that are flat except for rounding, which is nearly every face after a turn by the corners. Draft 2 wanted to skip it there too. In 27 of 216 valid meshes, the split
  then pushed a face through another solid that was closer than the tolerance [test 2].
- **Splitting and moving in one call is faster,** because one check is enough: 9.4 s for 20,400 faces, against 15.9 and 7.2 s in two calls [test 2]. The guide recommends it.

## Faces that are flat except for rounding

- **Only in meshes with `double` numbers.** Rounding steps are much larger in the others: a real twist of 1° was accepted in every quantized mesh that was tried, and in `float` meshes away from the
  origin [test 2]. Those keep today's rule.
- **The rule:** a face is flat enough if all its corners, those of its holes included, are within a tolerance of one plane. The tolerance is the larger of
  - a millionth of the face's narrow side (its area divided by its length), but at most 0.000025 units. One corner of a rectangle can be off by four times the tolerance [test 2], so this
    limit means about 0.0001 units, and
  - 16 rounding steps of its largest coordinate.
- **One shared function answers "is this face flat?"** All code that asks has to use it, and not the mark that such a face carries:
  - `unwrap`: otherwise a box that was turned by its corners gets 2 charts instead of 6, so its seams and textures move [test 2].
  - `join_faces`, `unimprint`, `split_edge`, `weld`, and points and wires on faces: some of their checks are off for a marked face [test 2].
- **Where it applies:** making a mesh, moving corners (`setPositions` and `co`), `extrude`, `addFace`, `cutHole`, and the full validation. Slanted flat faces get the same tolerance.

| Edit | Refused today | Refused with the tolerance |
|---|---|---|
| Making a turned plate | 200 of 200 | 0 |
| Turning a plate by its corners | 200 of 200 | 0 |
| Bending a turned wall round an axis | 191 of 200 | 0 |
| Extruding a slanted top in a random direction | 127 of 200 | 5, probably because they cross themselves [inferred] |
| Cutting a hole computed on a slanted face | 200 of 200 | 0 |
| A real twist (should be refused) | 200 of 200 | 200 of 200 |

- All rows are [run], for shapes at the origin. Thin faces and places up to 100,000 units away gave the same picture, with the numbers in the measurements.
- **Points and wires on a face need the tolerance too.** Without it, turning a mesh that has one was refused in 100 of 100 cases [test 2].
- **Very narrow faces are still refused sometimes,** as today: a strip 4 long and 0.00001 wide in 34 of 200 turns [test 2].
- **The tolerance has room.** After 100 turns in a row the worst corner was 8.3 rounding steps off its plane [run]. The pressure test's holes were off by about one step.
- **Errors don't add up.** Each edit compares the face with a plane, not with its earlier state.
- **How it is stored:** such a face gets the mark that bent faces have today. Older builds open the file, because reading checks only the links [read, `io_detail.h:189`]. Their
  full validation reports `ProjectionNotAllowed` [inferred].

### Holes

- **Refused:** a hole in a face that is really bent, and a hole that isn't on the face. On a face of 4 × 4, an offset of 3e-6 was accepted and 1e-5 refused [run].
- **Why not allow it when the corners are on the fold:** a hole adds corners, and the whole face is folded again. The surface moved by up to 0.31 in the test [test].
- After a split, the hole has to fit into one triangle. So the advice is to cut holes before splitting.

## Messages

The texts as built are in the [outcome of stage 2](2026-12-27-bent-faces/outcome-stage-2.md#messages). Each keeps the words `NonPlanarFace at face <key>`, which forgedcc's tests look for. The advice is added by the command, and only where it helps.

| Where | Added text |
|---|---|
| `setPositions`, `co` | "the move would bend this face by 0.31. Split it first with ubertopo.complex.triangulate" |
| `extrude` | "a side would be bent. Split the faces next to it first" |
| `cutHole`, bent face | "the face is bent. Split it with ubertopo.complex.triangulate, then cut the hole in one of the triangles" |
| `cutHole`, hole off the face | "corner 2 of the hole is 0.3 off the face". Today this is `Invalid` without a reason [run] |

- Curve edits, procedural graphs and meshes that allow bent faces get no advice, because it wouldn't help there.

## One call that splits and moves

- `setPositions` gets an option `split`, off by default. It splits only the faces that the move would really bend, and then moves the corners, in one undo step. The outputs include `faceIds` and `sourceIds`.
- In the trial, twisting a plate with 18 faces split 16 of them, turning it split none, and raising one corner split one [run].
- It knows where the corners go, so it could choose better diagonals than a split beforehand. The builder of stage 2 should try that for the lopsided roof [inferred].
- It is off by default because a refusal is how an agent learns that it moved the wrong corner.

## Meshes made with `projectable`

They keep working as today, except that holes in bent faces are refused. What the guides should say about them:

- **Turning a bent mesh by its corners can change its shape.** So can moving it or extruding a bent face, unless it is square to the axes [test]. Move the object, or split first.
- **`co` is refused only for a face that is still flat** [test]. Forwarding it to `setPositions` fixes this, and draft 1's trial of that worked [draft 1].
- Volume, clearance, overlaps, thickness, booleans and `unwrap` use the folded triangles, which are the real shape [test].
- A bend can go up to the point where the face's outline crosses itself from every side [read, `face_geom.h`].

## Bands (new in draft 3)

- **What it would do:** cut a mesh, or some of its faces, along parallel planes, so that there are corners where the shape should bend. The shape itself doesn't change.
- **What exists:** the editor can split an edge and split a face from corner to corner, and plugins can use both [read, `editor.h`]. Scripts have neither.
- **Values at new corners** are interpolated along the edge that is cut, by the same rules [read, `editor_impl_vertex_edge.h`]. The command needs no code of its own for UVs.
- **In the procedural graph** (the owner asked on 2026-12-27 whether it belongs there too):
  - The graph has no op that moves the points of a finished shape [read, `shape_ops.h`]. Bands alone would give it nothing to bend, so there it belongs together with ops that bend or twist.
  - `sweep` splits a side into two triangles by itself when it bends by more than a step [read, `sweep.cc`], so the graph has the first half of this plan already, for one op.
  - Shapes in the graph are on whole steps, and the editor works on a mesh. So the function that finds the cuts should be shared, as PD-005 says, and each side writes the result in its own way.
  - An op can't change once it is in the kept texts. So the script command comes first, and the graph's ops get a plan of their own that uses what was learned.
- **What its plan has to settle:** faces with holes, points and wires; keys, materials and UVs along the cut; cuts that pass through a corner or along an edge; and how a caller says where the cuts go.

## Stages

1. **The tolerance and the holes** (UberTopo, **built**): the shared function, everything that has to ask it, the hole's refusal, and `co`. Stage 2 needs the function, and without it the advice to split
   would be given for faces that are only rounded.
   - A new entry in `decisions.md` that changes DEC-014. Design 07 and the comment at `types.h:42` follow.
   - Tests: the tables above; `float` and quantized meshes keep today's answers; the number of charts stays the same after a turn; points and wires on turned faces. `test_ops_extrude` and
     `test_edit_set_positions` expect refusals that go away, and `test_edit_random` has recorded hashes that change [test 2].
   - If question 2 is answered no, this stage has only the function, for choosing diagonals, and the refusal of holes in bent faces.
2. **Splitting** (UberTopo, **built**, see [Outcome of stage 2](#outcome-of-stage-2)): `ops/triangulate`, the command, the option `split` on `setPositions`, the faster check where it is safe, and the advice in the messages.
   - Tests: the tables above, the same diagonals on both sides of plates, a tip of another solid closer than the tolerance, and time for 20,000 faces.
   - After this stage, meshes that have corners where they should bend can be bent.
3. **Bands** (UberTopo, **built**). It has [a plan of its own](2026-12-27-mesh-bands.md).
4. **forgedcc** (for its session): the pin, the script helpers, `docs/plugins.md` ("Flat faces") and `docs/scripting-geometry.md`. Then repeat the trial with a model: "bend this shape" and
   "twist this shape", also on a thin part. It can start after stage 2.
   - `compareRenders` reports every pixel of a split face as changed, because it compares keys [read]. The guide says: split first, then take the picture to compare with.

**Later, each on its own:**

- **Shading.** Splitting makes the picture show the real shape, with visible facets. Three choices: a normal for each triangle, one for each corner within a face, or normals averaged across
  neighbouring faces. Only the last looks smooth [test]. To be decided with pictures of all three.
- **The switch,** if someone needs bent faces that keep their keys.

## Outcome of stage 1

Built on 2026-12-27. The rule is in `topo/flat_enough.h`, and [DEC-031](../decisions.md) and
[design 07](../design/core-data-model/07-topology-api.md) describe it.

**What was tried**

| Edit, on 200 meshes unless it says otherwise | Accepted |
|---|---|
| Making a turned plate, and turning a plate by its corners: at the origin, up to 100,000 units away, and with a thickness of 0.0001 | all |
| Bending a wall of 4 to 15 pieces round an axis (100 walls) | all |
| Extruding the top of a turned box in a random direction | all |
| Two holes computed on a slanted face, and a hole 3e-6 off it | all |
| Turning a mesh with a point and a wire on a face, three times (100 meshes) | all |
| Twisting a box by 1° | none |
| A hole with one corner 1e-5 off the face | none |

- **The upper limit works.** On squares with sides of 50, 100, 1,000 and 10,000, one corner could be 0.00009 off and not 0.00011.
- **`float` and quantized meshes** give today's answers: one step off is refused.
- **`unwrap`** gives a turned box 6 charts, a turned U-shape 10 and a turned cylinder 4, as before the turn.
- **Corners added on an edge** don't change whether a face is flat enough. This was asked for by the plan for bands (branch `mesh-bands`). The distance is measured from the middle between the highest and the lowest corner,
  and the narrow side comes from the area and its center, so neither depends on how many corners an edge has. It holds for 100 squares, L-shapes and squares with a hole, 3 % below and above the limit,
  with each edge split unevenly into 65 pieces and each outline started at another corner, and for 200 squares whose corners were rounded to 32-bit numbers.
- **Undo and redo** are exact in all of these.
- **No recorded hash changed,** not even in `test_edit_random`. The second pressure test saw changes there because the prototype gave quantized meshes a tolerance too.
- **Three tests expected a refusal that is gone on purpose:** a slanted extrusion (`test_ops_extrude`), a turn by the corners (`test_edit_set_positions`) and a turned copy of a box (`test_dcc_proc_placement`).
  They now expect success. The test body behind the last one also refused every face with a flag, and now ignores the mark.
- **Nothing got slower.** Three runs of each version in turn, before and after the change, for a box with 20,184 faces that lies along the axes. The best times: making it 118 and 116 ms, moving every corner
  2.76 and 2.75 s, the full validation 2.47 and 2.50 s, `unwrap` 0.74 and 0.75 s. The same box turned was refused before. Now it takes 1.7 s to move, 1.4 s to validate and 0.86 s to unwrap.

**More places that ask the shared function** than the plan listed: `open_edges`, which finds the outline of a missing face, the flips that improve a flat face's
triangles, and the check for wires that pass through a face.

**Where the built code differs from the plan**

- **`split_edge` and `weld` still need exact positions.** A split point has to be exactly on the edge, and welded vertices have to be at the same place. The middle of a slanted edge is
  often not exactly on it, and is then refused with `NotOnEdge`, as before. The faces round the edge do get the tolerance.
- **Joining** (`join_faces`, `unimprint`) accepts two faces if one of them carries the mark and the other doesn't, as long as both are flat enough. The joined face has to be flat enough too.
- **An edit that makes a face narrower can be refused.** The tolerance follows the narrow side, so a cut can leave a piece that is no longer flat enough for its own size. It is refused
  with `NonPlanarFace`, which is the safer choice.
- **Holes in bent faces are refused in every number type,** and also in meshes made with `projectable`.
- **`co`** calls `set_positions`. In a mesh made with `projectable` it can now bend a face that was flat. The editor's own `set_position` still refuses that.
- **The messages** don't name `triangulate`, which doesn't exist yet:

| Where | Text after `NonPlanarFace at face <key>` |
|---|---|
| `setPositions` | "the move would bend this face by 0.31. Move all the face's corners in one call so that it stays flat, or make the mesh with triangles where it should bend" |
| `co` | the same, with "Move the face's corners together with ubertopo.complex.setPositions" |
| `cutHole`, bent face | "the face is bent, and a hole would change its shape: cut holes while the face is flat" |
| `cutHole`, hole off the face | "corner 2 of the hole is 0.25 off the face: compute the corners on the face's plane" |
| `extrude` | only the distance, "its side would be bent by 0.1". With the tolerance, no test has reached this message in a `double` mesh |

- **The number in "bend this face by"** is the distance from the best plane. One corner of a rectangle that is 1.25 off gives 0.31.

**For stage 2**

- `face_is_bent` (`topo/face_tess.h`) says whether a face is really bent, and `face_flatness` gives its plane and tolerance.
- The advice in the messages is set with `EditSession::on_bend` and in `ops/hole.cc`.
- `editor.h` was about to pass 40 KB, so its options and `intern_geom` moved to `editor_options.h` and `editor_intern.h`.

## Outcome of stage 2

Built on 2026-12-27. The numbers are in [outcome-stage-2.md](2026-12-27-bent-faces/outcome-stage-2.md).

- **`ubertopo.complex.triangulate` and the option `split` of `setPositions` work** as planned, and the messages name them.
- **Volumes are the plan's:** 0.994 with 4 bands and 1.000 with 16, for a box and for thin plates.
- **20,400 faces** take 3.6 s to split if they are exactly flat (the aim was under 4 s) and 6.4 s if they are flat except for rounding. Splitting and moving in one call takes 10 s.
- **Better diagonals for lopsided shapes are left out.** The best rule made T beams, stars and three-sided bars more exact, but it refused 35 of 400 thin-walled shapes that work without it, and it didn't help the
  lopsided roof.
- **Differences from the plan:** the faces are given as `keys` or `ids`, and the advice in two messages says more.

## Left out on purpose

- Commands that bend, twist or smooth. Scripts move the corners.
- An option for the direction of the diagonals. A three-sided bar would gain from one, but more bands do the same.
- Going round a point or wire that lies on a cut, and joining triangles back into larger faces.

## What the drafts did about each finding

**The first test, answered in draft 2:**

| Finding of the pressure test | Answer |
|---|---|
| 1. A hole changes the rest of a bent face | Accepted. Such holes are refused |
| 2. Moving or extruding a bent shape can change it | Accepted. Splitting avoids it, and the row about extrude is corrected |
| 3. A normal for each corner looks worse | Accepted. Shading is a later item |
| 4. Thin bent parts become too thick | Accepted. It is the main reason for splitting and for dropping the switch |
| 5. Messages in the wrong places | Accepted. The commands add the advice, and the words that tests look for stay |
| 6. Holes in slanted flat faces | Accepted, and extended: one tolerance for every edit in every `double` mesh |
| 7. `co` on a bent face | Corrected |
| 7. Points and wires on a flat face | In the table of special faces |
| 7. Nothing says that faces were bent | No longer needed: without the switch, only meshes made with `projectable` have such faces |
| 7. A failed move leaves the option on | No longer applies |

**The second test, answered in draft 3:**

| Finding | Answer |
|---|---|
| 1. The crossing check can't be skipped in every split | Accepted. It is skipped only where the surface stays the same |
| 2. A mesh without bands can't be bent well | Accepted. Question 4, and a stage of its own |
| 3. The tolerance is wrong for quantized and `float` meshes | Accepted. Only `double` |
| 4. Points and wires on a face block a turn | Accepted. They get the same tolerance |
| 5. A turned mesh unwraps differently | Accepted. The chart code asks the shared function |
| 6. The mark turns other checks off | Accepted. The places are listed |
| 7. Symmetrical shapes come out lopsided | Added to the limits. Stage 2 tries better diagonals in the call that splits and moves |
| 8. The stages depend on each other | Accepted. The tolerance comes first |
| 9. Smaller points | Question 2 has the real numbers, and the tolerance has an upper limit. The rest is in the text |

## Not checked yet

- Drags, pictures and saved files through coredcc and forgedcc. Both trials used the editor directly. Stage 1 has tests of the commands `setPositions` and `cutHole` and of `co`.
- Older builds opening files that have such faces.
- The command for bands.
- Faces nearly folded onto each other, holes right beside an edge, and curved edges.
