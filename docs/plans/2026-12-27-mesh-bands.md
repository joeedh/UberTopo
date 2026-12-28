# Cutting a finished mesh into bands

- **Status:** draft 2, changed after a [pressure test](2026-12-27-mesh-bands/pressure-test.md) ("What the pressure test changed" below). The owner approved it on 2026-12-27 and answered yes to both questions. **Stages 1 and 2 are built** ([outcome of stage 2](2026-12-27-mesh-bands/outcome-stage-2.md), with what differs from this plan). Stage 3, in forgedcc, is not.
- **Date:** 2026-12-27, written against `26fd24b`.
- **Asked by:** the owner, who decided on 2026-12-27 that scripts get a command for this. It is stage 3 of `docs/plans/2026-12-27-bent-faces.md` (on the branch `bent-faces`), called "the parent plan" here.
- **Marks:** [run] was tried in a throwaway program, by the author or in the pressure test. [read] was seen in the code. [inferred] wasn't checked. [new] is a rule of draft 2 that nobody has tried.

## Summary

- **The problem.** A shape can only bend where it has corners. A finished box has them only at its ends, so twisting it by 45° loses 10 % of its volume.
- **The recommendation: one command, `ubertopo.complex.cutBands`.** The caller gives a direction and either a number of bands or a list of places.
  Every face that a cut crosses is divided there. The shape doesn't change.
- **It works for all four uses that were asked for** [run]: a twisted box, a bend in the middle of a plate, a plate curved in two directions, and a cube smoothed into a ball.
  For the box and the plates, the volumes are the same as for meshes made with bands from the start.
- **It is a new function on the editor's existing operations,** which split edges and faces. The booleans can't do it for the meshes that scripts make.
- **It is built after stage 2 of the parent plan.** Its messages and nearly every bend need the splitting into triangles, and it needs stage 1's tolerance for rounding.
  Without the tolerance, 185 to 189 of 200 ordinary prisms were refused, and all of the prisms with corners on a grid [run].
- **Speed:** cutting a box into 20,400 faces took 142 s at first, and 11.5 s after a small repair in the check for crossing faces [run].
  The repair makes ordinary edits faster too, so it gets a pull request of its own, before the command.

## For the owner

Both were answered with yes on 2026-12-27. The owner also approved starting the repair of the cells (stage 1) at once.

1. **May a caller also give a list of places instead of a number of bands?** Answer: yes.
   - Recommended: yes. Draft 1 recommended the opposite. The pressure test showed that rounding off the end of a bar needs narrow bands near the end and wide ones further in, which would take one call for each cut.
   - What a user notices: "twist this box" stays one call with a number. Uneven bands, or a single cut, are one call with a list. A call can't have both.
2. **May saved references to bands be lost when the number of bands changes?** Answer: yes.
   - Recommended: yes. A cut face is replaced by its pieces, and other numbers of bands give the pieces other keys. The parent plan's splitting does the same.
   - What a user notices: a script that picks "the third band" must use the list that the command returns. If it is run again with 8 bands instead of 4, keys that were written down before point at nothing.

## What the pressure test changed

The cutting held: in more than 20,000 trials no accepted cut gave an invalid mesh, left a face across a cut or changed the shape, and undo was exact.

| What broke in draft 1 | Now |
|---|---|
| A new corner's key could already be taken, so a second cut was refused | A rule for taken keys ("Values, keys and outputs") |
| Turned blocks of rooms with shared walls were refused, 35 of 400 | The primitive settles all faces round an edge before it sorts them ("Rounding") |
| 7 of 4,000 solids with touched holes were refused, and 400 touched holes crashed the prototype | Cuts are compared without their direction, and a list of open work replaces the recursion |
| "A bend round an axis needs no triangles" | True only for rectangular outlines. The guide always uses `split` |
| "4 bands give 1 %, 16 give 0.1 %" | Numbers for each kind of profile |
| The repair was said to be enough for speed | Many narrow bands stay slow, so the number of cuts has a limit |
| Several wrong calls gave no message | Ends outside the mesh are refused, and the number of cuts is returned |
| Stage 1 didn't wait for the splitting | It does |

## How a caller says where the cuts go

The helper in forgedcc, with the command's inputs of the same names (`faces` is `elements` there):

