# Generated output in a document (milestone K1): outcome

- **Status:** stages 1 and 2 of 5 are merged since 2026-12-25 (UberTopo#21). Stage 3 is forgedcc's, and is merged there. UberTopo's half of stage 4 is built and merged (UberTopo#24). Of stage 5 the wires are built, with [a plan and an outcome of their own](2026-12-26-wires-as-copies.md). They changed the numbers of a hit, which stage 3 and 4 describe below as they were.
- The plan is [2026-12-24-generated-output.md](2026-12-24-generated-output.md).

## Stage 1: the new coredcc, one table with all ops, the kit (2026-12-25)

### What is built

- **coredcc is `172d291`** (`UBERTOPO_COREDCC_TAG`). UberTopo's code needed no change for it.
- **`shape::add_all_ops(table, why)`** (`source/ubertopo/shape/all_ops.h`) puts all types and ops of buildings, barriers and power lines into a table. It includes nothing of coredcc.
  - The tests had this list in two places. Both call the function now.
- **The kit `ubertopo.procedural`** (`source/ubertopo/dcc/proc/kit.h`), version 1. It needs the kit `ubertopo`.
  - It registers the graph kind, a node type for each op, the node type of scripts, and the socket types that the ops use.
  - It also calls coredcc's function that registers the graph block and the commands on graphs. These stay coredcc's, and a host may have registered them before.
- **`dcc::kit_ops(rt)`** gives the table of the kit, and the kinds of snapshots, which are none so far. It gives null if the kit isn't loaded or failed to load.
  - They are kept in an extension of the `Runtime`, so each `Runtime` has its own, and they live as long as it does.
  - The alternative was one table for the whole process. Then two `Runtime`s would share something that neither of them owns.
- **A host that doesn't load the kit** has no graph kind and no node of it.

### What differs from the plan

- The kit doesn't register the block type yet, because stage 2 makes it.
- The plan didn't mention coredcc's graph commands. Without them nobody could edit a graph in a host that loads only UberTopo's kits.
- `ubertopo_dcc_proc` links `ubertopo_shape` now. forgedcc has to link only `ubertopo_dcc_proc` in stage 3, which brings `proc`, `shape` and `dcc` with it.

### What is tested

| Test | What it checks |
|---|---|
| `test_shape_all_ops` | The types and ops, with versions, inputs, outputs and parameters, against `tests/data/proc/all_ops.txt`. The file was written from the old list before the tests changed to the function. A second call for the same table is refused, and names the op or type |
| `test_dcc_proc_kit` | In a `Runtime` that refuses registrations outside kits: the kit is refused without `ubertopo` and when it is added twice; `validateAll` passes; the kind, every node type and some socket types belong to the kit, and the graph commands to coredcc; two `Runtime`s at once, one of which goes away first |
| `test_dcc_proc_kit` | A graph made with commands gives the right number with the kit's table, also after undo and redo. The building of plan 5 (G1), made with undoable edits, gives the same texts and hashes as before |
| `test_proc_kept_texts` | Unchanged: the kept texts read and give their hashes |

- **Run on Windows with clang, RelWithDebInfo:** the 18 programs `test_dcc_proc*`, 3 programs `test_proc_b*`, `test_shape_all_ops`, `test_proc_kept_texts`, `test_dcc_datapath` and `check_coredcc_includes`. All 25 passed.

### What isn't tested

- **UberTopo by itself with the new tag.** The local build is part of forgedcc and uses forgedcc's checkout of coredcc, which is at `172d291`. Only CI clones the tag.
- **Other compilers and the sanitizers.** CI does that.
- **The kit in forgedcc's host.** That is stage 3.

### For stage 2

- **Get the table with `dcc::kit_ops(rt)`.** A `ProcBridge` and `proc::run()` need its `table` and `snapshots`. Both keep their addresses until the `Runtime` goes away. Since 2026-12-31 the table changes when a plugin with nodes is loaded, replaced or removed, and a `ProcBridge` has to be made again then ([more](../design/procedural-plugin-ops.md)). `Generators` does that. It keeps pointers into the Runtime, so `Generators` has to go away before the `Runtime`.
- **Register the block type and its commands in `register_kit()`** in `dcc/proc/kit.cc`.
- **In tests,** `Doc` and `ProofDoc` take a function that loads the kits. `load_kits()` in `test_dcc_proc_kit.cc` is one. `ProofDoc(load_kits, building_recipe(), test::proof_hashes, 0, true)` makes G1 in such a host.
- **A new op** goes into `add_all_ops()`, and `test_shape_all_ops --write DIR` writes the file again. A changed line in it means that an op has changed, which [PD-017](../procedural-decisions.md#pd-013-to-pd-017-the-evaluator-cores-five-questions-2026-12-23) forbids for the ops in the kept texts.

## Stage 2, first part: the block, `Generators`, the mesh (2026-12-25)

The guide for hosts is [procedural-generated-block.md](../design/procedural-generated-block.md).

### What is built

- **`shape::PlacedMesh`** (`source/ubertopo/shape/placed_mesh.h`): one mesh of all bodies that a run placed. It includes nothing of coredcc.
  - `add_bodies()` finds the bodies in an output: a `body`, a table of instances or an `assembly`. `build_placed_mesh()` makes the mesh.
  - A body that is placed twice is triangulated once.
- **The block `ubertopo.Generated`** (`source/ubertopo/dcc/proc/generated_block.h`), saved with payload version 1. Only `graph` and `output` are saved.
  - Members that can only be read: `state`, `error`, `outputs`, `materials`, `wires`, `version`.
  - It has coredcc's `RenderGeometry`, `Spatial` and `Invalidation`.
- **`dcc::Generators`** (`generators.h`), one for each document. `update(ctx)` runs what has changed, and returns a list with times and errors.
- **`dcc::run_error()`** (`translate.h`) turns an error of a run into the graph's block and node, also inside a group.
- **The commands** `ubertopo.generated.new` and `ubertopo.generated.copy` (`generated_commands.h`), each one undo step.
- The kit `ubertopo.procedural` registers the block and the commands.

### What differs from the plan

- **Picking isn't built.** coredcc allows a block to leave `pick` out, so there is nothing that refuses: a click finds the object by its bounds, without a face. Part two added the faces ([below](#stage-2-second-part-picking-kept-documents-random-edits-2026-12-25)).
- **`update` is refused during an evaluation, but not during a render.** coredcc knows when it evaluates a graph or a scene (`Runtime::busyIfEvaluating`), and when a document is being loaded, saved or swept. It doesn't know when a host draws. forgedcc has to see to that itself.
- **After an error of a run, equal texts don't end the update.** The graph runs again, because the same error can be in another group now. The cache has all results up to the op that failed.
- **The same error isn't listed twice.** A block is in the list again when its error changes. A host that warns about every empty block reads the members `state` and `error`.
- **`materials` has only the names of faces that are drawn,** not those of faces without triangles.
- **`ubertopo.generated.new` and `.copy` use coredcc's own commands** for all but the block. One private command, `ubertopo.generated.create`, makes the block.

### Decisions, with reasons

- **`state` is worked out from the block and the document that asks, without the `Generators`.**
  - The block keeps a list of the graphs that its last run used, with their versions and whether each one was there.
  - So two documents in one process can't mix, and a block needs no pointer to an object that may be gone.
  - A second `Generators` for the same document runs nothing that the first one has run.
- **The epoch counts for `update`, but not for `state`.** The epoch moves with many changes that have nothing to do with a block, and none of them should show `Stale`. A deleted group that comes back is noticed through the list above.
- **A copy, a loaded block and an appended block start as `NotRun`,** and get the mesh of an equal block at the next `update`.
- **What a block shows is frozen.** `update` replaces it, so a renderer that still reads the old mesh keeps it whole.
- **An empty `output` shows everything that can be drawn, also if that is nothing.** An empty graph is `Ready` with an empty mesh. A name that the graph doesn't have, or that can't be drawn, is an error that lists the names that can.
- **`byteSize` counts the mesh for each block that shows it.** Shared meshes are therefore counted more than once, and the undo history is shortened a little early.
- **In the mesh:**
  - Every face has a number, also one without triangles, so that numbers don't move.
  - A column `material` that isn't text is ignored.
  - An instance that is in two outputs is drawn once.
  - A table that mixes bodies with other prototypes is an error.

### What is tested

| Test | What it checks |
|---|---|
| `test_shape_placed_mesh` | The mesh without coredcc: area, volume and number of triangles for each material against the body, for G1 with 3 and 30 storeys; mirrored and turned placements; the limits |
| `test_dcc_proc_generated` | Each row of the table in section 4 of the plan, with the numbers of runs and versions; the mesh through coredcc's `GeometryBuffers`; bounds, and a click on them; a deleted graph and a deleted group that come back by undo without an op that runs; a graph of another kind; an error inside a group; shared meshes, which go away with the undo history; a script's undo |
| `test_dcc_proc_generated_documents` | Both commands with undo and redo; saved, loaded and appended; a missing group; a host without the kit, which saves the same bytes again; two documents, and two `Generators` for one; the refusals |

- **Run on Windows with clang, RelWithDebInfo:** `test_shape_placed_mesh`, the 20 programs `test_dcc_proc*`, `test_dcc_render` and `check_coredcc_includes`. All 23 passed.
- **A picture of G1,** made from the mesh and coloured by material, was looked at. Its rear parapet can't be seen from behind, because it is a sheet that is drawn from one side.

### Measured

| What | Time |
|---|---|
| `update` with nothing changed, 1 block | 0.0003 ms (the stop rule allows 0.1 ms) |
| The same, 100 blocks | 0.03 ms |
| `update` after a change elsewhere in the document, 1 and 100 blocks | 0.09 ms and 3 ms |
| `update` after the door of G1 was moved, 1 block | 6 to 7 ms |
| The mesh of G1 with 3 storeys | 1.2 ms, 688 triangles, 250 KB |
| The mesh of G1 with 30 storeys | 8.2 ms, 7,168 triangles, 1.8 MB |

- The 100 blocks show the same graph.
- After a change elsewhere, each block is translated again and nothing runs. If that is too slow for documents with thousands of blocks, blocks with the same graph could share one translation.

### What isn't tested

- UberTopo by itself with coredcc `172d291`: the local build uses forgedcc's checkout. Whether the tag can be cloned is checked by UberTopo's CI.
- Other compilers and the sanitizers. CI does that.
- What else was missing here is tested since part two, except the refusal while a document is swept.

## Stage 2, second part: picking, kept documents, random edits (2026-12-25)

### What is built

- **Faces can be picked.** `Generated` has `pick`, `elementsInRegion` and the domain Face (`source/ubertopo/dcc/proc/generated_picking.h`).
  - `GeneratedPicking` owns a mesh and what finds its faces: coredcc's `InstanceIndex` over the placements, and one `shape::BodySearch` for each different body.
  - `BodySearch` (`source/ubertopo/shape/body_search.h`) is a tree over the triangles of one body, in the body's own whole steps. It includes nothing of coredcc.
  - `PlacedMesh::Placement` has its matrix now.
- **Two functions between the two ways to name a face:** `picture_face(mesh, hit)` gives the number in the picture, and `picked_face(mesh, number)` gives the placement and the face's row in its body. In `shape/`, `PlacedMesh::face()` and `number()` do the same without coredcc.
- **Two kept documents** in `source/ubertopo/tests/data/proc/kept/documents/`, with a text of what each has to show, and a note that they are never written again ([PD-017](../procedural-decisions.md#pd-013-to-pd-017-the-evaluator-cores-five-questions-2026-12-23)).
  - `building-1` has G1 with 3 storeys, and a copy with its own graph, 9 storeys, another material and an output by its name.
  - `power-line-1` has two blocks with one graph, one of which shows only the poles.

### Decisions, with reasons

- **The search structures are made at the first pick,** not with the mesh. Dragging a slider makes a new mesh in each step, and nobody picks in most of them. With 30 storeys the first pick costs about 5 ms once.
  - A pick may change nothing in the document, and it doesn't: the structures are in memory only, and no answer depends on whether they were there.
  - So picking is allowed on the document's thread only, as coredcc does it.
- **Blocks that show one mesh share its search structures.** An undo finds both again while the undo history holds the old mesh.
- **Faces are hit from both sides,** as those of the complex are. A hit says whether it came from behind (`backFacing`).
- **A region gives the numbers in the picture,** and a hit gives placement and face. coredcc's list of a region has one number for each element and no place for a placement. The guide says so.
- **The closest element isn't answered,** for the same reason.

### What differs from the plan

- The plan didn't mention regions. coredcc's interface asks for them and the complex answers them, so the block does too.
- Nothing can be picked in a block with more than 4,194,304 placements, which is the limit of `InstanceIndex`. Such a mesh would usually be over its own limit before.

### What is tested

| Test | What it checks |
|---|---|
| `test_dcc_proc_generated_picking` | Picks and rectangles against a test of every triangle that is drawn, with fixed seeds: placement, face and distance. G1; G1 with 5 storeys after an update, and before that update; an object that is stretched and mirrored; three placements, one mirrored and one turned; faces with holes; a power line with 45 placed parts; the sheets of a fence, also from behind; an empty block; several blocks with one mesh, and several objects with one block. 3,270 rays hit something, and all agree |
| `test_shape_placed_mesh` | `BodySearch` has the triangles that the mesh draws, and `number()` is the way back from `face()` |
| `test_dcc_proc_generated_kept` | Both kept files load and show what their texts say: triangles, faces, placements, wires, areas by material, and a hash of all faces with their ids and corners in whole steps. Saved again, they show the same, and the bytes have a known hash. The documents made by today's code show the same as the kept ones |
| `test_dcc_proc_generated_random` | After random edits, each block equals the one in a fresh document that loaded the same content: state, error, texts, mesh, and a pick. The edits are values, links, outputs, other graphs and groups, deleting, copying, renaming, undo, redo, saving and loading |
| `test_dcc_proc_generated` | New: a mesh over the limit (2,000 storeys), with the numbers in the error; an error inside a script node, with the right graph and node |
| `test_dcc_proc_generated_documents` | New: members of a later version of the file are saved again; `update` is refused while a document is saved or loaded; a group that two graphs share rebuilds both |

- **Random edits:** the normal run has 2 documents and takes 1.9 s. The long run has 100 and took 91 s: 4,934 edits, 3,907 updates, 7,198 blocks compared, 3,495 of them `Ready`. No difference was found. It is the test `test_dcc_proc_generated_random_long`, with the label `long`.
- **Run on Windows with clang, RelWithDebInfo:** the 23 programs `test_dcc_proc*`, `test_shape_placed_mesh` and `check_coredcc_includes`. All 25 passed.
- **No fault of the first part was found.**

### Measured

RelWithDebInfo, one run of `test_dcc_proc_generated --times`. A picture here is `update` and the copy into coredcc's buffers, without drawing.

| What | 3 storeys | 30 storeys |
|---|---|---|
| Triangles | 688 | 7,168 |
| First picture | 10.8 ms | 74.5 ms |
| After the door was moved | 6.6 ms | 47.9 ms |
| After another storey height | 7.7 ms | 58.0 ms |
| After another material | 5.7 ms | 43.9 ms |
| Of that, making the mesh | 1.1 to 1.2 ms | 3.4 to 4.6 ms |
| First pick, which makes the search structures | 1.3 ms | 4.7 ms |
| Another pick, on average | 0.005 ms | 0.003 ms |
| A rectangle | 0.05 ms | 0.3 ms |
| Memory of the mesh | 0.24 MB | 1.76 MB |
| Memory of the search structures | 0.03 MB | 0.33 MB |
| `update` with nothing changed | 0.0002 ms | 0.0002 ms |

- The stop rule allows 0.1 ms for the last row.
- With 30 storeys, running the graph takes about nine tenths of the time after a change. Another run on the same day was up to a sixth slower.

### What isn't tested

- **UberTopo by itself with coredcc `172d291`.** The local build uses forgedcc's checkout. Whether UberTopo alone clones the new tag is checked by its CI.
- **Other compilers, systems and the sanitizers.** CI does that. The kept files have to give the same hashes there. If one doesn't, a format isn't exact, and the test says so.
- The refusal of `update` while a document is swept.
- The limit of 4,194,304 placements when picking.
- **In the random edits,** blocks that no object uses aren't compared, because coredcc doesn't save them.

### Good to know

- **Two saves of the same new document differ** in their bytes, because ids are random. A file that is loaded and saved again without a change has the same bytes, with one exception: a `graph` that was set to none is written as an empty member the first time, and isn't written after that. Both mean the same.

### For stage 4

- **A reference needs the persistent ids.** `PlacedMesh::face(number)` gives those of the placement and the face. From a hit, call `picture_face()` first.
- **Nothing says yet that a hit is from an older version of the block.** The functions take the mesh, so a caller has to keep the mesh or compare `version`. Stage 4's functions have to give nothing if the block has a newer one.
- **When `RenderInstances` comes (stage 5),** the number in the picture and the list of a region have to be looked at again.

## Stage 4, UberTopo's half: references to faces, their properties, spaces for a cut (2026-12-25)

### What is built

- **The collection `faces` of the block** (`source/ubertopo/dcc/proc/generated_faces.h`). It can only be read.
  - The key is `PLACEMENT/FACE`: the persistent ids of the placement and of the face in its body, each with 32 hex digits, as a complex writes its ids.
  - A body that is a result itself has no placement. The first part of its key is then 32 zeros, which is the null id.
  - `faces[N]` is the face with the number N in the picture. The collection has as many faces as the block has numbers.
- **The properties of a face:** `key`, `placement`, `class`, `material`, `area`, `thickness`, `normal`.
- **`generated_face_ref()`** gives a reference from a number in the picture and the block's version, and **`generated_hit_ref()`** from a hit and the version. The first has the same parameters as `render_face_ref()`.
- **`generated_spaces()`** gives the spaces for the cut view as `RenderSpaces`, which now has a header of its own (`source/ubertopo/dcc/render_spaces.h`). `complex_render.h` includes it, so nothing changes for its users.
- **Without coredcc,** in `source/ubertopo/shape/placed_faces.h`: `PlacedFaces` finds faces by their ids, and `face_facts()` says what is known of a face.

### Decisions, with reasons

- **Faces that aren't drawn are in the collection.** They have numbers, so `faces[N]` would otherwise be another face than the one with the number N.
- **Two faces can have the same key** in two cases:
  - The block shows several outputs that have the same placement at different places or with different bodies.
  - The block shows several bodies that aren't placed, and the same id is in more than one.
  - The key is then ambiguous. Finding it fails with `FailedPrecondition`, as it does for a complex, and the two functions give nothing. `faces[N]` still gives each of the faces.
  - If `output` names one of the outputs, the key is clear again.
- **`normal` and `thickness` are extra properties.** The area needs the normal anyway, and the thickness is a column of the body. Columns that a graph adds itself (`user.*`) can't be read yet.
- **The area** comes from the exact corners, without the holes. For a face that isn't quite flat it is the area seen along the normal.
- **An item keeps the ids and not the number.** A path that was resolved before a run therefore reads the same face after it. If the face is gone, all its properties are unset.
- **There is no function in `dcc/ts/`.** For a complex, a script has the column of ids and can make the key itself. For a generated face it would need the ids of all placements and bodies. The host's native function is simpler ([below](#for-forgedcc-stage-4)).
- **The spaces:**
  - Every body of a run already has its regions, and whether they are solid or empty. The function only numbers them for all placements, so nothing is stored for it.
  - The outside is region 0 for all placements. Two placements never share another region, also if they touch or overlap.
  - If no body says what its spaces are, the answer is `NotStated`, for example for a fence of sheets. If some bodies say it, the regions of the others are `Unknown`.
  - Mirrored placements need no exchange of the two sides, because the mesh turns their triangles round.

### What a cut through a building shows

- **G1 is a shell of single faces** ([PD-004](../procedural-decisions.md)). The function says `Known`, with one empty region for each storey.
- **A cut therefore shows open rooms and fills nothing.** The walls are lines, because their thickness is only a number in the graph's output. This is what PD-004 decided, so the owner has nothing to answer.
- **A later addition for forgedcc:** the cut view could draw such walls as thick as `thickness` says. I recommend it only when somebody needs plans or sections of these buildings.

### What differs from the plan

- The plan asked for the class, the material, the placement's id and the area. `key`, `thickness` and `normal` are new.
- Section 10 said that the list of rooms wasn't checked on frozen bodies and mirrored placements. It works for both.

### What is tested

| Test | What it checks |
|---|---|
| `test_dcc_proc_generated_faces` | Every face by number and by key against its body: class, material, area, normal, thickness, placement, and the sum of the areas against the triangles. G1, three courtyards of which one is mirrored, the two blocks of the kept power line, and a body without a placement |
| The same | References as text: 3 storeys, 5, and back with undo and redo; another wall material; saved and loaded; a copied object; a failed run; a deleted block |
| The same | Both functions: other versions, numbers that are too large, negative, broken or infinite, hits on the bounds and on an edge, blocks of other kinds, a stale block. Ambiguous keys. Keys with wrong spelling |
| `test_dcc_proc_generated_picking` | New: for each ray that hits, the reference from the hit equals the one from the number of the face that a test of all triangles found |
| `test_dcc_proc_generated_spaces` | Bodies made by hand: a closed box, a box with a room, both placed several times and mirrored, a fence of sheets, a box that doesn't say what it is |
| The same | Three courtyards, the power line and the posts of a fence: a point on each side of each drawn face is tested with a ray through the triangles. G1 with 3 and 5 storeys |
| `test_shape_placed_mesh` | New: `PlacedFaces` and `face_facts()` without coredcc, for all faces of two bodies in five placements, two of them mirrored |

- **Going from 3 to 5 storeys, all 223 faces of G1 stay,** and the building then has 377. The roof and its parapet are the same faces, higher up. Going back, the 154 faces of the new storeys aren't found any more, and with redo they are found again.
- **Run on Windows with clang, RelWithDebInfo:** the 25 programs `test_dcc_proc*`, `test_shape_placed_mesh`, `test_dcc_render` and `check_coredcc_includes`. All 28 passed. The kept documents and the kept texts are unchanged.

### Measured

RelWithDebInfo, one run of `test_dcc_proc_generated_faces --times`. The line has about 1,000 poles and was made by placing the poles of the proof graph closer together.

| What | G1 with 30 storeys | A power line |
|---|---|---|
| Placements | 1 | 8,933 |
| Faces | 2,302 | 268,110 |
| Making the lists, at the first search | 0.22 ms | 1.7 ms |
| Memory of the lists | 9 KB | 256 KB |
| 1,000 faces by their ids | 0.07 ms | 0.26 ms |
| 1,000 areas, read by key through coredcc | 9.1 ms | 7.1 ms |
| 1,000 references from numbers | 1.0 ms | 1.1 ms |
| The spaces for a cut | 0.02 ms | 5.1 ms |

- **Nothing is made before somebody asks.** The lists are made when a face is read or searched for the first time, and all blocks that show the same mesh share them. Reading `length` doesn't make them.
- Each face that is read through the collection leaves a small record in the block, which `byteSize` counts.

### What isn't tested

- **`RenderSpaces` in forgedcc's cut view.** That is forgedcc's half.
- **Other compilers, systems and the sanitizers.** CI does that.
- **The state `Lost`.** A body whose regions are out of date can't come from a run.

### Good to know

- **The rows of a body aren't in the order of the faces' ids.** `topo::freeze()` orders them by place. So `PlacedFaces` keeps one sorted list for each different body.
- **The lowest floor of an extruded solid has its front inside,** because the front of every floor looks up. Seen from below, such a solid has a hole in a renderer that draws only fronts. That has been so since plan 5, and it is right for storeys. I didn't change it. **Done since** ([2026-12-30-solid-bottoms.md](2026-12-30-solid-bottoms.md)): the mesh, a pick's normal and the spaces turn such a face.
- **The comment on region ids in `topo/regions.h` was out of date** and is corrected.
- No other fault of the earlier stages was found.

### For stage 5

- If instances replace the one mesh, `faces[N]` and `generated_spaces()` still count through all placements, but the picture may not. `generated_hit_ref()` doesn't depend on the picture's numbers.

## For forgedcc, stage 4

Include `ubertopo/dcc/proc/generated_faces.h`. The library is still `ubertopo_dcc_proc`.

| For | Call |
|---|---|
| The path of a face in a picture (`complex_facts.cc`) | `generated_face_ref(library, block, version, number)`, if `generated_of(library, block)` isn't null. Otherwise `render_face_ref()`, as today. The parameters are the same |
| The reference of a hit (`pickKey`) | `generated_hit_ref(library, block, version, hit)`, from a native function that scripts can call. The reference has two key segments, `faces` and the key |
| The spaces for the cut view | `generated_spaces(*generated_of(library, block))`. The result has the type of `render_spaces()` and the same order: two numbers for each face, behind and in front |
| What a face is | `faces["KEY"].class`, `.material`, `.area` and the others, below the block |

- **`version` is the block's when the picture was made or the hit was found.** For the picture it is the number that `RenderGeometry` gave.
- **A null reference** means that the block shows something else by now, that there is no such face, or that its key is ambiguous.
- **Keep the spaces** as long as the block's `version` stays, because each call goes through all faces.
- **The warning that a cut fills a generated building** can go once the cut view asks for the spaces.
- **Call all of these on the document's thread.**

## For forgedcc (stage 3)

- **Load the kits in this order:** `ubertopo`, then `ubertopo.procedural`. Link `ubertopo_dcc_proc`.
- **Keep one `Generators` for each document,** and destroy it before the document.
- **Call `update` before the scene is evaluated or read, never from a function that a render calls.** UberTopo can't detect that.
- **Warn from the members `state` and `error`,** not from the list that `update` returns.
- **The last reference to a mesh has to go on the document's thread.** The bodies in it are counted without atomics. A renderer that copies the triangles in `fill` has no reference.
- **The number in a picture isn't always a hit's `element`** (a hit on a wire has 0). Use `dcc::picture_face()` before a hit is compared with a picture, such as in `pickKey`.
- **Pick only on the document's thread.** The first pick makes the search structures.
