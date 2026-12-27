# Bending a mesh that already exists

- **Status:** draft 1, not pressure-tested. Nothing is built.
- **Date:** 2026-12-27, written against `26fd24b`.
- **Asked by:** the owner, through forgedcc. Agents should be able to bend, twist or smooth a mesh they have already made.
- **Marks:** [run] was tried in a throwaway program, [read] was seen in the code, [inferred] wasn't checked.

## Summary

- **The problem.** UberTopo refuses a face that isn't exactly flat, unless the mesh was made with the option `projectable`. That option can't be
  changed later. One model got around this by writing the option directly from a C++ plugin. Tried here, such a write makes the mesh's earlier
  edits impossible to undo [run].
- **What a bent face is.** It isn't a curved surface. UberTopo folds the face into flat triangles and picks the folds itself.
- **The recommendation.** Add one command that switches the option on or off for a mesh that exists, as a normal edit that can be undone. A trial version
  of the edit took about 20 lines and worked with undo, redo, saving and drags [run].
- **Two faults come first.** Meshes made as `projectable` have them today, and the switch would spread them:
  - Cutting a hole in a bent face accepts a hole that is nowhere near the face, and pulls the face out to it. No error is given [run].
  - A bent face is handed to the renderer as if it were flat, so a picture doesn't show the bend [run].
- **Splitting into triangles** is sometimes better than bending. The guides should say when.

## For the owner

1. **Should a mesh that exists be allowed to have bent faces?**
   - Recommended: yes, by a command of its own, `ubertopo.complex.setProjectable`. The caller has to ask for it, once for each mesh.
   - New meshes stay strict, as you decided in DEC-014. The refusal is what tells an agent that it moved a corner by mistake.
2. **Should the two faults be fixed before the switch is added?**
   - Recommended: yes. Both give a wrong result without a word. They are worth fixing even if you say no to question 1.
3. **Should a bent face be drawn with a sharp fold or smoothly shaded?**
   - Recommended: smoothly within the face, as curved faces already are. It is a small change, and it suits twisted and smoothed shapes. The fold itself
     won't show as a line. A sharp fold would show exactly what the geometry is, but needs more vertices for each bent face.
4. **Should scripts also get a command that splits faces into triangles?**
   - Recommended: not in this plan. C++ plugins can split faces already. Decide after a trial shows whether agents need it in scripts.

## The options compared

| Option | What it costs | Verdict |
|---|---|---|
| **A. An editor operation, with a command on top** | One operation, one command, one readable property and a script helper. The caller makes two calls, which `undoGroup` can join into one undo step. | **Recommended** |
| **B. An option on each command that moves vertices** | One call for the caller. But the switch is for the whole mesh and stays on, which an option on one move hides. It would be repeated on `setPositions`, `extrude` and `addFace`. Plugins still need A. | No |
| **C. Allowed for every mesh** | Least work for callers. But mistakes and rounding would bend faces unnoticed in every mesh. It reverses DEC-014, and tests that expect the refusal would change. | No |
| **D. Split into triangles instead** | No rule changes, because a triangle is always flat. But the faces get new ids, there are more of them, and scripts have no command for it. | Good advice for some shapes, not a replacement |

- Bending a mesh around an axis is the case where D fits worst. Its faces should stay flat, and only rounding bends them, by about 1e-16. Splitting them all
  would spoil the mesh for nothing.

## When splitting is better than bending

- **The fold can go either way.** Raising one corner of a box's top by the same amount adds a volume of 2.67 or 5.33, depending on which corner it is [run].
  Moving that corner outwards or inwards by 0.01 also switches the fold: 2.68 against 5.32 [run].
- **Twisting makes a shape too fat,** because the folds of all sides go the same way. A box of volume 64, twisted by 45°, should keep its volume [run]:

  | Bands along the height | Bent faces | Triangles with alternating folds |
  |---|---|---|
  | 1 | 72.8 | 57.8 |
  | 4 | 67.8 | 63.6 |
  | 16 | 65.0 | 63.97 |

- **Advice for the guides:**
  - Cut the shape into bands before bending or twisting it. A box without bands has nothing to bend.
  - Bent faces are fine for small bends, and where faces should keep their ids.
  - Split into triangles when the direction of the fold matters, or for a strong twist.

