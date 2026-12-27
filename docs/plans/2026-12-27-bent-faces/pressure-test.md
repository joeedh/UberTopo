# Pressure test of draft 1: bent faces in a mesh that already exists

- **The plan:** [2026-12-27-bent-faces.md](../2026-12-27-bent-faces.md), draft 1, against 26fd24b.
- **How:** a reader who had the plan and the code, but not the author's reasoning, tried to prove it wrong. The switch and the forwarding of `set_position`
  were built again as a trial, with two throwaway programs on the editor and the queries (clang-cl, RelWithDebInfo). None of that code is in the commit.
- **Marks:** [run] was measured here, [read] was seen in the code, [inferred] wasn't checked.

## Result

- **The switch itself holds.** Its undo is exact in `double`, `float` and quantized meshes, and the queries, booleans and `unwrap` use a bent face's real shape.
- **Both proposed fixes of stage 1 are wrong as written.** A tolerance doesn't stop a hole from changing the rest of a bent face, and a normal for each corner
  makes a twisted shape look worse.
- **The plan understates what a fold does.** Moving or extruding a bent shape can change it, and thin twisted parts become much too thick. Nothing reports either.

## Findings, in order of importance

### 1. A hole changes the rest of a bent face, even if its corners are exactly on the face

- **Why:** the folds are a triangulation of all the face's corners. A hole adds corners, so the whole face is folded again.
- **Scenario** [run]: a box of size 4, one top corner raised by 2, and a 1 × 1 hole whose corners lie exactly on the folded surface.
  - The hole is accepted and the mesh is valid. The surface outside the hole moved by up to 0.31, over about half of its area. All eight cases tried did this.
  - A wall of 4 × 3 with one corner out by 0.5: the wall moved by up to 0.018, over 13 % of its area. With the corner out by 0.02, it moved by up to 0.0007.
- **The proposed check accepts all of these,** because every corner of the hole is on the surface before the cut.
- **What the plan should change:**
  - Refuse a hole in a face that is really bent, and say "split the face along its fold first". Accept it if all corners of the face and of the hole are within
    the tolerance of one plane. This also makes the check across a fold unnecessary.
  - Or compare the surface before and after the cut, and refuse if it moved by more than the tolerance.

### 2. Moving or extruding a bent shape can change its shape

- **Why:** a rectangle's four corners lie on one circle, so both diagonals are equally good. If the rectangle isn't square to the axes, rounding decides, and a
  move rounds differently.
- **Scenario** [run]: a box with a square base of side 4, turned about z when it was made, with one top corner raised by 2. 300 random offsets each:

  | Base turned by | `setPositions`, all corners by one offset: volume changed | `extrude` of the bent top: wrong volume |
  |---|---|---|
  | 0° | 0 of 300 | 0 of 300 |
  | 45° | 93 of 300 | 82 of 300 |
  | 30° | 150 of 300 | 147 of 300 |

  - The error is 5.33 each time, where the raised box has about 69. Turning the shape about z by moving its corners changed the volume in about half of the cases for every base.
- **The plan says "Extrude: right [run]".** That holds only for faces square to the axes. Its section on the fold speaks of moving one corner, not of moving the whole shape.
- **What the plan should change:**
  - Correct the row, and add a row for moving a whole bent shape. The guides should say: move and turn the object, not its corners, and split a face whose fold matters.
  - `extrude` can compare the cap's triangles before and after, and refuse or report a changed fold. The same goes for a move by one offset.

### 3. A normal for each corner makes twisted shapes look worse

- **Why:** normals aren't shared between faces. At an edge between two bands, one face has its fold at the corner and the other doesn't.
- **Scenario** [run]: the plan's box, twisted by 45°. The table has the mean angle between two bands' normals at a corner that they share.

  | Bands | One normal for each face (today) | One for each corner (the plan) | One for each triangle |
  |---|---|---|---|
  | 4 | 11.2° | 20.1° | 30.9° |
  | 16 | 2.8° | 21.0° | 29.1° |
  | 64 | 0.7° | 21.3° | 28.7° |

  - More bands don't help. The normals are nearer to the true ones on average (11° off instead of 21.5°), but the picture gets a sawtooth along the edge.
  - On smooth ground made of bent squares the gain is small: the jump falls from 8.0° to 6.7° on average.
