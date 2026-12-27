# Pressure test of draft 2: bending a mesh that already exists

- **The plan:** [2026-12-27-bent-faces.md](../2026-12-27-bent-faces.md), draft 2, with its [measurements](measurements.md), against 26fd24b.
- **How:** a reader who had the plan, the code and the author's trial patch, but not the author's reasoning, tried to prove the plan wrong. The patch was extended:
  the tolerance also for `float` and quantized meshes with their own rounding steps, `co` under the same rule, and a second throwaway program on the editor
  (clang-cl, RelWithDebInfo). None of that code is in the commit.
- **Marks:** [run] was measured here, [read] was seen in the code, [inferred] wasn't checked.

## Result

- **The two main ideas hold in `double`:** split and then bend, and a small tolerance for faces that are flat except for rounding.
- **Broken:** the check for crossing faces can't be skipped in every split.
- **Broken:** the tolerance is wrong for quantized meshes and for `float` far from the origin. It has to be limited to `double`.
- **Overstated:** stage 1 doesn't deliver the purpose for a mesh without bands. A script has no way to add bands to a mesh that it has already made.
- **Not mentioned:** `unwrap` lays out a mesh differently once it has been turned by its corners.

## Findings, in order of importance

### 1. The check for crossing faces can't be skipped in every split

- **The plan's argument:** a split moves the surface by no more than the tolerance, so it can't make faces cross. But a move smaller than the tolerance is enough
  if another solid is closer than that.
- **Scenario** [run]: a leaning square of 4 × 4, two opposite corners raised by 5e-6 or less, and the tip of another solid at the middle, half as high.
  - The mesh is valid. The face is within the tolerance, so the split uses the rule's diagonal and not the fold that the face has. The surface then passes the tip.
  - Of 216 such meshes that were valid before, 27 were refused with `FaceIntersection`. Without the check, the split would have left an invalid mesh.
- **What the plan should change:**
  - Skip the check only for faces that are exactly flat, and for bent faces that are split along their own folds. In both cases the surface stays the same.
  - Keep it for faces that are flat except for rounding. After a turn by the corners, that is nearly every face. So "under 4 s for 20,000 faces" can only be promised
    for meshes that are still exactly flat.
  - The step after the split pays for the check anyway. Splitting 20,400 faces took 15.9 s and the twist after it 7.2 s. Splitting and twisting in one call, with one
    check, took 9.4 s [run]. The option `split` is therefore also the faster way, and the guide should say so.

### 2. Stage 1 doesn't deliver the purpose for a mesh without bands

- **The request** is to bend, twist or smooth a mesh that has already been made.
- **What the agent can do** [read]: forgedcc has `makeComplex`, `box`, `prism`, `setPositions`, `extrude`, `cutHole` and `addFace`. None of them splits an edge or
  cuts a face into bands, and `box` and `prism` have no option for bands.