```ts
cutBands(ctx, 'Box', {along: [0, 0, 1], count: 16})                 // twist a box about z
cutBands(ctx, 'Plate', {along: [1, 0, 0], count: 8, from: 4, to: 6}) // bend a plate between x = 4 and x = 6
cutBands(ctx, 'Bar', {along: [1, 0, 0], at: [0.1, 0.3, 0.7, 1.5]})   // round off a bar's end
```

- **`along`** is the direction in which the bands follow each other. The cuts are square to it. Its length doesn't matter.
- **`count`** is the number of bands between `from` and `to`. All of them have the same width.
- **`from` and `to`** are distances along the direction from the mesh's origin, so x coordinates for `[1, 0, 0]`. Left out, they are the two ends of the chosen faces.
  - They are in the mesh's own coordinates, before the object's transform. The description says so, and that `box` starts at its origin and isn't centered around it.
  - The helper also takes a point, `[x, y, z]`, for each of them and in `at`, and computes the distance [new]. For a slanted direction a corner's position is what a caller knows.
- **`at`** is a list of distances, one for each cut, in any order. It can't be combined with `count`, `from` or `to`.
- **There are cuts at `from` and `to` too,** because a bend needs corners where it starts and stops. At the ends of the mesh there is nothing to cut, so nothing happens there.
  - An end closer than a thousandth of a band's width to the end of the mesh counts as the end [new]. Otherwise a direction written as `[0.866, 0.5, 0]` for a plate turned by 30° gives needle faces there [run].
- **`faces`** limits the cuts to some faces. Left out, all faces are cut. An empty list is refused, as in the parent plan.
- **One cut** is `at` with one number.

| Use | Calls | Result [run] |
|---|---|---|
| Twist a box of 4 × 4 × 4 by 45° | 1 | volume 0.902 of the right one with 1 band, 0.994 with 4, 1.000 with 16 |
| Bend a sheet 0.2 thick by 90° in its middle, inner radius 1 | 1 | 0.937 with 1 band, 0.996 with 4, 0.999 with 8. No face had to be split into triangles, because the sheet is a rectangle |
| Curve a plate of 8 × 8 into a dome | 2 | same volume as a plate made as a grid, to 4 digits |
| Smooth a cube into a ball | 3 | 0.983 with 8 bands a side, 0.996 with 16 |

What the other forms would have cost [inferred]:

