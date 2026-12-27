# Pressure test of draft 1: cutting a finished mesh into bands

- **The plan:** [2026-12-27-mesh-bands.md](../2026-12-27-mesh-bands.md), draft 1, against 26fd24b.
- **How:** a reader who had the plan, the code and the author's trial patch, but not the author's reasoning, tried to prove the plan wrong. The patch was moved onto the real
  tolerance of the branch `bent-faces` (`flat_enough.h`) and run with new throwaway programs (clang-cl, RelWithDebInfo). None of that code is in this commit.
- **Marks:** [run] was measured here, [read] was seen in the code, [inferred] wasn't checked. Other programs were running, so times are rough.

## Result

- **The cutting holds.** In more than 20,000 trials no accepted cut gave an invalid mesh, left a face across a cut or changed the shape, and undo was exact. What broke were refusals.
- **Broken:** keys of new corners can collide, turned meshes with shared walls are refused, one case with touched holes is refused, and hundreds of touched holes crash the patch.
- **Broken:** a bend needs triangles for nearly every outline except a rectangle, and the guide's numbers of bands are wrong for some profiles.
- **Too optimistic:** the repair of the crossing check doesn't help with many long, narrow bands.
- **The call is good, but several wrong calls say nothing.** A list of places should be an option from the start.

## Findings, in order of importance

### 1. A new corner's key can already be taken

- **Scenario** [run]: a sheet of 4 × 4 is cut at x = 2 and the ridge is raised. `addFace` closes the side with a triangle over the old corners. Another cut at x = 2 or at x = 1 is refused with
  `DuplicateId`, without an explanation.
- **Why** [read]: an edge's key follows from the keys of its two corners, and the key of a split's corner only from the edge's key. The new edge between the old corners has the key of the edge that was
  cut before, so its split asks for a corner key that exists.
- **What the plan should change:**
  - The new primitive needs a rule for its keys. If a key is taken, it should derive another one from it with a number, until one is free.
  - Adding only the fraction to the key isn't enough, because a second cut at the same place still collides.
  - Decide this before the first release, because keys are saved in files. Add the scenario to the tests.

### 2. Turned meshes with shared walls are refused

- **Scenario** [run]: a block of 2 × 2 × 2 rooms with shared walls, turned at random, 12 cuts in a random direction. 35 of 400 were refused with `RadialTie`, and 42 of 400 with half of the faces chosen.
  None were when the block wasn't turned.
- **Why:** the new corner is a rounding step off the edge. `split_impl` sorts the faces round the edge before all of them count as "flat except for rounding". For a face that still counts as exactly flat, the next
  corner on the same edge then decides its side, so two faces seem to lie on each other. The plan's "asks the shared function once for each face around it" allows the same mistake.
- **What the plan should change:** the primitive first settles all faces round the edge, and only then sorts them. With that order, none of the 800 were refused [run]. The plan's two boxes don't show the fault,
  so this block belongs in the tests.

### 3. A bend round an axis does need triangles, unless the outline is a rectangle

- **Scenario** [run]: 90° bends of a plate that narrows from 4 to 2, a triangle, a disc, an L-shaped plan with its step in the bend, and plates with a square or a diamond-shaped hole.
  Plain `setPositions` refused all of them with `NonPlanarFace`. With `split` all worked, with volumes of 0.991 to 0.997 at 4 bands and 0.999 to 1.000 at 16.
- **Why:** the top and the bottom of a plate stay flat between two cuts only if they have no corner between those cuts. A side that is slanted in plan isn't flat after the bend, because its upper and lower edges
  turn by the same angle at different distances from the axis.
- **What the plan should change:** say "a rectangle bent along its side needs no triangles; use `split` for everything else", and always use `split` in the guide's example.

### 4. The numbers of bands in the guide are wrong for some profiles

Volume after a twist by 45°, divided by the right one [run]:

| Profile | 4 bands | 16 bands | 64 bands |
|---|---|---|---|
| Hexagon, 48-sided bar, square and round tube | 0.994 | 1.000 | 1.000 |
| T beam | 1.044 | 1.012 | 1.003 |
| Star | 1.008 | 1.003 | 1.001 |
| Triangle | 0.956 | 0.990 | 0.998 |

