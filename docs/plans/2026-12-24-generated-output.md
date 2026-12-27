# A block that shows a graph's output (milestone K1)

- **Status:** **draft 2**, after a [pressure test](2026-12-24-generated-output/pressure-test.md) with a prototype. Approved by the owner on 2026-12-24 with its recommendations ([PD-031 to PD-034](../procedural-decisions.md#pd-031-to-pd-034-showing-generated-output-in-a-document-milestone-k1-2026-12-24)). Being built since 2026-12-25 ([outcome](2026-12-24-generated-output-outcome.md)). Stages 1 and 2 are merged (UberTopo#21), stage 3 is built on forgedcc's branch `procedural-generated-output`, and UberTopo's half of stage 4 on `procedural/generated-faces`. Plan 6 is merged.
- **Asked for by** forge-planner on 2026-12-24, for milestone K1 of the strategy: a generated building seen in a forgedcc render. The owner agreed to the request for a plan.
- **Not in this plan:** what a material's name means, and drawing an object with several materials. forge-planner writes that plan, for forgedcc.
- **How claims are marked:** [run] in the prototype, [read] in the source, [inferred] from it, or **not checked**. coredcc was read at `172d291`, UberTopo at `a057c48`.

## 1. Summary

- A new block type, `ubertopo.Generated`, belongs to an object as its data. It names a graph, and shows what the graph makes.
- **The document saves the recipe,** which is the graph and the block's few settings. It never saves the output.
- **The host runs the graph** by calling one function before it evaluates the scene. Only what changed runs again.
- **A renderer sees one mesh** in metres, with face numbers, material numbers and material names. All placed parts are in it. Instances come later in the same block (stage 5).
- The smallest version shows the building of plan 5 (G1), made by a script under Node.

## 2. For the owner

1. **May the block be saved, with only its recipe in the file?** **Answered: yes.** The strategy says that a Transient block shows the output, which is a block that is never saved. I recommend a saved block whose output isn't saved.
   - With a Transient block, an object in a loaded file points to a missing block until somebody makes it again under the same id, and the file doesn't say which graph it showed. A graph that only such a block points to would be lost at the second save [read].
   - **Where the strategy's word comes from:** forgedcc's boundary report of 2026-12-16. No reason for it is recorded, a saved block with only a recipe wasn't considered, and the owner wasn't asked. The recorded reasons are that output is derived, and that there can't be a block for each tree. This plan keeps both.
   - **The price:** one more saved block type that has to stay readable. And once people keep documents with generated buildings, their graphs have to go on working. [PD-017](../procedural-decisions.md#pd-013-to-pd-017-the-evaluator-cores-five-questions-2026-12-23) promises that: an op in the kept texts never changes, and a correction is a new op. So a corrected op reaches old buildings only if somebody puts it in.
   - **Still open:** the strategy also allows one block for each tile of a large world. Tiles that come and go with the view shouldn't each be a saved block. That is for the plan that needs tiles.
2. **Should the first building be drawn as one mesh, and instances come later?** **Answered: yes.** I recommend it. A building has one placement, so instances gain nothing there.
   - forgedcc's renderer already keeps a mesh once for all objects that use it, with 176 bytes for each object [read]. What is missing is that it reads coredcc's list of instances. Each placed part could then be drawn like an object. That needs a plan of its own in forgedcc.
   - Until then a power line with 1,000 poles is one mesh with several hundred thousand triangles, and each change of a pole sends all of it again.
3. **Should a graph that fails show nothing?** **Answered: yes** (the owner, 2026-12-24). The block is empty, and says which node failed and why. The same document then always gives the same picture.
   - A building therefore disappears while a slider is out of range, so forgedcc has to say it in words (section 7).
   - The other way is to keep the last good output. That is nicer while dragging a slider, but the picture would then depend on what was done before, and an agent could take an old building for the new one.

**Needs no answer unless you disagree:**
- **A copy of a building shares its graph,** as copies share data elsewhere, so editing one changes both [run]. A command makes an independent copy (section 3).
- The output can't be edited. A command that copies it into an ordinary complex can come later.
- Runs block the program while they last: 9 ms for 3 storeys and 78 ms for 30 [read, plan 5's outcome].
- It comes after plan 6, because both change `body` and the table of ops.

## 3. What the document holds

| What | Where | Saved |
|---|---|---|
| The graph and the groups that it uses | `GraphDef` blocks of the kind `ubertopo.procedural` | Yes, as today |
| Which graph, and which of its outputs | `ubertopo.Generated`: `graph` (a nullable pointer) and `output` (a name, or empty for all that can be drawn) | Yes |
| The bodies and tables that the run made | In memory: the evaluator's cache, and the block while it shows them | No |
| The mesh and the search structures for picking | In memory, one for each different output, shared by all blocks that show it. The search structures are made at the first pick | No |
| Where the building stands | The object's transform | Yes, as today |

- **Several objects can use one block,** and several blocks can use one graph. Equal graphs share their results through the cache.
- **Two buildings with different sizes** are two small graphs that call the same group with other values. That works today [read: the proof graphs of plan 5]. Values of the inputs on the block itself can be added later without a change of what is saved now.
- **Commands:** `ubertopo.generated.new` makes the object, the block and an empty root graph in one undo step. `ubertopo.generated.copy` copies the object, the block and the root graph, and shares the groups.
- **The block type needs** `duplicate`, `byteSize` (so that the undo history counts the output that it keeps alive), `assign` (which leaves the output in memory alone) and `rekey` (so that a file can be appended). `graph` and `output` are set with undo.
- **A graph with feedback** starts from its initial state in each run. Otherwise the output would depend on more than the document.
- **Inputs from the document,** such as a drawn curve, aren't in this plan.

**Rejected:**

| Way | Why not |
|---|---|
| A Transient block | Question 1 |
| No block: an attachment on the object says which graph to run | coredcc asks an object's data and the object for a mesh, not its attachments [inferred] |
| Generated `Complex` blocks of doubles | The body would be copied and rounded into another type, into the undo history, and saved |
| `ComplexBlock<Lattice>` | It owns an editor and a journal and copies the body. A frozen, shared body needs neither [inferred] |

## 4. Who runs the graph, and when

- **coredcc has no hook for it.** Renderers ask a block for its version and its mesh, and those functions may change nothing [read: `render-geometry.md`]. forgedcc fails a frame in which the document changed.
- **`dcc::Generators`** is a C++ class in UberTopo that the host keeps, one for each document. It has a bridge for each different root graph, and one cache of results for all. With one bridge for 100 graphs an unchanged check takes 25.6 ms, with a bridge each 3.5 ms [run]. The table of ops belongs to the kit, which hands it out.
- **`generators.update(ctx)`** goes through all blocks of the type and brings them up to date. The host calls it before it evaluates the scene.

**What `update` does for a block:**
1. It compares the versions of the graph and of every group that the last run used, and the document's epoch (`Library::epoch()`). If none has changed, it is done. Versions alone aren't enough: a group that is deleted and comes back by undo changes none of them, and the building stayed away [run].
2. It translates the graph. If the text and the values are those of the last run, it is done, unless that run failed: the same error can be in another group now.
3. It runs the graph.
4. It compares the hash of what is shown with the one from before. Only if that differs does the block get a new version, and only then is the scene told that the block's data changed (positions, topology and materials). Versions come from one counter for the whole process, so that a number never comes back for another output.

| Event | What happens |
|---|---|
| A graph or a group is edited | The next `update` runs what depends on it |
| An edit that doesn't change the output, such as a moved node | No new version, so the renderer does nothing |
| Undo or redo | The next `update` finds the results in the cache |
| A file is loaded | The block is there and empty. The first `update` runs its graph |
| The graph is deleted | The block shows nothing, and its state is `NoGraph` |
| The translation or the run fails | The block shows nothing. `state` is `Failed`, and `error` names the graph, the node and the reason. It is tried again when step 1 finds a change |
| The block is duplicated | The copy has the same recipe |
| A deleted graph or group comes back by undo | The next `update` finds the results in the cache |
| The host never calls `update` | The block is empty, and its state is `NotRun` |
| The document changed after the last `update` | The block still shows the old output. Its state is `Stale` if `graph` or `output` was set, if one of its graphs has another version, or if one is gone or back |

- **`state` is worked out when it is asked for,** with the check of step 1 but without the epoch, which moves with changes that don't concern the block. So it never says `Ready` for an old output.
- **`update` is refused while coredcc evaluates a graph or a scene.** coredcc doesn't know when a host draws, so the host must not call `update` from a function that a render calls.
- **`update` writes nothing that is saved or undone.** So it is no command and has no undo step.
- **It returns a list** of the blocks that ran, their times and their errors, for a script. An error is listed once, so a render's warnings come from the members `state` and `error`.
- **Rejected: running the graph inside the block's version function,** when a renderer asks. Those functions may change nothing, the block's bounds would be asked for before it, and an error would have nowhere to go.
- **Rejected: a command "generate".** Agents would forget it and look at an old building.

## 5. What a renderer sees

`ubertopo.Generated` implements `RenderGeometry` and `Spatial`.

- **Which outputs:** a `body`, a table of instances, and an `assembly`. G1 gives a table with one placement [read].
- **One mesh:** each placed body is turned into metres (its coordinates are whole steps of 2⁻¹³ m), then moved by its frame. Mirrored placements turn the winding.
- **Normals** come from the exact coordinates, one for each face, as for the complex.
- **Precision:** positions are `float`s. 1 km from the block's origin that is about 0.06 mm, and at 10 km about 1 mm. Something far away belongs into the object's transform.
- **Face numbers** count through all placed faces. A table in the block leads from a number back to the placement and the face.
- **Materials:**
  - A triangle has the number of its face's material. The block's names are those of all faces that are drawn, sorted.
  - A placement's column `material` counts for faces without one of their own.
  - The empty name stays, and means "not stated".
- **UVs:** bodies have none yet. The mesh has no `uv`, and textures that need one don't work.
- **Size:** if the mesh would be larger than coredcc allows, the block's state is `Failed` with the numbers.
- **Wires** (plan 6) have no faces, so they aren't in the mesh. `update` says how many there are. Since [wires as copies](2026-12-26-wires-as-copies.md) the block lists them as copies of thin tubes.
- **Picking:** faces only. It uses coredcc's `InstanceIndex` over the placements, and one search structure for each different body. They are made at the first pick, not with the mesh, so that dragging a slider doesn't pay for them.
  - A hit has the place of the placement and the number of the face in its body, which isn't the number in the picture [run]. Two functions, `picture_face()` and `picked_face()`, turn one into the other. **Changed** by [wires as copies](2026-12-26-wires-as-copies.md#the-new-numbers): a hit on a face has the instance -1 and the number in the picture, and an instance of 0 or more is a wire.
  - A region (a rectangle on the screen) gives the numbers in the picture, because coredcc's list has no place for a placement.
  - Faces are hit from both sides, as those of the complex are, although single faces are drawn from their front only.
  - A search for the closest element finds nothing: coredcc's answer has no place for a placement either.
- **Bounds** are those of the placed points, computed when the output changes.

**Stage 5, in the same block: `RenderInstances`.** The host says when it makes the block type known that its renderer draws instances. The block then gives its placements instead of the one mesh, never both. (With the wires it gives both: the mesh, and the wires as copies.) The key of a mesh is made from the body's hash, a version number of the code that makes the mesh, and all settings that change it. Whether a region may then still give the numbers in the picture has to be looked at again.

## 6. Selecting a generated face

- **A stored selection** is a reference to `faces["PLACEMENT/FACE"]` of the block, with the persistent ids of both. It survives a new run if the graph makes the same face again, and is "not found" otherwise.
- **A face's properties** can be read: its class (`wall`, `window`), its material, its placement's id, its area, its normal and its thickness.
- **A key can belong to two faces** if the block shows several outputs with the same placement at different places, or several bodies without a placement. Then it finds nothing, and says that it is ambiguous.
- **Two functions give a reference:** one from the number in a picture, one from a hit's placement and face. The second stays right when instances come. Both give nothing if the block has a newer version.
- **It isn't an address in the graph.** Which node made a face, and changing single faces by hand, belong to the plan for overrides.

## 7. What moves where

**UberTopo**
- `UBERTOPO_COREDCC_TAG` goes to `172d291` or later, for the material numbers. litestl stays where it is [read]. **Done** in stage 1.
- The table with all ops was only in test code. **Done** in stage 1: it is `shape::add_all_ops()`, without coredcc.
- A new kit `ubertopo.procedural` registers the graph kind, the nodes and the block type, and coredcc's commands on graphs. A host without generators doesn't load it. **Done** in stages 1 and 2.
- A function that turns an error of a run into the graph's block and node. **Done** in stage 2: it is `dcc::run_error()`.

**forgedcc** (stages 3 and 4 here)
- Both submodules move. It links `ubertopo_dcc_proc`, which brings `proc` and `shape`, and loads the kit. None of that is done today [read].
- Its document keeps the `Generators` and calls `update` before its own evaluations [read]: each frame of a render, `drawnObjects`, the headless lists of objects, the document's summary and `pickKey`.
- **Two collections in its root:** `graphs` and `generated`. Without them a script can only reach a graph through an object that shows it.
- **Warnings** for objects whose block is `NotRun`, `NoGraph` or `Failed`, in renders, in `drawnObjects` and in the summary. Today such an object counts as drawn, and nothing says that it is empty [read].
- Scripts get `updateGenerated(ctx)`, which returns the list of section 4, and can read the names of outputs and materials.
- **Naming faces:** `complex_facts.cc` and `pickKey` know only the complex [read], and each needs a second case.

**For forge-planner**
- **Wanted: a function that a host can set, which coredcc calls before it evaluates a scene.** It isn't needed for K1's picture.
  - Scripts call coredcc's `cdcc.pick` and `cdcc.evaluateScene` themselves, and forgedcc can't put `update` before those. The select tool and the stroke command use the last evaluation in the same way.
  - Without it they answer with the last `update`. The guide says so, forgedcc's scripts get wrappers, and `state` says `Stale`.
- The strategy's words "one Transient block, or one per tile" would change to "one saved block for each generated object, whose output isn't saved; tiles are open" (PD-031).
- For the plan about materials:
  - The names come from `materialNames`, and the empty name means "not stated".
  - Sheets are drawn from one side only. The walls of G1 are single faces with their front outside, so its picture isn't affected. The fences of plan 6 are.
- **The cut view** knows rooms only for the complex of doubles [read]. A cut through a generated building would be filled as if it were solid. forgedcc should warn until it asks this block too. This plan offers the function, with the same result as `render_spaces`. **Done** in stage 4: it is `dcc::generated_spaces()`. A cut through G1 fills nothing, because its walls are single faces (PD-004).

## 8. Stages

| # | What | Where | Shows |
|---|---|---|---|
| 1 | The new coredcc, the table of ops in `shape/`, the kit with the graph kind | UberTopo | The kind works in a strict host |
| 2 | The block with its commands, `Generators`, the mesh with materials, bounds, picking. **Done,** in two parts: picking, the kept documents and the random edits were the second | UberTopo | G1 as a mesh, through coredcc's `GeometryBuffers` |
| 3 | Links, kit, collections, `update`, warnings, the script function, a test that makes G1 from a script. Built on forgedcc's branch `procedural-generated-output` | forgedcc | **K1's picture,** in one material until forgedcc's plan for several is built |
| 4 | References to faces, their properties, the list of rooms (UberTopo's half, **done**); face paths, `pickKey` and the cut view (forgedcc's half) | both | A face of a building named from a picture |
| 5 | `RenderInstances`. Wires as tubes are merged ([plan](2026-12-26-wires-as-copies.md)). Bodies as copies are approved ([plan](2026-12-26-bodies-as-copies.md)) | both | G2 |

- **G1 from a script** takes 374 calls (87 nodes, 143 links, 76 values and more) [run, counted from the recipe]. With helper functions that is a test of 150 to 200 lines [inferred].

## 9. Tests

- **The mesh against the body:** area, volume and number of triangles for each material, for G1 with 3 and 30 storeys. A mirrored and a turned placement. The size in metres.
- **Kept documents:** one saved file with G1 and one with a power line stay in the test data, and have to show the same in every later version.
- **Events:** each row of the table in section 4, with the number of runs and the version. A version that stays the same after an edit without effect.
- **Undo:** an edit, undo and redo give the first and the second mesh again, without an op that runs.
- **Files:** saved and loaded, the first `update` gives an equal mesh. A host without the kit keeps the block and saves it again unchanged.
- **Errors:** a failing op inside a group is reported with the right graph and node. After a correction the block shows the output again.
- **Random edits** of the building's values, with undo, saving and loading in between. After each, the block equals one from a fresh document.
- **Picking:** the face under a pixel against rays through the triangles, with several placements, one of them mirrored and one turned. References to faces after another number of storeys.
- **Several blocks** with one graph, several objects with one block, a deleted graph, a group that two graphs share.
- **forgedcc:** the script's picture against the same building made as an ordinary complex.

**Measured:** `update` with nothing changed, for 1 and 100 blocks. The mesh of G1 with 3 and 30 storeys. A building's first picture, and one after a change of a value. The times are in the [outcome](2026-12-24-generated-output-outcome.md). Those of the pictures end with coredcc's buffers. Drawing them needs forgedcc.

## 10. Claims this plan depends on

| Claim | State |
|---|---|
| A saved block may keep data in memory that isn't in its payload, and get it from outside a command | [run] |
| `invalidateData` outside a command is allowed, and makes no undo step | [run] |
| `InstanceIndex` can be used by a block without `RenderInstances`, with a scale in the matrices | [run], at most 0.006 mm off in the prototype. The real block hits the same faces as rays through all triangles |
| The search structures for `Lattice` work on a frozen body without an editor | [run], also in the real block, with `topo::FaceBvh` |
| UberTopo builds with coredcc `172d291` | [run], five of its dcc tests pass. In stage 1 all 18 programs `test_dcc_proc*` passed |
| forgedcc builds with it | [run]: forgedcc's master has pinned `172d291` since 2026-12-24, and needed no change |
| A script can make G1's graph, with its lists | [read], not run under Node |
| The hash of a run's outputs is there at no extra cost | [read]. It doesn't cover the choice of output or the version of the mesh code |
| Later versions can load a saved document and show the same | [run] for two documents on Windows with clang. CI has to show it for other systems and compilers |
| The check of unchanged blocks is cheap | [run]: 0.0003 ms for one block, 0.03 ms for 100, with the real block |
| The list of rooms works on a frozen body, with mirrored placements | [run] in stage 4: for each side of each drawn face of three graphs, a ray through the triangles gives the same answer |

## 11. Stop rule

Stop, write it down and ask, if a stage needs a change in coredcc or litestl (the function in section 7 isn't needed for any stage), a change of the rule that nothing outside `dcc/` includes coredcc, or a change of an owner decision; or if an `update` with nothing changed takes over 0.1 ms for a block of G1's size.
