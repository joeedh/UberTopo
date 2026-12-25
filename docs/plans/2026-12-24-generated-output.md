# A block that shows a graph's output (milestone K1)

- **Status:** **draft 1**, before its pressure test. Not approved. Nothing may be built until the owner has approved it.
- **Asked for by** forge-planner on 2026-12-24, for milestone K1 of the strategy: a generated building seen in a forgedcc render. The owner agreed to the request for a plan.
- **Not in this plan:** what a material's name means, and drawing an object with several materials. forge-planner writes that plan, for forgedcc.
- **How claims are marked:** [read] in the source, [inferred] from it, or **not checked**. coredcc was read at `172d291`, UberTopo at `a057c48`.

## 1. Summary

- A new block type, `ubertopo.Generated`, belongs to an object as its data. It names a graph, and shows what the graph makes.
- **The document saves the recipe,** which is the graph and the block's few settings. It never saves the output.
- **The host runs the graph** by calling one function before it evaluates the scene. Only what changed runs again.
- **A renderer sees one mesh** in metres, with face numbers, material numbers and material names. All placed parts are in it. Instances come later in the same block, when forgedcc can draw them.
- The smallest version shows the building of plan 5 (G1), made by a script under Node.

## 2. For the owner

1. **May the block be saved, with only its recipe in the file?** The strategy says that a Transient block shows the output, which is a block that is never saved. I recommend a saved block whose output isn't saved. The output is still derived, as decided.
   - With a Transient block, an object in a loaded file points to a missing block until somebody makes it again under the same id, and the file doesn't say which graph it showed.
   - The price is one more saved block type that has to stay readable.
2. **Should everything be drawn as one mesh at first, and as instances later?** I recommend it. forgedcc can draw one mesh today, and has no plan yet for drawing instances. A building has one placement, so it loses nothing.
   - The price: a power line with 1,000 poles would be a mesh with several hundred thousand triangles until then.
3. **Should a graph that fails show nothing?** **Answered: yes** (the owner, 2026-12-24). The block is empty, and says which node failed and why. The same document then always gives the same picture.
   - The other way is to keep the last good output. That is nicer while dragging a slider, but the picture would then depend on what was done before, and an agent could take an old building for the new one.

