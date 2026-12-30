# Drawing the bottom of a solid block

A solid block that a graph makes can't be seen from below. This plan makes its bottom visible without changing any op.

## The fault
- `proc.extrude` makes every floor with its front up, also the lowest one (`add_flat` in `shape/faces/extrude.cc`).
- With `proc.body.finish` and `inside` = `solid`, the front of the lowest floor then points into the solid, and its back to the outside.
- A renderer that draws only front faces shows nothing there: somebody who looks from below looks through the block. It shows on parts that hang or are bent
  over, such as a lamp's head or the end of a coil.
- The ops can't change, because texts are kept (PD-017, PD-028). So the faces keep their fronts, ids, keys, order, regions and hashes.

## The change
- **When the triangles for drawing are made,** a face is *turned* if its front lies in a region stated solid, and its back in the outside or in a region stated
  empty. Its triangles go round the other way, and its drawn normals are the opposite.
- **One place:** `shape/draw`. `TurnedFaces` (`drawn_faces.h`) says which faces are turned, and `write_part()` turns them. Both the mesh of a block and the meshes
  of bodies that are drawn as copies are written there.
- **`BodyMesh::key`** gets which faces are turned, since two bodies with equal faces can differ in it. `kBodyMeshVersion` and `kPlacedMeshVersion` go up.
- **`generated_spaces()`** swaps the two sides of a turned face. A cut view reads them with the triangles, as behind and in front of the drawn face.
- **A pick's normal** is that of the drawn face, so it now looks down at the bottom of a solid block. Picking has triangles of its own (`body_search.h`), so `GeneratedPicking` turns the same faces. Which face a
  click hits doesn't change, as a click hits both sides.
- **Not changed:**
  - `FaceFacts::normal` and the member `normal` of `faces[...]`: the face's own front, as the graph states it. So it is the opposite of a pick's normal at a bottom
  - numbers, keys, areas, and boxes

## What happens in each case

| Case | In front | Behind | Drawn |
|---|---|---|---|
| Bottom of a solid block | solid | outside | turned: seen from below |
| Its walls and its roof | outside | solid | as before |
| Floor between two solid storeys | solid | solid | as before; nobody sees it |
| Lowest floor of a building with rooms (`inside` = `empty`) | room | outside | as before: seen from inside, and not from below |
| Face between a solid and a room, front in the solid | solid | room | turned: seen from the room |
| Face between a solid and a room, front in the room | room | solid | as before |
| Sheet in the open, or inside one solid | the same on both sides | | as before |
| A space of which nothing is stated, in front | unknown | any | as before: nobody knows which side is the inside |
| The same, behind a solid's face | solid | unknown | as before, so it can't be seen from there. `body.realize` can make such a face, if it joins a solid with a body that states nothing |

- **Buildings with rooms** need the lowest floor from both sides. That is drawing with two sides, which a mesh can't ask a renderer for. Not done here.
- **Mirrored placements** turn all triangles round once more, so a turned face still faces away from the solid.
- **Curved faces:** the normal of each vertex is turned.
- **UVs:** a generated block has none, so there is nothing to mirror, and no tangents of a normal map to turn.
- **Complexes modelled by hand** (`ubertopo.Complex`) stay as they are, with and without stated regions:
  - whoever made the face chose its front, and can make it the other way round
  - their regions can be out of date while they are edited. A face would then turn over and back during an edit
  - they have UVs and layouts, and a renderer marks faces that are the wrong way round, which helps to find mistakes in a script
- **Generated bodies always have their regions.** If one came without (`regions_dirty`), nothing is turned, and `generated_spaces()` says `Lost` as before.

## The attempt to prove it wrong
A second reader got the plan and the code, but not the reasons.

- **Held:**
  - `write_part()` writes all triangles of bodies. Wires have their own tubes
  - the cut view is the only reader of `generated_spaces()`, and takes behind and in front from the drawn triangles, so the swap is needed, also in a mirrored copy
  - without the change of the key, a solid body and an equal one that states nothing would share a mesh
  - no other op makes a face with a solid in front and air behind: not the sweep, the ground, roofs, or parapets
- **Broke:**
  - "picking doesn't change": the normal of a pick would have looked into the solid, and the hit would have counted as seen from behind. It is turned now
  - a solid in front and an unknown space behind was missing in the table
- **Good to know:** a script that copies the faces of a generated block into a complex gets the faces' own fronts, and so the invisible bottom again.

## Outcome
Built as above.

- **Pictures** of forgedcc with and without the change, compared by their hashes (hardware adapter, WARP not tried):
  - the same: a block from above and in three cuts, copies in two cuts, and a tower with rooms from outside, from below, from inside, and in a cut. The areas of the cuts are the same too
  - different: a block, a lamp, a coil, an arch and copies from below. No pixel shows the back of a face any more
- **What else changes with the bottoms in forgedcc:** rays of bounced light hit them, smooth shading can average the normals at their edges if the angle is
  within its limit, and they don't count as faces seen from behind.
- **Cost:** none that could be measured. Medians of 41 runs, three times each, with the change and without it:

| | With | Without |
|---|---|---|
| 2,000 placements of one solid, 232,000 triangles | 23.5 to 23.7 ms | 23.5 to 23.7 ms |
| The same as copies | 2.7 ms | 1.9 to 2.6 ms |
| 2,000 different solids | 95 to 107 ms | 100 to 105 ms |
| One solid with 20,002 faces | 96 to 116 ms | 108 to 116 ms |

- **Tests:** `test_shape_turned_faces` is new: a block in 12 places, every pair of spaces with the front on either side, copies and mirrored copies, ground as the
  bottom of a solid, and the bent lamps and the tower of `curved_street`. Whether a triangle faces away from its solid is checked with rays that ignore fronts.
  Kept texts and their hashes didn't change.
- **Deliberate mistakes,** each found:

| Mistake | Found by |
|---|---|
| No face is turned | `turned_faces`, `placed_mesh_check` |
| `generated_spaces()` doesn't swap | `generated_spaces` |
| The normals of curved faces aren't turned | `turned_faces` |
| A mirrored placement doesn't turn a turned face once more | `turned_faces` |
| The key of a mesh doesn't say which faces are turned | `turned_faces` |
| A pick has the face's own normal | `generated_picking` |
| `face_facts()` gives the drawn normal of a curved face | `turned_faces` |
| Faces of rooms are turned too | `turned_faces`, `generated_faces` |
| Faces with an unknown space behind them are turned | `turned_faces` |
| Faces between two solids are turned | `turned_faces` |
- **Not run:** all of the other tests, the `long` ones, sanitizers, and other compilers. CI does that.

## For forgedcc
With the pin that has this:
- a script test that looks at a solid block from below, with `backFacePixels` 0
- the guide `docs/scripting/procedural-graphs.md` no longer has to say that such a bottom isn't drawn
- the comment about the lowest floor in `tests/render/generated/test_cut.cc` is out of date. The test itself doesn't depend on fronts, and passes