- **Question 3 is therefore not stated fairly.** "It suits twisted and smoothed shapes" is false: neither choice gives a smooth picture.
- **What the plan should change:** offer the owner three choices, with a picture of each: a normal for each triangle (shows the real shape), one for each corner within
  the face, or normals averaged across neighbouring faces below an angle. Only the last looks smooth, and it is a larger change. Take this out of stage 1 until they have chosen.
- **What held:** flat faces and a box's edges stay sharp, no memory is added, and the time is 0.24 µs for each bent square. Faces bent only by rounding keep their normal:
  about 17,000 faces, turned and moved up to 1,000,000 away, were off by 0.0000° [run].

### 4. Thin bent parts become much too thick, and "too fat" hides it

- **Why:** both sides of a plate fold outwards. The extra volume depends on the bend and not on the thickness, so its share grows as the plate gets thinner.
- **Scenario** [run]: a plate of 10 × 4, twisted by 45° along its length. A twist keeps the volume. The table has the volume divided by the right one.

  | Thickness | 1 band | 4 bands | 16 bands | 64 bands |
  |---|---|---|---|---|
  | 1 | 1.40 | 1.13 | 1.03 | 1.01 |
  | 0.2 | 3.27 | 1.65 | 1.16 | 1.04 |
  | 0.05 | 10.3 | 3.60 | 1.65 | 1.16 |

  - Every one is valid. The thickness query reports up to 0.092 for a plate of 0.05 with 16 bands, twisted by only 20°.
  - A curved plate (8 × 8 squares, thickness 0.02 along the normal) has a volume of 3.68. About 1.4 is right, judged by how the volume grows with the thickness.
  - No case was found where the two sides cross.
- **What the plan should change:** show this table beside the one for the box. The advice "bent faces are fine for small bends" needs the thickness: they are fine if the
  fold's height is small against the thickness. Sheets, blades and walls should be split into triangles, with the same diagonal on both sides.

### 5. The proposed message for `NonPlanarFace` is wrong in some places

- The code is also returned where the switch doesn't help or is what was refused:
  - switching the option **off** while a face is bent, if that uses this code. It would say "Allow bent faces with setProjectable";
  - setting an edge's curve or splitting a curved edge, which never ask for the option [read, `editor_impl_curves.h:132-138`];
  - a complex that already has the option, wherever an edit doesn't ask for it, as `set_position` today;
  - procedural graphs, which have no such command (`body.realize`, [read, `test_dcc_proc_placement.cc:350`]).
- A hole that is off a flat face gives `Invalid`, not `NonPlanarFace` [run], so the new texts don't reach it.
- **What the plan should change:** add the advice in the commands that move vertices or extrude, and only if the complex doesn't have the option. Give switching off a text of its own. Keep the
  words "NonPlanarFace at face <key>", which forgedcc's `tests/node/geometry.test.ts:202` looks for.

### 6. Holes in slanted flat faces stay impossible

- **Scenario** [run]: the top of a box slants from 4 to 5.3 and is exactly flat. 200 holes with corners computed on the slope were all refused as `Invalid`, with the option on
  and off. After moving one corner by one rounding step, the face counts as bent and the same kind of hole is accepted.
- **What goes wrong:** the plan's tolerance is for bent faces only. An agent that switches the option on for this reason gets nothing.
- **What the plan should change:** with the option on, use the same tolerance for flat faces, which then become bent by rounding. Otherwise say in the guide that it doesn't work.

### 7. Smaller points

