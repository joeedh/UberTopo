# Outcome: the list of repeated bodies

Stage 3 of [the plan](../2026-12-26-bodies-as-copies.md), built on 2026-12-27 after [its test](list-test.md). **Off unless the host asks**, so forgedcc shows the same as before until stage 4.

- With the setting off, no kept text, document or hash changed, and nothing got measurably slower.
- With it on, every click hits the same point as without, to the last bit, and gives the same reference.
- An update of the line with 1,050 poles is a little faster. One of 2,000 detailed bodies takes 11 ms instead of 180.

## What was built

- **The rule** (`shape/body_mesh.h`, `body_kinds`), and a mesh that knows which placements are copies (`placed_mesh`, `body_copies`). No coredcc.
- **`Generators::set_list_bodies()`**, compared before each update, stored with what the block shows, and part of its hash.
- **`GeneratedCopies`** (`dcc/proc/generated_copies.h`): the wires, then the bodies, for `RenderInstances`.
- **`generated_copy`, `generated_copy_face`, `generated_hit_face`, `generated_picked_face`**; `generated_hit_ref` knows copies.
- **`GeneratedRun::body_copies` and `kinds_with_rooms`.**
- Guides: [for hosts](../../design/procedural-generated-block.md#bodies-as-copies), [for authors](../../design/procedural-barriers.md#what-can-go-wrong).

## What differs from the plan

- **Bodies more than 2 km from their own origin stay in the mesh.** Their coordinates don't fit into floats exactly.
- **A kind that would go over the limit for copies is skipped,** and smaller ones after it can still be listed.
- **Switching the setting gives each block a new version,** also if nothing is listed.
- **`localBounds` can be a little larger with copies,** because coredcc turns the box of a prototype.
- **My first version had an index of its own for copies, and that was wrong.** A body in the mesh always won over a copy at the same place: 106 of 1,200 clicks on posts with their tops in one plane named another post. Now all bodies are in
  one index with the same origin, as the plan says.
- That origin needs the box of all bodies to the last bit. The first click looks at the copies that reach the farthest for it.

## Times

Release build with clang-cl, on a busy machine, off and on in turn, four times each. Lowest and highest of the four medians of nine edits, in ms. Both sides of the line get slower during a run, as the evaluator's cache fills.
The building's numbers are from the run before the last one: something else kept the machine busy in the last, and both sides took 7 to 16 ms.

| | Off | On |
|---|---|---|
| Line of 1,050 poles, 3,147 copies: update | 450 to 585 | 397 to 518 |
| of that, mesh and lists | 106 to 133 | 54 to 66 |
| first click | 13 to 14 | 11 to 25 |
| block | 112 MB | 72 MB |
| 2,000 bodies of 1,020 triangles: update | 174 to 201 | 10.3 to 12.5 |
| of that, mesh and lists | 155 to 178 | 6.1 to 8.2 |
| first click | 2.6 to 4.0 | 4.6 to 9.0 |
| block | 110.6 MB | 0.8 MB |
| Building, nothing listed: update | 6.4 to 7.3 | 6.8 to 7.2 |
| of that, mesh and lists | 0.55 to 0.79 | 0.56 to 0.67 |

**Off, before and after this stage:** the line of `test_dcc_proc_generated_wires --times`, 34 runs each in turn. Update 267.1 and 268.4 ms, mesh and lists 106.7 and 106.9 (medians).

## Tests

New, 6 s together: `test_shape_body_kinds`, `test_dcc_proc_generated_copies`, `test_dcc_proc_generated_copy_picks` (5,400 clicks in scenes, 2,400 after random edits). With `--long` (43 s, label `long`): 120,000 clicks after 400 edits, of which 24,858 were
where faces meet. All were the same.

Each fault was put in once, on purpose. All were caught:

| Fault | Test |
|---|---|
| The table from place to placement is kept with an unchanged list | copies, copy_picks |
| The setting isn't compared before a run; or not before the texts; or isn't hashed | copies |
| Materials of placements are missing in `materials` | copies |
| Face ids come from the kind's first body | body_kinds, copy_picks |
| Solid bodies and bodies with a room are one kind | body_kinds |
| One path for all copies | copies, copy_picks |
| 7 or 9 times instead of 8; 99 or 101 triangles instead of 100 | body_kinds |
| Bodies that differ only in a material's name are one kind | body_kinds |
| The index has the origin of the mesh without copies | copy_picks |
| The box of all bodies is only about right | body_kinds |

Also run, all passing: `test_dcc_proc_generated` and its `_faces`, `_picking`, `_spaces`, `_wires`, `_kept`, `_documents` and `_random`; `test_proc_kept_texts`; `test_shape_placed_mesh`, `_curved_mesh`, `_wire_list` and
`_wire_kept`; `check_coredcc_includes` and `check_shared_symbols`.

## For forgedcc, stage 4

1. **Switch it on:** `set_list_bodies(true)` on every `Generators`, before the first `update`.
2. **Tell wires from bodies** with `generated_copy(block, place).kind`, wherever "a copy of a generated block is a wire" is assumed.
3. **Face numbers in a picture:** for a body, `generated_copy_face(block, version, place, row)`, with the row from the prototype's attribute `Face`. One call for each place with row 0 gives a number to add. Wires stay as they are.
   **Make this table again for each new `version`, not `instancesVersion`.**
4. **Clicks:** `generated_hit_ref` as before. `generated_hit_face` instead of `picture_face`, `generated_picked_face` instead of `picked_face`.
5. **Rectangles:** the domain `Instance` gives bodies too.
6. **Cuts:** `generated_spaces` is by the numbers of point 3, also for copies.
7. **Materials:** a body's names are in its prototype, and its own material is -1.
8. **Tell people** of `kinds_with_rooms`.
9. **Patterns of attached copies** (generated texture coordinates) are forgedcc's part. Nothing here tests them.

## Not checked

- **Pictures, cuts and whole edits in forgedcc,** and so the plan's limit for WARP.
- **MSVC, the sanitizers and a Debug build.** Only CI has the first two.
- **Curved bodies as copies in a document.** `test_shape_body_kinds` compares them without coredcc.
- **Many kinds from many objects in one scene.**