- **A list of planes,** each with a point and a normal: covers everything, but takes six numbers for each cut, and one wrong normal gives a skewed cut that nothing reports.
- **Only a list of distances:** the caller has to compute the list even for a plain twist, and is easily off by one or forgets the ends of the bend. As a second form beside `count` it is `at`.
- **A largest width:** the caller doesn't know how many faces come out, and the direction is needed anyway.
- **"Around this bend":** the command would have to know about bends. The parent plan leaves those commands out.
- **Several directions in one call:** harder to explain. `undoGroup` already makes several calls one undo step [read, forgedcc's `steps.ts`].

**Refusals** say what to do next:

- No cut meets the faces: "along this direction the faces reach from 0 to 4" [run, without the wording].
- `from`, `to` or a place in `at` lies outside the faces' reach by more than a thousandth of a band's width (with `at`, of the reach): the message names the reach. In draft 1, `from: 8, to: 28` on a box that ends at 10 made one cut and said nothing [run].
- `from` above `to`, or equal to it: "`from` must be below `to`; for one cut use `at`".
- `at` together with `count`, `from` or `to`, and neither `at` nor `count`.
- `count` is 1 and neither end is given, so there is nothing to cut; a direction of length zero; cuts closer together than rounding allows.
- Only faces square to the direction were chosen: "these faces have no length along this direction".
- More than 1,000 cuts in one call. On a long box, 1,000 bands take about 11 s and 4,000 take three minutes [run].
- The solid side can't be determined any more after the cuts: "too far from the origin for its size, move it closer" ("Known limits").

**What still can't be noticed:** ends given in world coordinates for an object that was moved by less than its length. The command returns how many cuts met something and how far the faces reach, so a script can compare.

## What is cut

- **Every chosen face that a cut crosses,** also a face between two solids. Two boxes that share a face stayed two solids [run].
- **Only the surface.** A cut adds corners and edges, and doesn't divide the inside.
- **A face that isn't chosen** isn't cut, but gets new corners on the edges it shares with one that is.
- **Loose wires** aren't cut, because they belong to no face.

| Case | What happens |
|---|---|
| L-shaped faces, combs, U-shaped holes | each crossing is cut on its own [run] |
| A cut crosses holes | the cut goes from the outline to the hole and on from its other side [run] |
| A cut only touches a hole at one corner | the face needs one more cut, from another corner of the hole to the outline, because a loop may not touch itself. The command adds it, unless one of the other cuts already goes there, in either direction [run]. Holes still to do are kept in a list, because 400 of them overflowed the stack of the prototype |
| A cut through a corner, or along an edge or a face | uses what is there [run] |
| A cut almost through a corner | uses that corner if it is closer than a millionth of the band's width, or 16 rounding steps. Otherwise there is a very narrow piece [run] |
| Points or wires on a face, beside the cut | stay, on the right piece [run] |
| Points or wires on the cut | refused, naming them, as when splitting into triangles [run] |
| Edges with more than two faces | all faces round the edge get the new corner [run, with two boxes and with blocks of 2 × 2 × 2 rooms] |
| Curved edges and faces with a curved surface | refused, naming the edge or face [read] |
| Faces that are really bent | refused: "split it into triangles first". Cutting would fold the face again and change the shape. After a split it works [run] |
| The same call again | changes nothing [run]. The operator adds no undo step, but the command does ([still open](2026-12-27-mesh-bands/outcome-stage-2.md#changed-after-it-was-built)) |

**Trial with random shapes:** 1,186 prisms with up to 4 holes in each end, cut along x, diagonally and in random directions, some of them turned, some with corners on the cuts. None was refused, all were
valid, and no face was left across a cut. The volume changed by less than 1e-14 of its size, and undo and redo were exact [run].

## Rounding, and what it needs from stage 1

- **If the direction is an axis,** the new corners have exactly the coordinate that was asked for. On slanted edges they are still off the edge by up to about a rounding step.
- **Today that is refused** before any face is looked at: `split_edge` wants a point exactly on the edge [read, `editor_impl_vertex_edge.h:312`].
- **The new corners are well inside the tolerance.** On turned plates, up to 1,000 units from the origin, the worst was 2.5 rounding steps off its plane. The tolerance is at least 16 [run].

Three things follow:

1. **Edges are split at a fraction, not at a point.** A new primitive takes an edge and a list of fractions, and computes the points itself.
   - It first asks the shared function about **every** face round the edge, and only then sorts those faces. In the other order, a face that still counts as exactly flat seems to lie on its neighbor, and 35 of 400
     turned blocks of rooms were refused with `RadialTie`. With this order none of 800 were [run].
   - It is a new kind of journal entry, added at the end of the list, with its case for replaying [read, `edit_types.h`, `editor_impl_apply.h`].
   - `split_edge_at` does this for curved edges already [read, `editor.h`].
   - Passing points failed for one turned box [run], probably because a short piece near the origin has smaller rounding steps than the whole edge [inferred].
2. **A request to stage 1: adding corners on an edge must not change whether a face counts as flat.** The prototype measured from the average of the corners, and that average moves when corners are added. 19 of 100 squares
   with corners rounded to 32-bit numbers were refused at 64 bands. Measured from the middle between the highest and lowest corner, none of 40 were [run]. The measure for the face's length needs the same care.
3. **Narrow bands have a smaller tolerance,** because it follows the narrow side. That matters only for faces with many corners that were rounded before. For a disc with 48 corners in 32-bit numbers,
   7 of 29 were refused at 16 bands and 27 of 29 at 64. None were after splitting it into triangles first [run]. The message says: "use fewer bands, or split this face first".

## Values, keys and outputs

| What | After the cut |
|---|---|
| Materials and other values on faces and their sides | copied to every piece [run] |
| UVs and values at vertices | interpolated along the cut edge. All 218 corners were right, to rounding [run] |
| Edge values and seams | both halves of a cut edge keep the value. New edges have the column's default, so they are no seam [run] |
| Solid and empty marks | copied to every piece [read, `editor_impl_split.h`] |
| Other values on a solid's inside | can be lost [run], as in the parent plan |
| Keys of old vertices, uncut edges and uncut faces | stay |
| Keys of cut faces and cut edges | are gone until undo |
| New keys | follow from the old ones. A reversed list of faces gave the same keys [run]. Another number of bands, or one call for each cut, gives others [run] |

- **Keys that are already taken** [new]. An edge's key follows from its two corners, and the key of a corner on it from the edge. If a sheet is cut and its side is then closed with `addFace` over the old corners, the new edge
  has the key of the edge that was cut, and cutting it asks for a corner key that exists. That was refused with `DuplicateId` [run].
  - The new primitive derives the key from the edge and the fraction. If that key is taken, it adds a number to what it derives from, 1, 2 and so on, until a key is free.
  - The journal keeps the keys that were given, so replaying doesn't search again. The rule can't change after the first release, because keys are saved in files.
- **Outputs:** `cuts`, how many cuts met a face, and `reach`, the two ends of the chosen faces along the direction. `faceIds` (the pieces) and `sourceIds` (the face that each came from), as in the parent plan's `triangulate`. Also `vertIds`, the new corners, and `version`. Faces that weren't cut aren't listed.
- **The helper also returns `faces`:** the chosen faces as they are now, pieces and uncut ones. A second call in another direction needs that list.

## Bands first, then split and bend

- **The parent plan's diagonals still match after bands were cut.** For the box, for plates 0.2 and 0.05 thick, for a plate turned by 30° and for an L-shaped wall, the volumes were equal to 4 digits to those of meshes made
  with bands: 0.994 with 4 bands, 1.000 with 16 and 64 [run]. The same holds for a thin plate turned at random and cut along its own long side [run].
- **A bend round an axis needs no triangles only if the outline is a rectangle.** Slanted sides, and corners or holes between two cuts, don't stay flat. Plates that narrow, a triangle, a disc, an L-shape and plates with holes
  were all refused without `split`. With it all worked, with volumes of 0.991 to 0.997 at 4 bands and 0.999 to 1.000 at 16 [run]. The guide always uses `split`.
- **How many bands are enough depends on the profile.** Volume after a twist by 45°, divided by the right one [run]:

| Profile | 4 bands | 16 bands | 64 bands |
|---|---|---|---|
| Box, hexagon, 48-sided bar, square and round tube | 0.994 | 1.000 | 1.000 |
| Star | 1.008 | 1.003 | 1.001 |
| T beam | 1.044 | 1.012 | 1.003 |
| Triangle | 0.956 | 0.990 | 0.998 |

- The guide gives bands for each 45°: a twist by 180° needs four times as many. Whether better diagonals help the T beam and the triangle is tested in the parent plan's stage 2, which tries other diagonals anyway.
- **The other order also works** [run], but gives many more faces.

## What it is built on

| Base | For | Against |
|---|---|---|
| **`split_edge`, `split_face` and `connect_loops`** (recommended) | Work on every mesh, carry values, go through holes, and are undone exactly | The command has to find the cuts and their order itself, about 400 lines in the prototype |
| Imprint | Made for drawing lines on faces | Needs a wire on the face for each cut first. It can't cross a hole [read, `editor_impl_imprint.h`], and it ends in the same function as `split_face` |
| Booleans | Handle every crossing | Only for quantized meshes [read, `csg/evaluate.h:50`], and make a new mesh. They join pieces of one face again, so the cuts would vanish [read, `csg/merge.cc:81`] |
| `dcc/region_clip.h` | – | Only answers whether something is inside a region [read] |

- **The steps:** find the corners that are on a cut, split the edges, find the cuts in each face, and divide the face at the cut nearest its middle until none is left.
- **`ops/bands.h`** is a plain function over `Editor<C>`. The command checks the inputs and calls it.
- **All or nothing, and one undo step** [run].

## Speed

| What, in one call [run] | Time | Of that, the check for crossing faces |
|---|---|---|
| A box, second call: 402 to 20,400 faces | 11.5 s (142 s before the repair) | 7.7 s (138 s) |
| A mesh of 20,400 faces, one cut | 0.5 s | 0.3 s |
| The same, 9 cuts | 2.5 s | 2.0 s |
| A disc with 1,000 corners, 99 cuts | 1.5 s | 1.0 s |

- **The repair:** the check sorts faces into cells whose size is chosen once, from the faces at that time [read, `face_grid.cc:255`]. After a box was cut into small pieces, nearly all of them were in the same few
  cells. When more than half of the faces have changed, the cells are now chosen again.
  - 769 accepted moves had no crossing that a full check found, and undo and redo were exact [run].
  - It helps ordinary edits: on a box of 7,440 faces, moving 400 corners took about 0.2 s instead of 2.3 s [run]. A mesh made as a grid wasn't timed.
- **Long, narrow bands stay slow.** They lie side by side in the same cells, whatever size is chosen. On a box of 100 × 100 × 1 the check took 0.7 s for 250 bands, 10.6 s for 1,000 and 185 s for 4,000 [run]. Hence the limit.
- **The check isn't skipped.** The surface stays the same only for faces that are exactly flat. The others are folded again within the tolerance, which can push them through another solid that is closer than that (found by the parent plan's second
  pressure test). Skipping it for exact cuts can come later.
- **A turned box** took 3.3 s for 402 faces, mostly because each new corner checked its whole faces again [inferred]. The new primitive checks once.
- Undoing the 20,400 faces took 0.1 s and redoing them 3.9 s.

## What the procedural graph can share

- **The seam is the function that finds the cuts:** from outlines and planes to the places on edges and the pairs of corners to connect. It needs no editor, so it should be a file of its own.
- **The writing isn't shared.** PD-005 keeps operators that change a mesh on the editor, and shapes in the graph have their points on whole steps [read, `shape/shape.h`].

## Stages

1. **UberTopo: the repair of the cells (built),** a pull request of its own. It needs nothing from either plan.
   - The permanent test of the cells, moves on a cut box compared with a full check, and times by hand, also for a mesh made as a grid.
2. **UberTopo: the command (built),** after stage 2 of the parent plan.
   - The primitive that splits an edge at fractions with its journal entry and its rule for keys, `ops/bands`, and the command with its messages.
   - Tests: the table of cases; 200 random prisms with holes; volumes of the twisted profiles, the thin plate and the bent sheet; all values and keys; undo and redo; the same call twice; refusals that leave the mesh
     as it was; `float` and quantized meshes; times for 20,000 square faces and 1,000 narrow bands, by hand.
   - Tests for what broke: the sheet closed with `addFace`, the turned block of rooms, a solid cut along (1, 1, 1) with touched holes, a plate with 400 touched holes, and each wrong call.
3. **forgedcc** (for its session).
   - `cutBands` in `geometry.ts`, which drops the cached view like the other edits.
   - `docs/scripting-geometry.md`, "Editing": the calls above, and the order: holes first, then bands, then one `setPositions` with `split`. `docs/plugins.md`, "Flat faces": the function for plugins.
   - Then the trial with a model that the parent plan has: "twist this box", "bend this plate in its middle".

## Left out on purpose

- Cuts that aren't parallel, and cuts in several directions in one call.
- Commands that bend, and choosing the number of bands from an angle. The guide has the table of profiles.
- Joining bands into larger faces again, dividing the inside of a solid, and going round points and wires on a cut.
- The graph's ops, which get a plan of their own.

## Known limits

- **Far from the origin,** working out which side is solid can fail. That is an older fault: plates made with their bands from the start fail as often [run].
  - Up to 10,000 units nothing failed. At 30,000 units 10 of 100 plates 0.02 thick did, and at 100,000 many do [run]. The whole command is then taken back, so the mesh is safe [read].
  - The repair is a task of its own: measure the volume from a point near the solid instead of from the origin.
- **Quantized and `float` meshes** don't get the tolerance, so most slanted cuts can't work there [read]. The command refuses a slanted direction for them at once and says why [new].
  Along an axis, a slanted edge can still be refused; the message names the edge.
- **Discs with corners in 32-bit numbers** are refused when they aren't at the origin: 12 of 14 already at 4 bands [run]. The message says to split the face first.
- **Two solids closer than about 4e-15** can be refused with `Invalid` [run].

## Not checked yet

- Everything through coredcc and forgedcc: the command, drags, pictures, saved files and references from objects.
- Curved edges, and the rules marked [new].
- The dome and the ball were run only by the author.