- **`co` is refused only for a flat face.** One that is already bent takes the move today, with the option on or off [run; read, `editor_impl_vertex_edge.h:135`]. The table's row says otherwise.
- **A vertex or wire on a flat face blocks its bend.** The move is refused as `Invalid`, unless the vertex is moved exactly onto the new surface in the same call [run]. The plan doesn't mention it.
- **Nothing tells a caller that faces were bent.** After the switch, a corner moved by mistake passes in the whole mesh. A count of bent faces, as a property or in the
  commands' outputs, would cost 0.08 ms by the plan's own measurement, and question 1 should mention this loss.
- **A failed move leaves the option on** if the caller made the switch as a separate step. The helper's documentation should recommend `undoGroup`.

## The claims

| Claim | Verdict | Evidence |
|---|---|---|
| A hole far off a bent face is accepted | held | [run] 30 above a face bent by 1e-9: accepted, valid |
| A tolerance of a millionth of the face's size suits the hole's corners | held for the corners, but it doesn't fix the fault (finding 1) | [run] Rounding was 1.5e-11 for a face of 0.01 at 100,000, and 1.2e-7 for a face of 1 at 1e9. At 1e12 a good hole is refused. For a face of 0.001 at 5,000,000 it was 9.3e-10 against 1e-9, so take the larger of the tolerance and a few rounding steps |
| A long thin face suits that tolerance | broke | A face of 100 × 0.0001 gets a tolerance as large as its width. Use its shorter side [inferred] |
| Bent faces need a normal for each corner | broke | Finding 3 |
| Undo and redo are exact in all three number types | held | [run] On, bend, flat, off, on, bend: undone and redone three times, the hash was the same at each step |
| Nested and failed transactions take the switch back | held | [run] Inner and outer rollback, a failed move after the switch, and rebuilt regions |
| Switching off is refused while a face is bent | held | [run] |
| `set_position` can forward to `set_positions` | held | [run] No slower: 1.08 ms against 1.10 ms a move at 20,400 faces. The same shape in 1,939 random moves of a bent corner. Its only callers are `co` and redo [read] |
| Extrude is right | broke | Finding 2 |
| Clearance, overlap, thickness are right | held | [run] 60 random bent boxes against the same solids in triangles: equal to 1e-14, and the thinnest place to 3e-4, which depends on the samples |
| Booleans are right | held | [run] 150 blocks with 900 bent faces, also turned: equal to the same blocks in triangles to 5e-16 of the volume, all valid |
| `unwrap` can stretch bent faces | not seen | [run] A twisted box: the area in the layout equals the real one, as for triangles, in 11 ms. It did join sides: 2 charts, where the flat box has 6 |
| Moving inside `undoGroup` is one step | held | [read] coredcc's `run.ts:200-217` rewinds the whole group if the body throws |
| Older builds can read the files | held | [read] The option's column is in the format already, and journal operations aren't in the files |
| Two hosts on one document | held | [read] The version changes, so `expectVersion` refuses the older view |
| Picking, bounced light, the cut view | not checked | They read the same triangles [read] |
| Drags through coredcc, compact, saving, `JournalStale`, the times of `capture` | not checked | The plan's own runs |
| A Debug build, other compilers, forgedcc's build and pictures | not checked | |

## The recommendation, the questions and the stages

- **Option A is still the best of the four.** Nothing found here speaks for B or C. D (triangles) deserves more weight: for thin parts, and where a shape is moved
  after it was bent, it is the only right answer. Plugins can split faces, but scripts can't.
- **Question 1** should say what is lost, and that a bent shape can change when it is moved.
- **Question 2** is right, but the fixes behind it have to change first.
- **Question 3** needs the three choices of finding 3.
- **Question 4** should be asked again with the table of finding 4. "Bend this shape" and "twist this shape" on a thin part need it.
- **Stages:**
  - They can be merged one at a time. The hole's check is useful alone. The normals should be a stage of their own.
  - Stage 2 without the hole's check would spread the fault, so the order matters.
  - forgedcc has to change `docs/plugins.md:226-229`, `docs/scripting-geometry.md` and the comments in `geometry.ts` (`setPositions`, `extrude`, `cutHole`). None of its tests
    cuts a hole in a bent face. Whether pictures in its tests change with the normals wasn't checked.
