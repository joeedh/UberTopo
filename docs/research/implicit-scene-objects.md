# Implicit models in a document: analysis, scene object, undo, search tree

Written by an agent. The [plan](../plans/2026-12-31-implicit-report.md) follows its recommendations. Where they differ, the plan is newer: it adds an option for partial results after an error, and its times for a graph
run have the ids from the graph.

Research for the owner's four questions, 2026-12-31. UberTopo at `b97b8f2a`, forgedcc at `7d325f9`, coredcc at `75f90cfa`. Paths without a repo are below `source/ubertopo/`.

## Recommendations

| Question | Recommendation |
|---|---|
| Analysis | One set of functions and commands for every solid object, which work on the mesh. What only the program knows goes into the build's own report. |
| Scene object | No new block type. Use `ubertopo.Generated` with a graph of one node, and a command that sets this up. |
| Undo | A step holds the program's text, never the mesh. The mesh is made again or comes from the cache. |
| Search tree | The meshed triangles, behind the object's box in the scene's BVH. A tree of the program can be added later without changing coredcc. |

Two things in the proposal don't work as they are: see "The proposal", ids and report nodes.

## Measurements

Nine programs of the language trial, 4 threads for the mesher, one run each; the table shows four. Other programs were running: repeated runs differed by up to 1.7 times. Code: `scene_tool.cc` and `scene_go.py` in the [plan's data](../plans/2026-12-31-implicit-report-data/README.md).

| | 43,000 triangles | 112,000 | 158,000 | 256,000 |
|---|---|---|---|---|
| Program | h3 | q1 | q2 | o1 |
| Mesh from the program | 0.28 s | 0.96 s | 1.0 s | 1.6 s |
| Body from the mesh | 0.37 s | 0.96 s | 1.5 s | 2.4 s |
| New ids, so that a graph accepts the body | 0.33 s | 0.97 s | 1.5 s | 2.6 s |
| **Whole graph run** | **1.0 s** | **3.2 s** | **4.0 s** | **6.7 s** |
| The same run again, or after undo | < 1 ms | < 1 ms | < 1 ms | < 1 ms |
| Arrays for drawing | 0.04 s | 0.10 s | 0.12 s | 0.21 s |
| Tree for picking | 0.06 s | 0.16 s | 0.15 s | 0.31 s |
| Memory: body / drawing / picking | 15 / 5 / 4 MB | 39 / 13 / 10 MB | 55 / 18 / 14 MB | 88 / 29 / 23 MB |
| Clearance between two copies | 0.04 s | 0.10 s | 0.12 s | 0.24 s |

- The text of a program takes 1.3 to 2.8 KB.
- **The brief's time of 0.5 to 2 s covers only the mesher.** A graph run takes 2 to 6 times as long. The mesher uses 4 threads, the other two steps one.
- Extrapolated: 316,000 triangles take about 8 s.

Rays against the mesh's tree and against the program (an octree down to 4 cells, with a shortened graph in each leaf; samples every half cell, then refined):

| | Mesh | Program |
|---|---|---|
| Making the tree | 0.06 to 0.31 s, after the run above | 0.01 to 0.09 s, one thread, without any mesh |
| Memory of the tree | 4 to 23 MB | 2 to 15 MB |
| One ray, one thread | 0.1 to 0.8 µs | 0.7 to 6 µs |

- Where both hit, the median difference is 0.003 to 0.06 cells, and 99% are within 0.04 to 0.28 cells.
- 0.06% to 0.4% of the hits are more than a cell apart. Up to 1.6% of the hits on the mesh miss the program, nearly all in this direction. Probably outlines; I didn't look.

## 1. Analysis

**What exists**

- **The common input is there already.** `SurfaceSet<C>` is a set of face sides of a complex (`topo/query/shape.h:227`), used with a `Placement`. `clearance()` takes two sets with different number types (`topo/query/clearance.h:95`), so a body can be measured against an ordinary mesh.
- **The commands don't accept generated objects.** `ubertopo.complex.clearance` refuses data that isn't a double complex (`dcc/complex_clearance.h:152`), and thickness uses the same code. Overlaps already has a second command for generated objects (`dcc/proc/generated_overlaps.h:25`).
- **Sections exist in forgedcc, for any drawn object:** `cutAt`, `cutAreas` and `overlaps`, with filled pictures (`docs/rendering/views.md:55-72`). They give areas, but no regions, holes, gaps or wall widths.
- **Agents can call every coredcc command** through `command_run` (`forgedcc/docs/mcp.md:39`).
- **Volume** has a function (`topo/face_volume.h`) but no command.

**Recommendation**

- Write `section` and `measure` (size, volume, area, pieces) as functions on `SurfaceSet` in `topo/query/`, not on `TriangleMesh` in `implicit/report/`.
- Let clearance, thickness, section and measure accept any object that shows a complex or a generated body. The place to change is `resolve_shape` in `dcc/complex_clearance.h`.
- Names: new commands as `ubertopo.object.section` and `ubertopo.object.measure`. The old names stay and accept more.
- Units: metres in world space, as today. Only messages about the program use the program's units.
- Pictures come from forgedcc, not from a second renderer.

**How results are marked**

| Mark | Meaning | Today |
|---|---|---|
| certified | True for the triangles, between `low` and `high` | clearance, thickness |
| sampled | Between samples, something can be missed; gives the spacing | thickness by rays |
| surface error | How far the triangles can be from the intended surface | `gap_known`, but wrong for implicit models |

- **The surface error is missing.** For two copies of an implicit model, clearance reports `low = high` and `gap_known = true` (measured). These numbers hold for the triangles. They don't tell how far the triangles are from the program's surface. An implicit body needs to state an error, such as its cell size. The cell is an estimate: the 99% above isn't a bound.

**What only the program knows**

- Small places that the mesh left out, names that are a guess, a model cut off at its box. These are in `MeshReport` (`implicit/mesh/mesher.h:37`) and belong to the build.
- Whether a box is certainly empty or full, by intervals, at any scale.
- **Not exact distances.** A program's value is often no true distance, so that would need its own search.
- Part names aren't in this list: the body has them as class and material of its faces.
- So a second path isn't worth building now.

**Strongest argument against:** the draft report works on the bare mesh and saves the steps to a body, 0.7 to 5 s. Answer: the functions can share a core that takes plain triangles, so a quick check before the body stays possible.

## 2. Scene object

| | `Generated` and a graph of one node | New block type | Complex with the text in it |
|---|---|---|---|
| Saved | The text, a few KB | The text | Text and mesh, 12 to 70 MB before compression |
| Loading | Builds again, 1 to 7 s a model | The same | Reads the mesh |
| Editing the program | Sets a parameter | Sets a member | Replaces all geometry |
| Hand edits | No; needs a copy as a complex | The same | Yes, and the next build loses them |
| Face references after an edit | Kept where the grid stays the same | The same | The same, if ids are kept |
| ...after a new detail or space | All face ids change; part names stay | The same | The same |
| Program fails | Shows nothing, has the error | We can choose | Old mesh stays, and no longer fits the text |
| Drawing, picking, copies, cut view | Built | To write or to share | Built |
| Use in larger graphs | Yes | No | No |
| New code (estimate) | One op, two commands | Block, file format, update, picking, references | One command, and rules for when text and mesh differ |

- **Recommendation: `Generated`.** It saves only which graph and which output (`dcc/proc/generated_block.h:6`). A new block type would save the same. Its code in `dcc/proc/generated_*` is about 160 KB, and a new type would repeat a part of it.
- **`ubertopo.implicit.new`** takes the text, space, unit and detail, and makes the graph, the block and the object in one undo step. The user doesn't have to see the graph.
- **`ubertopo.implicit.set`** reads the text before it changes anything. That takes 1 to 5 ms, and a typing error is refused with its line, so the old model stays.
- **Each different model needs its own graph block**, as `Generated` has no inputs of its own. Copies of one model share it.
- **`ubertopo.generated.toComplex`** makes an ordinary complex for hand edits. The copy has no link to the program. I found no such command today.

**Strongest argument against:** a model that reads well but fails in the mesher shows nothing. The last good mesh isn't kept, by decision (`docs/procedural-decisions.md`, PD-044). For trial and error with a language model, a type of its own could do better. But the decision can be changed for all generated objects, as PD-044 already foresees.

## 3. Undo

| Action | What the step holds | On undo |
|---|---|---|
| Create | The new blocks: text and settings | They are removed |
| Edit the program, detail or space | Old and new value, a few KB | Value set back; mesh from the cache or built again |
| Make a complex of it | The whole complex | It is removed |
| Edit that complex by hand | The editor's journal of what changed | As for every complex |

- **Meshes are never in a step.** The update makes no undo step and writes nothing that is saved (`dcc/proc/generators.h:79`).
- **The cache holds 512 MB** (`proc/run/cache.h:27`), shared by all graphs: about 35 versions of the smallest model above, 6 of the largest. Within that, undo and redo take under 1 ms plus drawing, 0.04 to 0.2 s. Beyond it, and after loading, they take a full build.
- **If the undo history held meshes,** it would lose old steps sooner. The history has a limit of 256 MB (`coredcc/command/history.h:200`), and drops the oldest steps above it. At 15 to 88 MB a version, 2 to 17 versions would fit (calculated from the sizes of bodies).
- **Redo and replay of records** set the text again and don't mesh. So no command may mesh in its exec. Otherwise each change of a setting of the last command, which runs exec again, would take seconds.
- **During a build nothing else runs.** Updates run on the document's thread, and a change during one is `Busy`. There is no background work (`docs/design/procedural-core.md:49`), and I found no way to stop a run.
- **Recommendation:** don't change this at first. Later, a background build can hand over its result only if the text's hash is still the same. Undo then needs no special case.
- **An edit of a comment builds again**, because the text is the key. The op can keep its body under a hash of the formula instead (`OpCall::keep`).

**Strongest argument against:** undo is sometimes instant and sometimes takes 7 s, and the user can't see why. A later version of the mesher can also give another mesh for an old document. Saving the mesh would avoid both, for the price of large files.

## 4. Search tree

- **The question is smaller than it looks.** coredcc's scene BVH holds one box for each object (`coredcc/scene/scene_bvh.h`). Behind the box, each block answers by its own `Spatial` functions. `Generated` already has a triangle tree there, which is made at the first pick.
- **DEC-023 has the same split.**

| Concern | Better |
|---|---|
| Picking | Mesh: it gives a face with an id, and the time of both is unnoticeable |
| What is seen is what is hit | Mesh: the drawn triangles are the hit ones |
| Rendering | Mesh: forgedcc rasterizes triangles, and its light rays use a tree of them |
| Clearance, overlaps, thickness | Mesh: all of them need triangles |
| Many copies | Equal: both share one tree |
| Determinism | Equal: the evaluator gives the same bits with every compiler |
| Snapping to the true surface | Program, though the gain is mostly under 0.3 cells |
| Time after an edit until something shows | Program: 0.01 to 0.09 s instead of 1 to 7 s |
| Close views, detail below a cell | Program |
| Models too fine to mesh | Program |

- **Recommendation:** put the mesh into the tree. A program's tree would give a second answer to the same question, and about one hit in 240 to 1,600 would be more than a cell away from what the user sees.
- **Later:** the program's tree is a good base for a quick preview while a build runs. That is a view of its own and not a part of the scene's BVH.

**Strongest argument against:** the program's tree is 40 to 190 times faster to make than the body, smaller, and nearer to the truth. If quick trials matter more than analysis, tracing the program would be the better core. 200,000 rays take about 0.1 to 1.2 s on one thread.

## The proposal

- **Right:** plain functions first, with thin nodes and commands over them.
- **Ids.** A run accepts only ids from `OpCall::make_id()` (`proc/run/op_call.h:36`), but `body_of_mesh()` derives its own (`shape/implicit/implicit_body.cc:17`). My test op was refused with "the op gave an id that it neither got nor made". Renaming all ids afterwards worked and is the third row of the first table. Better: `body_of_mesh()` asks the caller for each id.
- **`body.report` and `body.section` as nodes.** `Generators` keeps only outputs that can be drawn (`dcc/proc/generators.cc:186-226`), so a document has nothing to read text or numbers from. Make them commands first. A section that gives a profile for further modelling is a useful node, but another feature.
- **Warnings.** An op can give values or fail (`op_call.h:119`), so the mesher's warnings on a successful build would be lost. Simplest way: the node has a second output `report`, and `Generators` also keeps texts and numbers. The cache then needs no change.
- **The name `ubertopo.complex.implicit`** would mislead, because the result should not be a complex.
- **`implicit/report/`** would be a second analysis layer, and its pictures a second renderer.

## How the answers depend on each other

- Choosing `Generated` (2) decides undo (3), and requires that analysis accepts generated objects (1).
- The tree (4) depends on none of them.
- Keeping the last good mesh takes the same work as building in the background. Both show a mesh that is older than the text.

## Smallest first step

1. `body_of_mesh()` takes its ids from the caller.
2. The op `body.implicit` with the outputs `body` and `report`, tested without coredcc.
3. `Generators` keeps texts and numbers, so that the report can be read.
4. `ubertopo.implicit.new` and `ubertopo.implicit.set`.
5. Clearance and thickness accept generated objects.

Then `section` and `measure`. None of this rules out a block type, a program's tree or background builds.

## For the owner

1. **May a document stand still for 1 to 7 s** during a build, or is background work needed from the start?
2. **Should a failed build keep showing the last good mesh?** This would change PD-044.
3. **Are hand edits wanted,** if they cut the link to the program?
4. **Is a tool outside forgedcc wanted,** with pictures of its own, for agents that have no document?
5. **May saved files hold only the text,** so that a later mesher can give another mesh?

## Verified, inferred, not checked

- **Measured:** all numbers in the two tables of measurements, the refusal because of ids, the clearance result.
- **Read in the code or docs:** every statement with a file name.
- **Inferred:** sizes of saved complexes (from the uncompressed streams of the nine bodies), versions in the cache and the history, the amount of new code, what a replay of records does.
- **Not checked:** a run inside a real document or in forgedcc, loading times, the journal's size for a complex, memory during a build, thickness on the new bodies, programs with fewer than 43,000 or more than 256,000 triangles, a tree of the program with closer samples.