- **Scenarios:**
  - Twist a finished `box` by 45°: allowed after a split, and it loses 10 % of its volume (the plan's own number). With a taper and 90°, one band gives 0.71 of the
    right volume, 4 bands 0.975 and 16 bands 0.998 [run].
  - A sheet-metal bend of a finished plate: there are no corners at the bend, so there is nothing to move.
  - Smoothing a coarse shape: there are no corners between the old ones, so it only shrinks.
- **The way round:** read the whole mesh, cut it in the script, and make a new one. That loses keys, materials and UVs unless the script copies them.
- **What the plan should change:** the plan lists a command for bands under "left out on purpose". It should be a question for the owner, for example: "Should there also be a command
  that cuts a finished mesh into bands? Without it, only meshes that were made with bands can be bent well." The words "it delivers the purpose alone" should go.

### 3. The tolerance must not apply to quantized meshes, and hardly to `float`

- **Why:** 16 rounding steps are nothing in `double`. In a quantized mesh a step is 1/8192, so 16 steps are 2 mm if a unit is a meter. In `float` they are 1 mm at 1,000 units from the origin.
- **A real twist of 1° over a plate of 4 × 4 squares was accepted** [run]:

  | Numbers | Squares | Where | Accepted |
  |---|---|---|---|
  | `double` | 0.01 to 10 | up to 100,000 away | never |
  | `float` | 0.01 | 10 away | 50 of 100 |
  | `float` | 0.1 | 1,000 away | 100 of 100 |
  | quantized | 0.01 to 1 | anywhere | 100 of 100 |

- **Smaller faces are worse:** for quantized squares of 0.01, the tolerance is larger than the square.
- **The author's trial hides this.** It uses the rounding step of `double` for every kind of number.
- **What the plan should change:** say "in every `double` mesh". Scripts' meshes are `double` [read], so nothing is lost. Quantized meshes have their own rounding and don't need this rule.

### 4. Turning a mesh with a point or wire on a face is still refused

- **Scenario** [run]: a box with a point, or a wire, on its top, turned by its corners in 100 random directions. All were refused, with and without the tolerance. With it,
  the error is `Invalid` (`ContainerGeometry`), which names no reason that an agent can act on.
- **Why:** the point has to lie exactly on the face. The new rule only covers a face's own corners and holes.
- **What the plan should change:** give the validation of such points the same tolerance, or list the case as a limit with a message. The table "refused with the tolerance: 0" needs that exception.

### 5. A mesh that was turned by its corners unwraps differently

- **Scenario** [run], automatic charts:

  | Shape | As made | Turned by its corners |
  |---|---|---|
  | Box 4 × 3 × 2 | 6 charts | 2 charts |
  | U-shape | 10 charts | 4 charts |
  | Cylinder with 24 sides | 4 | 4 |

- **It is the rounding and not the direction:** a box that was turned exactly keeps its 6 charts. A box that wasn't turned, with its corners off by 1e-12, gets 4.
- **Why** [read]: charts are never merged across a fold if both are exactly flat (`uv/chart/merge.cc`). A face with the new mark doesn't count as flat, so the rule no longer applies.
- **What a user would see:** the layout isn't distorted, but seams and textures are in other places after a turn.
- **What the plan should change:** the chart code should ask the new shared function whether a face is flat, and not look at the mark. Add a test that the number of charts stays the same.

### 6. The mark for bent faces turns other checks off

- **Why** [read]: until now a mark in an ordinary mesh was impossible. With the tolerance, most faces of a turned mesh have one. `join_faces` checks that two faces are in one plane only if the first has no mark,
  `unimprint` skips its check if both have one, and `set_position` (`co`) accepts any bend of a marked face.
- **What was tried** [run]: joining across all edges of 100 turned boxes and 100 turned cylinders (12,000 joins). None got through. The full validation at the end caught those that
  the join itself let pass, but with `Invalid` instead of `NotJoinable`. A plugin that turns the validation off would get a really bent face.
- **A smaller loss:** a marked face can't be joined with an exactly flat neighbour in the same plane (`Incompatible`) [read].
- **What the plan should change:** list `join_faces`, `unimprint`, `split_edge`, `weld` and points on faces among the places that need the shared function. Scripts have none of these, so
  this is about plugins.

### 7. The fixed direction gives shapes that aren't symmetrical

- **One corner of a flat roof** of 4 × 4 raised by 1 after a split [run]: raising two of the corners adds 2.67 to the volume, raising the other two adds 5.33. If the building is
  turned by 90°, the corners change places. The agent can't see beforehand which it will get.
- **A sagging roof** of 8 × 8 with a sag of 1 [run]: the left half isn't the mirror image of the right.

  | Squares | Largest difference between left and right |
  |---|---|
  | 2 × 2 | 0.50 |
  | 4 × 4 | 0.25 |
  | 8 × 8 | 0.07 |
  | 16 × 16 | 0.02 |

- **Wings hold:** a tapered, twisted wing and its mirror image had the same volume with 1 to 16 bands [run].
- **What the plan should change:** add this to the limits, and tell guides to use more squares. For the option `split`, consider choosing the diagonal with the corners' new places,
  because that call knows them.

### 8. The stages depend on each other more than the plan says

- **Stage 1 needs the function from stage 2.** "A face bent only by rounding follows the rule" can't be built without the tolerance, whatever the answer to question 2 is.
- **Stage 1's messages would give bad advice until stage 2.** A turn that only rounds is refused, and the message says to split first. That doubles the number of faces for nothing.
  The message for `cutHole` on a bent face describes a refusal that only comes with stage 2.
- **Between the stages** these stay refused: turning by corners, slanted extrusions, and holes in slanted faces and in tilted triangles.
- **What the plan should change:** build the function first, or merge both stages together. If they stay apart, add the advice only when the bend is larger than the tolerance.

### 9. Smaller points

- **Question 2 understates what is lost.** The limit grows with the face, and one corner of a rectangle can be off by four times the stated number: 0.28 mm on a slab of 100 × 100 m, and 2.8 mm on
  ground of 1,000 × 1,000 m [run]. The owner should see these numbers. A fixed upper limit, for example a tenth of a millimeter, would avoid the question.
- **Very narrow faces are still refused.** A strip 4 long that was turned by its corners passed down to a width of 3e-5. At 1e-5, 34 of 200 were refused, and at 1e-6, 180 of 200 [run]. The normal is
  computed from products that lose too many digits. It isn't worse than today.
- **`compareRenders` after a split** reports every pixel of a split face as changed, because it compares faces by key [read]. The guide should say: split first, then take the picture to compare with.
- **`faceAt` and object references** to a split face find nothing [read]. `sourceIds` is the only link, so forgedcc's helper should return it as a map from old to new.

## The owner's questions

- **They are the right three, and 1 and 3 are fair.** Question 2 needs the numbers above and "in `double` meshes".
- **Missing:** the question about bands (finding 2).
- **They would also want to know** that a bent roof can come out lopsided (finding 7), and that textures can move after a turn (finding 5) if it isn't fixed.
- **Is there a narrower way?** Allowing the tolerance only for moves isn't enough: the turned mesh would then refuse its next extrusion or hole. Limiting it to `double` is the narrowing that works.

## Claims

| Claim of the plan | Result | Evidence |
|---|---|---|
| Split, then bend: the shape is what the corners say | held | twist, tapered twist and sagging roof [run] |
| Dropping the switch loses nothing important | held | the tapered twist gave 0.975 split and 1.101 bent with 4 bands [run] |
| Turning is no longer refused, a real twist still is | held in `double` | squares of 0.01 to 10, up to 100,000 away [run] |
| The same in every mesh | **broke** | finding 3 |
| Errors don't add up | held | 2,000 turns in a row: none refused, volume off by 1.7e-14 [run] |
| Thin walls and gaps survive the tolerance | held | plates of 0.001, and gaps down to 1e-15 between two boxes, 200 turns each, all valid [run] |
| The two sides of a plate get matching diagonals | held in `double` | 1 of 20 near-tie cases failed: squares of 0.01 at 1,000 away, 19 of 944 [run]. Quantized squares of 0.01: up to 184 of 1,600 |
| The crossing check can be skipped inside a split | **broke** | finding 1 |
| All or nothing | held | one bad face among 50: same content hash, no undo step, inner values the same [run]. The trial's list of new keys wasn't emptied |
| Undo and redo are exact | held | a chain of move, two splits and a twist, three times back and forth [run] |
| Faces between solids still separate them | held | 2 × 2 rooms with shared walls, then twisted by 30°: 5 regions before and after, valid [run] |
| Values on the inside can be lost; no script command writes such values | held | lost after a split, back after undo [run]. Scripts can write only columns of vertices, edges and faces [read]. Plugins can write them |
| Stage 1 delivers the purpose alone | **broke** | findings 2 and 8. Split and twist do work without the tolerance [run] |
| Existing tests pass | partly | see below |
| Older builds open files with the new mark | not checked | |

## Existing tests with the tolerance switched on

- 21 test programs of topology, edits, operators, booleans and UVs were run. 15 passed.
- **Intended changes, also in `double`:** `test_ops_extrude` (a sloped top) and `test_edit_set_positions` (a turned box) expect a refusal.
- **Only because of quantized meshes:** `test_edit_primitives`, `test_topo_builder`, `test_topo_validate` and more cases of `test_edit_set_positions`. They pass when the tolerance is off for quantized numbers.
- **`test_edit_random`** has pinned hashes that change. The likely cause is `co` now accepting bends in meshes that allow them [inferred].

## Not checked

- Anything through coredcc or forgedcc: commands, dragging, pictures, saved files. What is said about them was read in the code.
- Faces nearly folded onto each other, a hole right next to an edge that is off the face by less than the tolerance, curved edges, and other compilers.
- How fast a split is with the check left out only where that is safe.