## How far a face can bend

- **There is no limit on the amount.** The rule is that the face's outline, seen along x, y or z, must not cross itself [read, `face_geom.h:132-166`].
  - One corner of a box's top was accepted at a height of 1e12 [run].
  - A box twisted in one piece was accepted up to 89° and refused from 90° [run]. With bands, that counts for each band.
- **The messages don't help today** [run]. They are `NonPlanarFace at face <key>` and `NotProjectable at face <key>`, with no advice. Only `addFace` explains itself [read, `add_face.cc:248-256`].
- **Proposed texts:**
  - `NonPlanarFace`: "the edit would bend this face. Allow bent faces with ubertopo.complex.setProjectable, or split the face into triangles first".
  - `NotProjectable`: "the face is bent so far that its outline crosses itself from every side. Move it less, or split it into triangles first".

## Undo, copies and files

A trial version of the operation was compiled into the editor. The option is a complex-wide value, and the editor's journal can already hold those.

| Situation | Result |
|---|---|
| Undo and redo; `double`, `float` and quantized meshes | exact: the content hash comes back [run] |
| Switch and bend in one transaction | one undo step [run] |
| Rolling back an inner or outer transaction | the switch goes back with it [run] |
| Interactive drag: three ticks, then cancel, or commit and undo | exact [run] |
| coredcc's history, with two commands | exact [run] |
| Copying a mesh, duplicating its block, `compact` and its undo | the option is kept [run] |
| Saving and reading | the option and the hash are kept [run] |
| Content hash and version | both change when the option does [run] |
| Writing the option past the editor, as the plugin did | the next undo fails with `JournalStale` [run], and the journal is cleared [read, `editor_impl_txn.h`, `undo_internal`] |

- **Two traps for whoever builds it:**
  - The operation must call `after_write()`. Without it the editor takes its own write for someone else's, and the edit can't be undone. The first trial had this fault [run].
  - Use `capture()` and not `touch()`. `touch()` marks every face as changed: 233 ms against 0.04 ms at 20,000 faces [run]. Undo still marks every face [read, `editor_impl_txn.h`, `restore`].

## Switching it off again

- **Refused while any face is bent,** naming one such face. The operation has to look for itself, which takes 0.08 ms at 20,000 faces [run].
- **It can't be left to validation.** Commands check only what they touched, and that check doesn't notice bent faces in a mesh that forbids them. Only the full check reports `ProjectionNotAllowed` [run].
- **It will rarely be possible in practice.** After turning a 24-sided prism by 25° and back, all 26 faces were still bent by rounding [run]. Undo is the usual way back.

## What each part does with a bent face

"Right" means that it uses the folded triangles, which are the face's real shape.

| Part | What a user sees |
|---|---|
| **Cut hole** | **Wrong without a message.** A hole 30 above a face of size 4 was accepted, even when the face was bent by only 1e-9 [run]. On a flat face the same mistake is refused, with the option on or off [run]. |
| **Renderer, shading** | **Wrong without a message.** Both halves of a fold get one shared normal [run, `complex_render.h:66-83`]. The outline and the position are right. That a picture hides the bend is [inferred]. |
| **Moving one vertex** (`co`, `ubertopo.complex.drag`) | **Refused although the option is on** [run]. `setPositions` accepts the same move. `set_position` never asks for the option [read, `editor_impl_vertex_edge.h`]. |
| **Extrude** | Right [run]. With the option on, rounding can bend the sides of a slanted extrusion, and no message says so [run]. |
| **Add face** | Right [run]. |
| **Split face** (plugins) | Allowed. The cut becomes the fold, so cutting along the other diagonal changes the shape: 66.7 to 69.3 [run]. |
| **Join faces** (plugins) | Refused as `not coplanar` for the two halves of a fold, so a split can't be joined again [run]. |
| **Validation, regions** | Right [run]. |
| **Tessellation, volume** | Right [run]. |
| **Clearance, overlap, thickness, picking, occupancy** | Right: they work on the triangles [read, `topo/query/shape.h`, `face_query.h`]. Thickness and the spatial tree have tests with bent faces [read]. |
| **Booleans** | Right: they take the triangles [read, `csg/input.cc:187-224`]. No command for a mesh reaches them; procedural graphs do. |
| **UVs** | Existing UVs stay. `unwrap` lays bent faces out with a slower method that can stretch them [read, `uv/param/chain.cc`]. It may join sides that it keeps apart when they are exactly flat [inferred]. |
| **forgedcc's cut view** | Right: it cuts triangles, and its random tests include a block under bent faces [read, `test_cut_random.cc`]. |
| **forgedcc's bounced light** | Uses the triangles, so it should be right [inferred]. |

