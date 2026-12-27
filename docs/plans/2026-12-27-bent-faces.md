# Bending a mesh that already exists

- **Status:** draft 2. Nothing is built. Draft 1 was [pressure-tested](2026-12-27-bent-faces/pressure-test.md), and this draft answers its findings. The parts
  that are new here are marked **(new)**. No second reader has tested them.
- **Date:** 2026-12-27, written against `26fd24b`.
- **Asked by:** the owner, through forgedcc. Agents should be able to bend, twist or smooth a mesh they have already made, and get the right shape.
- **Marks:** [run] was tried in a throwaway program for this draft, [test] comes from the pressure test, [draft 1] was run for draft 1, [read] was seen in the code,
  [inferred] wasn't checked. The numbers are in [measurements.md](2026-12-27-bent-faces/measurements.md).

## Summary

- **The problem.** UberTopo refuses to move a corner if that bends a face, unless the mesh was made with the option `projectable`. Scripts have no way around it.
- **The recommendation: split the faces into triangles, and then bend.** A triangle is always flat, so every bend is allowed and the shape is exactly what the
  corners say. This needs one new command, `ubertopo.complex.triangulate`.
- **A second change removes refusals that nobody wants.** Turning a box by moving its corners is refused today, because rounding leaves its faces out of flat by
  about 1e-16. In the trial, 200 of 200 turned meshes were refused. With a small tolerance, none were, and real bends still were [run].
- **The switch of draft 1 is dropped.** It would have allowed bent faces in an existing mesh. With the two changes above it only adds a way to get a wrong shape:
  a thin plate twisted by 45° can come out ten times too thick.
- **Cutting a hole** in a bent face is refused, with advice. Today it can change the rest of the face, or accept a hole that is nowhere near it.

## For the owner

1. **Should scripts get a command that splits faces into triangles?**
   - Recommended: yes. It is what makes bending, twisting and smoothing possible.
   - What a user notices: a rectangle becomes two triangles, so a mesh of boxes has about twice as many faces. The new faces have new keys. Colors, materials and
     texture positions stay.
2. **Should UberTopo accept faces that are flat except for rounding?**
   - Recommended: yes, in every mesh. A face counts as flat if its corners are within a millionth of its narrow side of one plane.
   - What a user notices: turning a shape by its corners, making a turned box, slanted extrusions and holes in slanted faces work without an option.
   - What is lost: a mistake smaller than that is no longer refused. For a wall of 3 m by 3 m the limit is about 2 thousandths of a millimeter.
   - It changes your decision DEC-014, which says that a face must be exactly flat unless the maker of the mesh opts out.
3. **Is it right to drop the switch that allows bent faces in an existing mesh?**
   - Recommended: yes. It can be added later if a real need appears, and draft 1's trial of it still holds.
   - What a user notices: a face can't be bent and keep its key. Meshes that are made with `projectable` work as before.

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
- **Advice for the guides:** make the shape in bands, cut its holes, split it, then bend it. A box without bands has nothing to bend: twisted by 45°, it loses 10 % of its
  volume even in triangles [run].

## The command that splits faces (new)

`ubertopo.complex.triangulate`, with a helper `triangulate(ctx, name, faces?)` in forgedcc's `geometry.ts`.