**Needs no answer unless you disagree:**
- The output can't be edited. A command that copies it into an ordinary complex can come later.
- Runs block the program while they last: 9 ms for 3 storeys and 78 ms for 30 [read, plan 5's outcome].
- It is built after plan 6, because both change `body` and the table of ops.

## 3. What the document holds

| What | Where | Saved |
|---|---|---|
| The graph and the groups that it uses | `GraphDef` blocks of the kind `ubertopo.procedural` | Yes, as today |
| Which graph, and which of its outputs | `ubertopo.Generated`: `graph` (a nullable pointer) and `output` (a name, or empty for all that can be drawn) | Yes |
| The bodies and tables that the run made | In memory: the evaluator's cache, and the block while it shows them | No |
| The mesh, the search structures for picking | In memory, one for each different body | No |
| Where the building stands | The object's transform | Yes, as today |

- **Several objects can use one block,** and several blocks can use one graph. Equal graphs share their results through the cache.
- **Two buildings with different sizes** are two small graphs that call the same group with other values. That works today [read: the proof graphs of plan 5]. Values of the inputs on the block itself can be added later without a change of what is saved now.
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
- **`dcc::Generators`** is a C++ class in UberTopo that the host keeps, one for each document. It has the table of ops, the bridge and the evaluator's cache.
- **`generators.update(ctx)`** goes through all blocks of the type and brings them up to date. The host calls it before it evaluates the scene.

**What `update` does for a block:**
1. It compares the versions of the graph and of every group that the last run used. If none has changed, it is done.
2. It translates the graph and runs it.
3. It compares the hash of what is shown with the one from before. Only if that differs does the block get a new version, and only then is the scene told that the block's data changed.

| Event | What happens |
|---|---|
| A graph or a group is edited | The next `update` runs what depends on it |
| An edit that doesn't change the output, such as a moved node | No new version, so the renderer does nothing |
| Undo or redo | The next `update` finds the results in the cache |
| A file is loaded | The block is there and empty. The first `update` runs its graph |
| The graph is deleted | The block shows nothing, and its state is `NoGraph` |
| The translation or the run fails | The block shows nothing. `state` is `Failed`, and `error` names the graph, the node and the reason. It isn't tried again until something changes |
| The block is duplicated | The copy has the same recipe |
| The host never calls `update` | The block is empty, and its state is `NotRun` |

- **`update` writes nothing that is saved or undone.** So it is no command and has no undo step.
- **It returns a list** of the blocks that ran, their times and their errors, for a script and for a render's warnings.
- **Rejected: running the graph inside the block's version function,** when a renderer asks. Those functions may change nothing, the block's bounds would be asked for before it, and an error would have nowhere to go.
- **Rejected: a command "generate".** Agents would forget it and look at an old building.

## 5. What a renderer sees

`ubertopo.Generated` implements `RenderGeometry` and `Spatial`.

- **Which outputs:** a `body`, a table of instances, and with plan 6 an `assembly`. G1 gives a table with one placement [read].
- **One mesh:** each placed body is turned into metres (its coordinates are whole steps of 2⁻¹³ m), then moved by its frame. Mirrored placements turn the winding.
- **Normals** come from the exact coordinates, one for each face, as for the complex.
- **Precision:** positions are `float`s. 1 km from the block's origin that is about 0.06 mm, and at 10 km about 1 mm. Something far away belongs into the object's transform.
- **Face numbers** count through all placed faces. A table in the block leads from a number back to the placement and the face.
- **Materials:**
  - A triangle has the number of its face's material. The block's names are all names that its bodies use, sorted.
  - A placement's column `material` counts for faces without one of their own.
  - The empty name stays, and means "not stated".
- **UVs:** bodies have none yet. The mesh has no `uv`, and textures that need one don't work.
- **Size:** if the mesh would be larger than coredcc allows, the block's state is `Failed` with the numbers.
- **Wires** (plan 6) have no faces and aren't drawn. `update` says how many were left out. They become thin tubes together with the instances.
- **Picking:** faces only. It uses coredcc's `InstanceIndex` over the placements, and one search structure for each different body.
- **Bounds** are those of the placed points, computed when the output changes.

**Later, in the same block: `RenderInstances`.** The host then says when it makes the block type known that its renderer draws instances. The block then gives its placements instead of the one mesh, never both. It needs a plan for drawing instances in forgedcc first. The key of a mesh is made from the body's hash, a version number of the code that makes the mesh, and all settings that change it.

## 6. Selecting a generated face

- **A stored selection** is a reference to `faces["PLACEMENT/FACE"]` of the block, with the persistent ids of both. It survives a new run if the graph makes the same face again, and is "not found" otherwise.
- **A face's properties** can be read: its class (`wall`, `window`), its material, its placement's id and its area.
- **`generated_face_ref(lib, block, version, number)`** gives the reference for a number in a picture. It gives nothing if the block has a newer version.
- **It isn't an address in the graph.** Which node made a face, and changing single faces by hand, belong to the plan for overrides.

## 7. What moves where

**UberTopo**
- `UBERTOPO_COREDCC_TAG` goes to `172d291` or later, for the material numbers. litestl stays where it is [read].
- The table with all ops of buildings is only in test code today [read]. It becomes a function in `shape/`, without coredcc.
- A new kit `ubertopo.procedural` registers the graph kind, the nodes and the block type. A host without generators doesn't load it.
- A function that turns an error of a run into the graph's block and node. The bridge has it for errors of a translation only [inferred].

**forgedcc** (stage 3 here)
- Both submodules move. It links `proc`, `shape` and `dcc/proc` and loads the kit. None of that is done today [read].
- Its document keeps the `Generators`. It calls `update` before each evaluation of the scene: for renders, picking, bounds and the document's summary.
- A failed block becomes a warning of the render.
- Scripts get `updateGenerated(ctx)`, which returns the list of section 4.

**For forge-planner**
- **Nothing is needed in coredcc** as far as I have read.
- The strategy's words "one Transient block" would change to "a block whose output isn't saved", if the owner agrees to question 1.
- For the plan about materials:
  - The names come from `materialNames`, and the empty name means "not stated".
  - Sheets are drawn from one side only. The walls of G1 are single faces with their front outside, so its picture isn't affected. The fences of plan 6 are.
- **The cut view** knows rooms only for the complex of doubles [read]. A cut through a generated building would be filled as if it were solid. forgedcc should warn until it asks this block too. This plan offers the function, with the same result as `render_spaces`.

## 8. Stages

| # | What | Where | Shows |
|---|---|---|---|
| 1 | The new coredcc, the table of ops in `shape/`, the kit with the graph kind | UberTopo | The kind works in a strict host |
| 2 | The block, `Generators`, the mesh with materials, bounds, picking, references to faces, the list of rooms | UberTopo | G1 as a mesh, through coredcc's `GeometryBuffers` |
| 3 | Links, kit, `update` before evaluation, warnings, the script function, a test that makes G1 from a script | forgedcc | **K1's picture,** in one material until forgedcc's plan for several is built |
| later | `RenderInstances`, wires as tubes | both | G2 |

## 9. Tests

- **The mesh against the body:** area, volume and number of triangles for each material, for G1 with 3 and 30 storeys. A mirrored and a turned placement. The size in metres.
- **Events:** each row of the table in section 4, with the number of runs and the version. A version that stays the same after an edit without effect.
- **Undo:** an edit, undo and redo give the first and the second mesh again, without an op that runs.
- **Files:** saved and loaded, the first `update` gives an equal mesh. A host without the kit keeps the block and saves it again unchanged.
- **Errors:** a failing op inside a group is reported with the right graph and node. After a correction the block shows the output again.
- **Random edits** of the building's values, with undo, saving and loading in between. After each, the block equals one from a fresh document.
- **Picking:** the face under a pixel against rays through the triangles. References to faces after another number of storeys.
- **Several blocks** with one graph, several objects with one block, a deleted graph, a group that two graphs share.
- **forgedcc:** the script's picture against the same building made as an ordinary complex.

**Measured:** `update` with nothing changed, for 1 and 100 blocks. The mesh of G1 with 3 and 30 storeys. A building's first picture, and one after a change of a value.

## 10. Claims this plan depends on

| Claim | State |
|---|---|
| A saved block may keep data in memory that isn't in its payload, and get it from outside a command | **Not checked** |
| `invalidateData` outside a command is allowed, and makes no undo step | **Not checked** |
| `InstanceIndex` can be used by a block without `RenderInstances`, with a scale in the matrices | **Not checked** |
| The search structures for `Lattice` work on a frozen body without an editor | [read] for `TessCache`; not checked for `FaceBvh` |
| UberTopo and forgedcc build with coredcc `172d291` | [inferred] from the changes |
| A script can make G1's graph, with its lists | **Not checked** |
| The hash of a run's outputs is there at no extra cost | **Not checked** |
| forgedcc has one place, or few, where the scene is evaluated | **Not checked** |

## 11. Stop rule

Stop, write it down and ask, if a stage needs a change in coredcc or litestl, a change of the rule that nothing outside `dcc/` includes coredcc, or a change of an owner decision; or if an `update` with nothing changed takes over 0.1 ms for a block of G1's size.