- **What else changes when the option is on:** a flat face stays flat until an edit bends it. From then on rounding is accepted as well, so a sloppy edit is no longer caught.

## How callers reach it

- **Command:** `ubertopo.complex.setProjectable`, with `block`, `projectable` and `expectVersion`, giving `version`. The name follows the option of `make`, `box` and `prism`.
- **Readable property:** `projectable` on a complex. Scripts can't see the state today [read, `complex_members.h:185-205`].
- **Scripts:** `setProjectable(ctx, name, on)` in forgedcc's `geometry.ts`. Inside `undoGroup` the switch and the move are one undo step [inferred].
- **C++ plugins:** `ed.set_projectable(true)` in the same transaction as the move.
- **MCP tools:** `guide` shows sections of the guides, and `script_api` searches an index made from the script libraries, so both follow from the changes below [read].
- **Guides that change:**
  - forgedcc `docs/plugins.md`, "Flat faces": it says that nothing can change the option.
  - forgedcc `docs/scripting-geometry.md`: `projectable`, `setPositions` and `cutHole`, with the advice above on bands and triangles.
  - Here: design 07 "Projectable faces", DEC-014, and the comment at `types.h:42`. The last two say that only the builder marks a face as bent. The editor does it too.

## Stages

1. **The two faults** (UberTopo, useful without the rest)
   - `cut_hole` on a bent face refuses a corner that isn't on the folded surface, and an edge of the hole that leaves it where it crosses a fold. It names the
     face and says how far off the hole is. It needs a tolerance, because rounded corners are never exactly on a slanted face: start with a millionth of the
     face's size. The pressure test should attack that number.
   - `write_normals` gives bent faces a normal for each corner, with `corner_normals`, as for curved faces.
   - Tests: `test_ops_hole.cc` (on the surface, off it by little and by much, across a fold, a face bent by rounding), `test_dcc_render.cc` (it expects one normal today).
2. **The switch** (UberTopo)
   - `Editor::set_projectable` with its journal operation, the command, the property and the message texts.
   - `set_position` follows `set_positions` when the option is on. In the trial, forwarding the call made a `co` drag work, and three existing editor tests passed [run].
   - Tests: each row of the undo table; switching off with and without bent faces; a `co` drag; the messages. They go beside `test_edit_set_positions.cc` and `test_dcc_positions.cc`.
3. **forgedcc** (for its session)
   - Take the new pin, add the script helper, change the guides, and draw one picture of a twisted box.
   - Repeat the trial with a model: "bend this shape" and "twist this shape" on a mesh made without the option.

## Left out on purpose

- Commands that bend, twist or smooth. Scripts and plugins move the vertices themselves.
- Choosing the fold of a bent face. Whoever needs that splits the face.
- A tolerance for "flat enough". Faces bent by rounding count as bent.
- Turning faces flat again after a bend.
- A script command that splits faces (question 4).
- The same check for `Editor::add_hole`, which plugins can call directly. It has the same gap as `cut_hole` [inferred].

## What was run

- A RelWithDebInfo build with clang-cl on Windows. The trial operation, the forwarding in `set_position` and two test programs were temporary, and none of it is in the commit.
- One program used the editor alone: a box, a prism and bands of a twisted box. The other used coredcc's history, drags and `RenderGeometry`.
- Existing tests, with the trial code in place: `test_edit_set_positions`, `test_edit_primitives`, `test_edit_primitives_b`. All passed.
- **Not tried:** anything in forgedcc, pictures, `unwrap`, booleans, the clearance, overlap and thickness commands, `undoGroup`, a Debug build, and other compilers.