- For the T beam and the triangle, four times as many bands only make the error about four times smaller. The guide promises 1 % at 4 bands and 0.1 % at 16.
- A twist by 180° with 4 bands gives 0.90 for the regular profiles and 0.77 for the triangle.
- **What the plan should change:** give the numbers for each kind of profile, and as bands for each 45°. It should also test whether better diagonals help (the parent plan leaves that to its stage 2).

### 5. Touched holes: a refusal and a crash

- **A refusal** [run]: 7 of 4,000 solids cut along (1, 1, 1) were refused with `Adjacent`. The extra cut that joins a touched hole to the outline was itself one of the other cuts, in the opposite direction, and the patch then
  tried to make it again. Comparing both directions fixed all 7.
- **A crash** [run]: a plate with 400 round holes that are all touched by a cut overflowed the stack. The patch calls itself once more for each such hole. With 256 holes it took 10 s, of which the cutting took 8 s.
- **What the plan should change:** use a list of open work instead of recursion, compare cuts without their direction, and test both cases.

### 6. The repair of the crossing check is right, but doesn't cover many narrow bands

| Bands in one call, on a box of 100 × 100 × 1 [run, with the repair] | Faces | The check |
|---|---|---|
| 250 | 1,002 | 0.7 s |
| 500 | 2,002 | 2.8 s |
| 1,000 | 4,002 | 10.6 s |
| 4,000 | 16,002 | 185 s |

- **Why:** the cells are as large as a typical face is long. Long, narrow bands lie side by side in the same cells, whatever is chosen.
- **What the plan should change:** give `count` an upper limit with a message, and add such a box to the time test.
- **The repair itself holds.** 769 accepted moves had no crossing that a full check found, and undo and redo were exact [run]. Undo and redo don't use the cells' size [read]. The permanent test of the
  cells passes [run].
- **It helps ordinary edits too** [run]: on a box cut into 7,440 faces, moving 400 corners took about 0.2 s instead of 2.3 s, and moving all took 2.6 s instead of 22.9 s.
- It changes every edit and doesn't depend on bands, so it should be a commit and a pull request of its own, before the command. Ordinary edits on a mesh made as a grid weren't timed.

### 7. Wrong calls that say nothing

| Task and likely mistake | What happens [run unless marked] |
|---|---|
| Bend in the middle of a box from 0 to 10, but `from` and `to` given in world coordinates, 104 to 106 | refused, which is good |
| The same with an object moved by less than its length | bands in the wrong place, no message [inferred] |
| `from: 8, to: 28, count: 10` on the same box | 1 cut instead of 9, no message |
| `from: -100, to: 100, count: 10` | no cut, and it succeeds without a change |
| `along: [1, 1, 0]` with x coordinates for the ends | bands in the wrong place, because the distances are along the slanted direction |
| A plate turned by 30°, `along: [0.866, 0.5, 0]`, from 0 to 10 | needle faces at both ends, edges 5e-5 long. The exact direction gives none |
| Only faces square to the direction chosen | "two cuts are at the same place", which is misleading |

- **What the plan should change:**
  - Return `cuts`, how many cuts met something, and the reach of the faces along the direction. Refuse `from` or `to` outside the reach by more than rounding, naming the reach. That catches three of the rows.
  - Let `from` and `to` also be points, `[x, y, z]`. For a slanted direction, a corner's position is what a caller knows.
  - Say in the description: the mesh's own coordinates, before the object's transform. `box` starts at its origin and isn't centered around it.
  - Say what happens with `from` above `to` (the patch sorts them), only one end given, equal ends with a `count`, and different ends without one.
- **Tasks that went well** [run]: a box that isn't at the origin when the ends are left out, and a column that is tapered and twisted by 90° in one `setPositions` (0.998 with 16 bands).
- **An L bracket** [inferred]: the cuts also cross the other leg where it reaches into the range. `faces` can't prevent that, because both legs share the profile faces. The extra cuts do no harm.
- **Smoothing and rounding off an end** were only written as calls, not run. The first is easy to write, for the second see the owner's question.

### 8. Far from the origin: an older fault, but this command makes users meet it

- **Not caused by the cutting.** Plates made from arrays with the bands already in them fail as often as cut ones. At 100,000 units, 40 turned plates of 4 × 4 × 0.2 each: 7 against 5 with 4 bands, 23 against 20 with 16,
  32 against 30 with 64 [run]. The volume check allows for more rounding with more faces, until it can't tell the sign [read, `face_volume.h`].