- **Inputs:** `block`, `elements` (the faces' keys) and `expectVersion`. Without `elements` it splits every face. An empty list is refused, as `extrude` does, so
  that a filter that found nothing doesn't split the whole mesh.
- **Outputs:** `faceIds`, the new triangles, and `sourceIds`, a list of the same length with the face that each came from. Also `version`.
- **Triangles are left alone** and aren't listed, so calling it twice does nothing the second time [run].
- **All or nothing:** if one face can't be split, nothing changes, and the message names that face.
- **It is one undo step,** and undo and redo are exact [run].

| What | After the split |
|---|---|
| Vertices and old edges | keep their keys and values |
| The split face's key | is gone until undo, so an object reference to it finds nothing. `sourceIds` leads to the new faces |
| New keys | follow from the old key and the cut: the same call gives the same keys, in any order of the list [run] |
| Materials and other values on faces and their sides | copied to each triangle [run]. Values that are declared as amounts are divided by area [read, `propagate.h`] |
| UVs and other values at corners | kept: all 156 corners were right [run] |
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
- **To do in stage 1:** skip that check between triangles of one split. The split doesn't move the surface by more than the tolerance, so it can't make faces cross that didn't
  already [inferred]. The aim is under 4 s for 20,000 faces.

## Faces that are flat except for rounding (new)

- **The rule:** a face is flat enough if all its corners, those of its holes included, are within a tolerance of one plane. The tolerance is the larger of
  - a millionth of the face's narrow side (its area divided by its length), and
  - 16 rounding steps of its largest coordinate.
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
- **The tolerance has room.** After 100 turns in a row the worst corner was 8.3 rounding steps off its plane [run]. The pressure test's holes were off by about one step.
- **Errors don't add up.** Each edit compares the face with a plane, not with its earlier state.
- **How it is stored:** such a face gets the mark that bent faces have today. Older builds open the file, because reading checks only the links [read, `io_detail.h:189`]. Their
  full validation reports `ProjectionNotAllowed` [inferred].

### Holes

- **Refused:** a hole in a face that is really bent, and a hole that isn't on the face. On a face of 4 × 4, an offset of 3e-6 was accepted and 1e-5 refused [run].
- **Why not allow it when the corners are on the fold:** a hole adds corners, and the whole face is folded again. The surface moved by up to 0.31 in the test [test].
- After a split, the hole has to fit into one triangle. So the advice is to cut holes before splitting.

## Messages

Each keeps the words `NonPlanarFace at face <key>`, which forgedcc's tests look for. The advice is added by the command, and only where it helps.

| Where | Added text |
|---|---|
| `setPositions`, `co` | "the move would bend this face by 0.31. Split it first with ubertopo.complex.triangulate" |
| `extrude` | "a side would be bent. Split the faces next to it first" |
| `cutHole`, bent face | "the face is bent. Split it with ubertopo.complex.triangulate, then cut the hole in one of the triangles" |
| `cutHole`, hole off the face | "corner 2 of the hole is 0.3 off the face". Today this is `Invalid` without a reason [run] |

- Curve edits, procedural graphs and meshes that allow bent faces get no advice, because it wouldn't help there.

## One call that splits and moves (new)

- `setPositions` gets an option `split`, off by default. It splits only the faces that the move would really bend, and then moves the corners, in one undo step. The outputs include `faceIds` and `sourceIds`.
- In the trial, twisting a plate with 18 faces split 16 of them, turning it split none, and raising one corner split one [run].
- It is off by default because a refusal is how an agent learns that it moved the wrong corner.

## Meshes made with `projectable`

They keep working as today, except that holes in bent faces are refused. What the guides should say about them:

- **Turning a bent mesh by its corners can change its shape.** So can moving it or extruding a bent face, unless it is square to the axes [test]. Move the object, or split first.
- **`co` is refused only for a face that is still flat** [test]. Forwarding it to `setPositions` fixes this, and draft 1's trial of that worked [draft 1].
- Volume, clearance, overlaps, thickness, booleans and `unwrap` use the folded triangles, which are the real shape [test].
- A bend can go up to the point where the face's outline crosses itself from every side [read, `face_geom.h`].

## Stages

1. **The command that splits faces** (UberTopo): `ops/triangulate`, the command, the faster check, and the advice in the messages. It delivers the purpose alone, and doesn't depend on question 2.
   - Tests: every row of the tables above, the same diagonals on both sides of plates, and time for 20,000 faces.
2. **The tolerance and the holes** (UberTopo): one function that all edits, the builder and the validation use, the hole's refusal, and `co`.
   - A new entry in `decisions.md` that changes DEC-014. Design 07 and the comment at `types.h:42` follow.
   - If question 2 is answered no, the refusal of holes in bent faces is still worth doing.
3. **The option `split`** on `setPositions` (UberTopo). It needs both earlier stages.
4. **forgedcc** (for its session): the pin, the script helpers, `docs/plugins.md` ("Flat faces") and `docs/scripting-geometry.md`. Then repeat the trial with a model: "bend this shape" and
   "twist this shape", also on a thin part. It can start after stage 1.

**Later, each on its own:**

- **Shading.** Splitting makes the picture show the real shape, with visible facets. Three choices: a normal for each triangle, one for each corner within a face, or normals averaged across
  neighbouring faces. Only the last looks smooth [test]. To be decided with pictures of all three.
- **The switch,** if someone needs bent faces that keep their keys.

## Left out on purpose

- Commands that bend, twist, smooth or cut a mesh into bands. Scripts move the corners, and make bands when they make the mesh.
- An option for the direction of the diagonals. A three-sided bar would gain from one, but more bands do the same.
- Going round a point or wire that lies on a cut, and joining triangles back into larger faces.

## What draft 2 did about each finding

| Finding of the pressure test | Answer |
|---|---|
| 1. A hole changes the rest of a bent face | Accepted. Such holes are refused **(new: the tolerance as measured)** |
| 2. Moving or extruding a bent shape can change it | Accepted. Splitting avoids it, and the row about extrude is corrected |
| 3. A normal for each corner looks worse | Accepted. Shading is a later item |
| 4. Thin bent parts become too thick | Accepted. It is the main reason for splitting and for dropping the switch **(new)** |
| 5. Messages in the wrong places | Accepted. The commands add the advice, and the words that tests look for stay |
| 6. Holes in slanted flat faces | Accepted, and extended: one tolerance for every edit in every mesh **(new)** |
| 7. `co` on a bent face | Corrected |
| 7. Points and wires on a flat face | In the table of special faces |
| 7. Nothing says that faces were bent | No longer needed: without the switch, only meshes made with `projectable` have such faces |
| 7. A failed move leaves the option on | No longer applies |

## What to attack next

- Whether the check for crossing faces can really be skipped inside a split.
- The tolerance far from the origin, and in quantized and `float` meshes. Only `double` was tried.
- Everything through coredcc and forgedcc. The trial used the editor directly.
