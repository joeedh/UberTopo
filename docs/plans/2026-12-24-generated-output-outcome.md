# Generated output in a document (milestone K1): outcome

- **Status:** stages 1 and 2 of 5 are built, on the branch `procedural/generated-output`. They aren't merged.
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

- **Get the table with `dcc::kit_ops(rt)`.** A `ProcBridge` and `proc::run()` need its `table` and `snapshots`. Both keep their addresses until the `Runtime` goes away, so `Generators` has to go away before the `Runtime`.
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

## For forgedcc (stage 3)

- **Load the kits in this order:** `ubertopo`, then `ubertopo.procedural`. Link `ubertopo_dcc_proc`.
- **Keep one `Generators` for each document,** and destroy it before the document.
- **Call `update` before the scene is evaluated or read, never from a function that a render calls.** UberTopo can't detect that.
- **Warn from the members `state` and `error`,** not from the list that `update` returns.
- **The last reference to a mesh has to go on the document's thread.** The bodies in it are counted without atomics. A renderer that copies the triangles in `fill` has no reference.
- **The number in a picture isn't a hit's `element`.** Use `dcc::picture_face()` before a hit is compared with a picture, such as in `pickKey`.
- **Pick only on the document's thread.** The first pick makes the search structures.