- **What a user sees** [run]: at 1,000 and 10,000 units nothing fails, also with plates 0.02 thick. At 30,000 units, 10 of 100 of those thin plates fail.
- **The mesh is safe** [read]: the wrapper rebuilds the solids after the cut, and a failure there takes the whole command back.
- **What the plan should change:** a message that says "too far from the origin for its size, move it closer", and a separate task to measure the volume from a point near the solid instead of from the origin.

### 9. Stages and journal

- **The advice "split it into triangles first" needs the parent's stage 2.** If stage 1 of this plan is merged earlier, its messages name a command that doesn't exist. Either wait for the parent's stage 2, or leave the
  advice out until then. The other stages can be merged without a broken state.
- **The new primitive needs its own kind of journal entry,** added at the end of the list, and a case for replaying it [read, `edit_types.h`, `editor_impl_apply.h`]. The plan doesn't mention that.

### 10. Smaller points

- **Keys depend on how the cuts were made** [run]. With 8 bands instead of 4, 12 of 20 corners at shared places had other keys. One call for each cut, and x before z, also give other keys. The outputs should be
  used instead of saved keys, and the guide should say so.
- **"The shape doesn't change"** is exact only for exactly flat faces. Others can move within the tolerance.
- **Two solids 1e-15 apart:** 4 of 148 were refused with `Invalid` and no explanation. From 4e-15 on, none [run].

## The owner's question

- **It is the right question, but "yes" isn't clearly the better answer.** Direction and number are the best form for twists and bends. Rounding off a bar's end needs narrow bands near the end and wide ones further in, which is one
  call for each cut.
- **Suggested form:** either `count` with `from` and `to`, or `at: [1, 2.5, 3]`, never both. It also makes a single cut easy to read. The patch already works from such a list inside.
- **A question is missing:** the keys of cut faces disappear, and other numbers of bands give other keys. Do they accept that a script which changes `count` loses saved references to bands?

## Claims

| Claim | Verdict | Evidence |
|---|---|---|
| The cuts give a valid mesh with the same shape, and none is left out | held | about 14,000 different shapes with holes, notches and corners in a line, solids and sheets, along an axis, diagonally and in random directions, and with only some faces chosen. Also slots, slivers, teeth narrower than the snapping distance, edges nearly parallel to a cut [run] |
| No sensible shape is refused | broke | findings 1, 2 and 5 |
| It ends for every input | held, but can crash | finding 5 |
| All faces round an edge get the corner | held | also with 3 and 4 faces at an edge, after finding 2 |
| New corners stay well inside the tolerance | held | 60 calls in random directions on one plate, up to 10,000 units away: none refused, less than 0.0005 of the tolerance used [run] |
| Thin gaps survive | held | turned boxes down to 4e-15 apart, and 1e-7 apart in 32-bit numbers [run] |
| 32-bit corners: 4 sides work | held | none of 108 refused, 4 to 64 bands [run] |
| 32-bit corners: a disc is refused only with narrow bands | broke | 48 corners, 5 units from the origin: 12 of 14 refused already at 4 bands. At the origin none, up to 64 bands [run] |
| The cells chosen again miss nothing | held | finding 6 |
| 20,000 faces take about 12 s | held for squares only | 7,440 faces took 4.3 s instead of 27.9 s [run]. Finding 6 for narrow bands |
| A bend round an axis needs no triangles | broke | finding 3 |
| 4 bands give 1 %, 16 give 0.1 % | broke | finding 4 |
| Bands, then triangles, then a twist works | held | 8 profiles, also top and bottom only [run] |
| UVs, materials, edge values, seams | held | the author's program with the real tolerance: 218 corners, none wrong, 65 edges keep their value [run] |
| Same keys for a reversed list of faces | held | [run] |
| Keys can't collide | broke (not claimed, but assumed) | finding 1 |
| Points and wires: beside a cut stay, on a cut refused by name | held | [run] |
| The far failure is caused by the many faces | held | finding 8 |
| The booleans can't do this | not checked | |
| `float` and quantized meshes | read only | `split_edge` wants a point exactly on the edge there, so most slanted cuts are refused. The command should say so at once |

**Not checked:** the command through coredcc and forgedcc, saved files, pictures, references from objects, curved edges, the dome and the ball, and the table of times for 20,400 faces.
