# Docs Index

Index of everything under `docs/`. Update this file whenever a doc is added, moved, renamed or removed (see `CLAUDE.md`). Research documents are listed in [research/index.md](research/index.md).

## Top level

| Doc | Description |
|---|---|
| [requirements.md](requirements.md) | Project requirements |
| [decisions.md](decisions.md) | Project decision log, DEC-001 onward, and open questions |
| [procedural-decisions.md](procedural-decisions.md) | The owner's decisions on the procedural systems, from 2026-12-20: PD-001 to PD-049 |
| [procedural-decisions/from-pd-050.md](procedural-decisions/from-pd-050.md) | The same from PD-050 on. New decisions go here |
| [building.md](building.md) | Building and testing: CMake presets, test tiers, the local check, CI, when a phase is done |
| [implicit-language.md](implicit-language.md) | The modeling language for implicit surfaces: a manual for whoever writes a model, usually a language model |
| [plugins.md](plugins.md) | C++ plugins that use UberTopo (`dcc/`): an example of a command, where nodes of procedural graphs are explained, what is validated and what isn't, the build handler |
| [debugging.md](debugging.md) | Running debugging guide: how to add an entry, and every entry title by topic file (UV entries are in debugging-uv.md) |
| [debugging/shell-and-git.md](debugging/shell-and-git.md) | Debugging: Shell, scripts, git and the workstation |
| [debugging/build.md](debugging/build.md) | Debugging: Build and toolchain |
| [debugging/testing.md](debugging/testing.md) | Debugging: Tests and mutation checks |
| [debugging/memory.md](debugging/memory.md) | Debugging: Memory, lifetimes and sanitizers |
| [debugging/numerics.md](debugging/numerics.md) | Debugging: Numerics, curves and surfaces |
| [debugging/topology.md](debugging/topology.md) | Debugging: Topology, attributes and editing |
| [debugging/spatial.md](debugging/spatial.md) | Debugging: Spatial queries and derived caches |
| [debugging/dcc.md](debugging/dcc.md) | Debugging: coredcc integration (dcc/) |
| [debugging/implicit.md](debugging/implicit.md) | Debugging: Implicit surfaces |
| [debugging-uv.md](debugging-uv.md) | The debugging guide's UV generation half: every entry title by topic file |
| [debugging/uv-tools.md](debugging/uv-tools.md) | Debugging: UV tests, uvlab and Blender |
| [debugging/uv-solvers.md](debugging/uv-solvers.md) | Debugging: UV solvers |
| [debugging/uv-charts.md](debugging/uv-charts.md) | Debugging: UV charts and packing |
| [uvlab.md](uvlab.md) | The UV runner `ut_uvlab`: running it, options and output, baselines, Blender's stored unwraps, the .blend meshes |
| [index.md](index.md) | This index |

## Design (`design/`)

### Core data model (`design/core-data-model/`) — draft v0.2

- [README.md](design/core-data-model/README.md) — Overview, ten core rules, open issues
- [01-cell-complex.md](design/core-data-model/01-cell-complex.md) — Entities, topology columns, faces with holes, radial order and wedge rule, inclusions, shells/regions, primitives, validation, editable/frozen
- [02-coordinates-and-predicates.md](design/core-data-model/02-coordinates-and-predicates.md) — Coord concepts and traits, instantiations (double/float/Lattice/plane-based option), predicates, tile frames, conversions
- [03-attributes.md](design/core-data-model/03-attributes.md) — Open attribute system: paged COW storage, column interface, registry, domains, propagation, schemas
- [04-identity-versions-journal.md](design/core-data-model/04-identity-versions-journal.md) — Indices, handles, persistent IDs, keyed RNG, snapshots, journal, compaction, determinism contract
- [05-geometry-pools.md](design/core-data-model/05-geometry-pools.md) — GeomRef, geometry pools, layered exact/approximation geometry, initial curve and surface kinds
- [06-modules-litestl-and-phasing.md](design/core-data-model/06-modules-litestl-and-phasing.md) — Source layout, litestl work list, phases P0–P5
- [08-booleans.md](design/core-data-model/08-booleans.md) — Exact Booleans (`csg/`): the CSG tree, contracts, names, limits
- [07-topology-api.md](design/core-data-model/07-topology-api.md) — Realised `geom/`, `ident/`, `topo/` API (P2), with editing (P3a, P3b), curves (P4a) and surfaces (P4b) in §13–§17

### Spatial queries

- [nurbs-surfaces.md](design/nurbs-surfaces.md) — **Draft v0.1**, not reviewed: B-spline and analytic surfaces, parametric faces, `ssi3` intersection edges, tolerant edges; OI-NS-1 to -7
- [blends.md](design/blends.md) — **Draft v0.2**, not reviewed: chamfers and fillets stored as their own surface kinds (NURBS only on request), editable feature records, material settings, every corner case, what the kernel needs first; OQ-2
- [chamfer-commands.md](design/chamfer-commands.md) — Chamfers in a tool: `ubertopo.complex.chamfer` and the query `chamferCorners`, with an example that shows a corner's shapes and drags the distance, and what to look out for
- [spatial-queries.md](design/spatial-queries.md) — The face BVH: box tree, treelets, updates, exact `T(f)` leaf blocks, `FaceQuery` (crossings, `locate`, hits, spans, blocking), measurements
- [complex-spatial.md](design/complex-spatial.md) — A complex as coredcc `Spatial`: pick, box select and nearest queries by row, exact culling against cached boxes, touch semantics for region select, and when the face BVH is searched instead of a scan
- [numerics-foundations.md](design/numerics-foundations.md) — litestl's numerics foundations as used by UberTopo: wide ints, exact and adaptive predicates, hash128, Philox RNG and deterministic reduce: rationale, predicate domains, rejected alternatives, test design and measurements

### Implicit surfaces

- [implicit-surfaces.md](design/implicit-surfaces.md) — **Draft v0.4**, not reviewed, the reader, the evaluator and the mesher are built: shapes written by LLMs as short programs that return a distance (a small subset of Python, tested in the experiment), bounds for skipping empty space, meshing to a `body` with sharp edges, what each build reports, `measure`; the first stage is a speed test, which passed (owner, 2026-12-30)

### Procedural core

- [procedural-core.md](design/procedural-core.md) — **Draft v0.4** (DEC-025, DEC-027): the procedural core's requirements, persistent IDs, one IR, node groups, feedback cycles, determinism tiers, what is built of them; open items OI-PC-3 and -8

- [procedural-code-layout.md](design/procedural-code-layout.md) — Which folder of `proc/` and `shape/` has what, and what a body is

- [procedural-ir-text.md](design/procedural-ir-text.md) — The text of a procedural graph as `proc/` reads and writes it: the graph text, the values text, lists, grids, literals, types, switches, what is checked, limits, hashes, and the promise to read old texts
- [procedural-migrations.md](design/procedural-migrations.md) — How to change an op, an enum or a list so that saved documents still load: versions, steps, former names, what happens at load, what the tests find and what they can't
- [procedural-plugin-ops.md](design/procedural-plugin-ops.md) — Nodes that C++ plugins add to procedural graphs (`dcc/plugin_nodes.h`), and how they come, change and go while documents are open: names, errors, the internal functions, warnings about values without a place, the revision of the table, builds in the cache's keys, what hosts that run graphs have to do

- [procedural-placements.md](design/procedural-placements.md) — Frames, prototypes with connectors, and placements: the agreed columns, mirroring, what each `place.*` op does and refuses, the reader for hosts, and what a type with shared parts tells the cache
- [procedural-assembly-copies.md](design/procedural-assembly-copies.md) — Copies of a finished assembly with `assembly.place`, each with its own pose: masts and gates as examples, wires between the copies, putting two tables together with `merge`, the whole line as one object with `assembly.merge`, joined bodies, the way back to a copy, errors, times

- [procedural-buildings.md](design/procedural-buildings.md) — How to make a building with a graph: the order of the nodes, twisting a shape with `shape.twist`, bending one with `shape.bend`, and what can go wrong when users change the inputs

- [procedural-barriers.md](design/procedural-barriers.md) — How to make a fence, a noise wall, a crash barrier along a road and a power line with a graph: the order of the nodes, when to join parts and when to place them, what a group should give, and what can go wrong when users change the inputs

- [procedural-terrain.md](design/procedural-terrain.md) — Ground and roads: a complete example, all numbers, what is refused, rough ground, limits, costs
- [procedural-road-gaps.md](design/procedural-road-gaps.md) — Stretches that are left out of a road, such as for a bridge: gaps that the graph finds at rivers and lakes (`water.crossings`, `curve.raise`), a table of gaps, heights over a valley, the walls and faces that come out, what is refused, and how an op asks a corridor for its gaps and its cross section
- [procedural-bridges.md](design/procedural-bridges.md) — Bridges over the gaps of a road: a complete example with a deck, piers and railings (`corridor.deck`, `corridor.supports`, `corridor.edge`), all inputs, what is refused, what isn't checked
- [procedural-culverts.md](design/procedural-culverts.md) — Tunnels for brooks through the dam of a road (`corridor.culvert`): how to make one, a bridge and a culvert in one road, the example `bridge_and_culvert`, the head walls, what is refused, limits
- [procedural-drive-joins-road.md](design/procedural-drive-joins-road.md) — A drive that joins the road: a wider lane, the piece that closes the gap and the ground below it. Order of the steps, all numbers, errors, steep roads, samples that are far apart
- [procedural-water.md](design/procedural-water.md) — Lakes and rivers: an example with a lake, a river, a road on a dam and trees, the order of the steps, all inputs, what is refused and what to do, how exact it is, limits, costs
- [procedural-level-ground.md](design/procedural-level-ground.md) — Level ground under buildings and drives, fences on the ground, and roads that keep away from it: order of the steps, all numbers, errors, costs

- [procedural-vegetation.md](design/procedural-vegetation.md) — How to make a wood or a hedge with a graph: the order of the nodes, what each number changes, recipes for denser woods, young trees and more species, why a plant is missing, the numbers of the stand, limits, times

- [procedural-sites.md](design/procedural-sites.md) — How to make a site with buildings, a fence, a gate, masts, lamps and a drive: the order of the steps and why, recipes, what each number changes, messages and their cures, what isn't reported, limits, times

- [procedural-generated-block.md](design/procedural-generated-block.md) — Guide for hosts that show what a graph makes: which kits to load, `Generators`, when to call `update`, the states and members of the block, picking, references to faces, spaces for a cut, commands, parts that stand in each other, old documents

- [procedural-generators.md](design/procedural-generators.md) — **Draft** (PD-003 to PD-008 accepted): the minimum set of five generators, risks, questions for the owner. Its other sections, in `design/procedural-generators/`:
  - [nodes.md](design/procedural-generators/nodes.md) — The helper nodes by stage (stages 0 to 5 are built, except for a few that are named there)
  - [order.md](design/procedural-generators/order.md) — Each generator's path through the nodes, and what that changed
  - [assemblies.md](design/procedural-generators/assemblies.md) — Onshape and SolidWorks compared, connectors and mates, what is built of the minimum version, and what waits
  - [houdini.md](design/procedural-generators/houdini.md) — What to take from Houdini, and what not

### UV generation

- [uv.md](design/uv.md) — The UV system as built (DEC-026): pipeline, stages and solver, determinism, measurements, accepted limits

### Requests from host projects

- [host-requests.md](design/host-requests.md) — What forgedcc and coredcc have asked UberTopo for that isn't built

## Plans (`plans/`)

Plans must be pressure-tested by a fresh-context agent before implementation.

- [procedural-index.md](plans/procedural-index.md) — **All documents of the procedural plans** (plans 2 to 9, generated output, wires and bodies as copies), with their outcomes
- [procedural-tasklist.md](plans/procedural-tasklist.md) — Master tasklist for the procedural systems: the eleven plans, in order, with what each covers and needs; what plans 3 to 9 found for the next ones; later tasks and open questions
- [2026-11-23-region-maintenance.md](plans/2026-11-23-region-maintenance.md) — Cheaper region rebuilds (OI-P3-1): Stage A **implemented** (2.6–3× faster `build_regions`); Stage B replaced by the incremental-regions plan
- [2026-11-24-incremental-regions.md](plans/2026-11-24-incremental-regions.md) — Incremental region maintenance (Stage B, v2): **W0, W1, W4 implemented**; W2, W3, W5 **deferred**
- [2026-11-25-boolean-repair.md](plans/2026-11-25-boolean-repair.md) — S7 of exact Booleans: repair after rounding by arranging the rounded faces again, with winding numbers per label
- [2026-11-25-exact-booleans.md](plans/2026-11-25-exact-booleans.md) — P5: exact Booleans on `Lattice` from a stored CSG tree (v3): **S1–S4, S6, S7 implemented**; S5 not started
- [2026-11-29-delegated-undo.md](plans/2026-11-29-delegated-undo.md) — Delegated undo (**draft v3**): `Editor<C>` transactions as coredcc commands, the `EditCommand<C>` adapter, a model oracle
- [2026-12-29-implicit-experiment.md](plans/2026-12-29-implicit-experiment.md) — Experiment (**ended after the second pilot**): whether named parts and analysis tools help LLMs model with implicit surfaces; conditions, tasks, judge, the rule for deciding
- [2026-12-29-implicit-experiment-outcome.md](plans/2026-12-29-implicit-experiment-outcome.md) — Its outcome: Opus 5.6 met 259 of 260 targets in all conditions; code looked better than named parts; writers want numbers; recommendation for the design; tasks, manuals, results, the design of named parts that was tested ([design-named-parts.md](plans/2026-12-29-implicit-experiment-data/design-named-parts.md)) and three prototype files in `2026-12-29-implicit-experiment-data/`
- [2026-12-30-implicit-speed-test.md](plans/2026-12-30-implicit-speed-test.md) — Speed test (**done, all limits hold**): whether bounds can skip empty space in the programs that LLMs wrote as distance functions; no surface skipped, work grows about 4 times when the cell is halved
- [2026-12-30-implicit-evaluator.md](plans/2026-12-30-implicit-evaluator.md) — Evaluator for implicit surfaces in C++ (**done**): values, intervals and shortened graphs for distance functions, checks, and the timing part of the speed test: at most 0.57 s on 4 threads where 10 s were allowed
- [2026-12-30-implicit-mesher-comparison.md](plans/2026-12-30-implicit-mesher-comparison.md) — Comparison of two meshers for implicit surfaces (**done, confirmed by the owner**): manifold dual contouring is chosen over Manson and Schaefer: closer to the surface and fewer places spoiled by rounding, but crossings need a repair step
- [2026-12-30-implicit-mesher.md](plans/2026-12-30-implicit-mesher.md) — Mesher for implicit surfaces in C++ (**done**): from a graph to a closed `body` by manifold dual contouring, exact repair of the rounded mesh by small local changes, pieces and hollows, names and materials, a warning for things that are too small, limits, tests
- [2026-12-31-implicit-reader.md](plans/2026-12-31-implicit-reader.md) — Reader for implicit surfaces (**done**): from a program's text in a small subset of Python to the graph that the evaluator and the mesher take, with three new operations, names and materials, `curve`, `revolve` and `around`, error messages, limits, tests
- [2026-12-31-implicit-language-trial.md](plans/2026-12-31-implicit-language-trial.md) — Trial of the language for implicit surfaces (**done**): 12 tasks for three language models with only the manual and two tools. 127 of 128 targets met; the language is ready for the graph node, `around` is untested; list of corrections, all made except the first one: jagged edges from the mesher
- [2026-12-31-implicit-edges.md](plans/2026-12-31-implicit-edges.md) — Plan for clean sharp edges from the implicit mesher (**built**): better diagonals, and vertices may leave their cells and go back where the repair fails; measurements before and after
- [2026-12-31-implicit-report.md](plans/2026-12-31-implicit-report.md) — Plan for implicit surfaces in graphs, commands and documents (**reviewed; the node, the commands and the report are built**): the node `body.implicit`, commands, its report, partial results after an error, and sections and measurements for every solid object
- [2026-12-31-implicit-report-data/README.md](plans/2026-12-31-implicit-report-data/README.md) — The throwaway scripts behind its measurements
- [2026-12-31-implicit-reader-data/README.md](plans/2026-12-31-implicit-reader-data/README.md) — The scripts that make the reader's test data from real Python and the prototype, and where Python, the prototype and the plan differ
- [2026-12-03-complex-region.md](plans/2026-12-03-complex-region.md) — SP3 of the complex Spatial (**v2, implemented**): `elementsInRegion`, so box select finds complex elements
- [2026-12-03-complex-serialize.md](plans/2026-12-03-complex-serialize.md) — Saving complexes (**v2, S1 and S2 implemented**): `serialize`/`deserialize` with read limits and a memory budget
- [2026-11-30-datapath-undo.md](plans/2026-11-30-datapath-undo.md) — Datapath writes into complexes (**v3, D0–D6 implemented, D7 deferred**): member undo modes, `set`, `drag`, undo groups, lost-history handling
- [2026-12-02-uv-generation.md](plans/2026-12-02-uv-generation.md) — UV generation (**v3**, phases 1 and 2 built through W8, phase 3 through W20): layouts, charting, solvers, packing; expectation table in §8.3
- [2026-12-03-uv-phase3.md](plans/2026-12-03-uv-phase3.md) — UV generation phase 3 work items (**plan v3, accepted; W8b–W19 built and merged, W20 built**)
- [2026-12-16-tests-on-a-shared-library.md](plans/2026-12-16-tests-on-a-shared-library.md) — Tests link one export-all DLL on Windows (`UT_TESTS_SHARED`) to cut build size (**built**, v2)
- [2026-12-20-uv-commands.md](plans/2026-12-20-uv-commands.md) — UV layout commands for forgedcc (**v2, stage 1 built**): `unwrap` as one undo step, `pack()` limits; stage 2 is an outline
- [2026-12-20-b3-render-geometry.md](plans/2026-12-20-b3-render-geometry.md) — B3's first half (**v2, approved; stage 1 built, `changes` not**): a complex as a source of coredcc's `RenderGeometry`, with face references
- [2026-12-21-dcc-edit-validation.md](plans/2026-12-21-dcc-edit-validation.md) — Edits through a coredcc block check only what they touched, and `complex_block` checks the block's type
- [2026-12-22-script-geometry.md](plans/2026-12-22-script-geometry.md) — Pointer to forgedcc's plan for complexes from TS scripts, with UberTopo's stages (**approved**)
- [2026-12-22-clearance-overlap-thickness.md](plans/2026-12-22-clearance-overlap-thickness.md) — Clearance, wall thickness and overlap queries for forgedcc (**v4, stages 1 and 2 built**); its stage 3 is the next plan
- [2026-12-24-overlap.md](plans/2026-12-24-overlap.md) — Which objects run into each other (**built**): `ubertopo.complex.overlaps`, by a ball that fits inside both
- [2026-12-24-open-edges-add-face.md](plans/2026-12-24-open-edges-add-face.md) — Open edges in `validate`, and `ubertopo.complex.addFace` to close them (**built**)
- [2026-12-27-bent-faces.md](plans/2026-12-27-bent-faces.md) — Bending, twisting or smoothing a mesh that already exists (approved; **stages 1 to 3 of 4 built**: the tolerance, the refusal of holes in bent faces, and `ubertopo.complex.triangulate` with the option `split` of `setPositions`, [outcome](plans/2026-12-27-bent-faces/outcome-stage-2.md)): a command that splits faces into triangles, a tolerance for faces that are flat except for rounding, and a command for bands (stage 3, the plan below). With the pressure tests of [draft 1](plans/2026-12-27-bent-faces/pressure-test.md) and [draft 2](plans/2026-12-27-bent-faces/pressure-test-2.md), and the [measurements](plans/2026-12-27-bent-faces/measurements.md)
- [2026-12-27-mesh-bands.md](plans/2026-12-27-mesh-bands.md) — A command that cuts a finished mesh into bands, so that it has corners where it should bend (approved; **the command `ubertopo.complex.cutBands` is built**, [outcome](plans/2026-12-27-mesh-bands/outcome-stage-2.md) with times and limits): how a caller says where the cuts go, special cases, rounding, keys, speed. With the [pressure test](plans/2026-12-27-mesh-bands/pressure-test.md) of draft 1
- [2026-12-27-turned-cuts.md](plans/2026-12-27-turned-cuts.md) — Cutting the faces of a turned mesh about as fast as before the turn (**built**): the cycles round the pieces are sorted once, after all cuts. With its pressure test and times
- [2026-12-30-chamfers.md](plans/2026-12-30-chamfers.md) — Chamfers with every corner case (**draft 2**, pressure-tested once, **approved**, stage 1, the corner solver, stage 2, the operator, stage 3, the corner styles and remaining corners, and stage 4, the command and the query, built): corners as a ring of planes and the rule for joining it, the `flat` style, the edit and what the editor lacks, values and materials, editable records, stages and tests
- [2026-12-30-chamfers/stage-2.md](plans/2026-12-30-chamfers/stage-2.md) — Stage 2 of the chamfers: what the operator `ops::chamfer` does, which face chamfers follow and how they get UVs and materials, what differs from the plan, tests, deliberate mistakes, times, and what isn't covered
- [2026-12-30-chamfers/remaining-corners.md](plans/2026-12-30-chamfers/remaining-corners.md) — The corners that chamfers refused after stage 2 (reviewed, **built**): edges in one line and divided faces, open sheets, several fans at one vertex, with rules, results of a prototype, build steps and tests
- [2026-12-30-chamfers/remaining-corners-as-built.md](plans/2026-12-30-chamfers/remaining-corners-as-built.md) — What is built of that plan, step by step: right points on the lattice, edges in one line in the solver and in the operator, corners at the rim of an open sheet, and several fans at one vertex, with what differs from the plan and what the next step has to know
- [2026-12-30-chamfers/remaining-corners-evidence.md](plans/2026-12-30-chamfers/remaining-corners-evidence.md) — Test bodies and numbers behind that plan's review: two errors on master that put lattice chamfers off their plane, straight rims, close dividing edges, comparisons of old and new results and of open and closed bodies, deliberate mistakes
- [2026-12-30-chamfers/corner-styles.md](plans/2026-12-30-chamfers/corner-styles.md) — The styles of a chamfer corner (approved, reviewed, **steps 1 to 3 of 4 built**): a flat patch by default where convex and concave edges meet, `point` and `square` as options, with rules, API and tests
- [2026-12-30-chamfers/corner-styles-as-built.md](plans/2026-12-30-chamfers/corner-styles-as-built.md) — What is built of the corner styles, the solver, the operator, and the values and materials of patches: changes, measurements, limits and tests
- [2026-12-30-chamfers/corner-styles-evidence.md](plans/2026-12-30-chamfers/corner-styles-evidence.md) — The measurements and the pressure test behind the corner styles
- [2026-12-30-chamfers/stage-4.md](plans/2026-12-30-chamfers/stage-4.md) — Plan for the command `ubertopo.complex.chamfer` and the query `ubertopo.complex.chamferCorners` (**draft 2**, reviewed, **built**): inputs, outputs, refusals, planning without editing, seams in UV layouts, dragging a distance, build steps, tests, and questions for the owner
- [2026-12-30-chamfers/stage-4-as-built.md](plans/2026-12-30-chamfers/stage-4-as-built.md) — What is built of that plan: `ops::chamfer_corners()` and what refusals name, the command `ubertopo.complex.chamfer` with UV seams, and the query `ubertopo.complex.chamferCorners`, with what differs from the plan, results, times on large meshes, and tests
- [2026-12-30-chamfers/stage-4-islands.md](plans/2026-12-30-chamfers/stage-4-islands.md) — What is built of step 4a of that plan: `uv::keep_islands()`, which marks seams so that the islands of a UV layout stay apart after a chamfer, with what differs from the plan, results on random bodies, times, tests, and how to use it after a chamfer
- [2026-12-30-chamfers/stage-4-evidence.md](plans/2026-12-30-chamfers/stage-4-evidence.md) — The measurements behind that plan and its review: seam rules on random bodies, the scale for distances that are too long, what refusals name, times on large meshes, a prototype of the command, and building the dcc tests
- [2026-12-28-faster-set-positions.md](plans/2026-12-28-faster-set-positions.md) — Why `ubertopo.complex.setPositions` takes seconds on a large mesh, and how to make it faster (**built**): the check for crossing faces, with measurements. [Stage 3](plans/2026-12-28-faster-set-positions/stage-3-tree.md) is a tree that the check builds when half of the mesh moves: the rule, where it pays and where it doesn't, times
- [2026-12-28-crossing-sheets.md](plans/2026-12-28-crossing-sheets.md) — Sheets that cross each other on purpose, such as leaf cards and cloth (**approved**, pressure-tested, **stages 1 to 4 of 5 built**): what relies on faces not crossing, a mark on faces that allows it, what each operation does, speed. [Stage 1](plans/2026-12-28-crossing-sheets/stage-1-regions.md): a sheet that touches a fin inside a solid no longer stops the regions from being built. [Stage 2](plans/2026-12-28-crossing-sheets/stage-2-rule.md): the mark, the rule in both validators, who may not rely on "valid" any more, tests and times. [Stage 3](plans/2026-12-28-crossing-sheets/stage-3-commands.md): `ubertopo.complex.setCrossing`, the option `crossing` of `make` and `addFace`, what a refusal says, and the crossings that `validate` lists. [Stage 4](plans/2026-12-28-crossing-sheets/stage-4-speed.md): search trees of their own for faces that may cross, so that dense leaves are checked as fast as a mesh without crossings, with times. [Warning of `make`](plans/2026-12-28-crossing-sheets/make-warning.md): `make` names the first faces that cross; its limits, texts and times
- [2026-12-23-complex-feedback-commands.md](plans/2026-12-23-complex-feedback-commands.md) — Answers that agents can act on (**built**): thickness and clearance say when there is no value, and new read-only commands `validate` and `contentHash`
- [2026-12-23-face-grid-levels.md](plans/2026-12-23-face-grid-levels.md) — The editor's `FaceGrid` with levels of cells, so that a large face takes at most 64 cells per triangle (**built**)
- [2026-12-21-tess-cache-small.md](plans/2026-12-21-tess-cache-small.md) — Smaller first pages in `TessCache`, and smaller keys, so that a box takes under 4 KiB in place of 84 (under 16 once edited, in place of 119), asked for by forgedcc (**built**)
- [2026-12-26-printed-bracket-fem.md](plans/2026-12-26-printed-bracket-fem.md) — Step 1 of the simulation report (**draft 2, reviewed, set aside, not approved**): one bracket from UberTopo through Gmsh and CalculiX and back, with loads and supports on named faces, a finer grid for small parts, and checks that stop a wrong answer
  - [resume.md](plans/2026-12-26-printed-bracket-fem/resume.md) — For taking it up again: questions for the owner, how to repeat the trial, input and output formats, numbers to compare with
- [2026-12-20-ci-test-budget.md](plans/2026-12-20-ci-test-budget.md) — CI budget (**v2, implemented**): push jobs within 4 minutes; `long` and `san_slow` tests move to a full tier
- [2026-12-16-tests-on-a-shared-library-sizes.csv](plans/2026-12-16-tests-on-a-shared-library-sizes.csv) — The plan's measurements: `.exe` and `.pdb` sizes of every test, benchmark and tool, static and shared
- [2026-12-02-uv-generation-built.md](plans/2026-12-02-uv-generation-built.md) — UV generation's built notes for phases 1 and 2 (W0–W8)
- [2026-12-03-uv-phase3-built.md](plans/2026-12-03-uv-phase3-built.md) — UV generation's built notes for phase 3 (W8b–W19), with benchmark tables and the mutation run
- [2026-11-18-p3b-editing.md](plans/2026-11-18-p3b-editing.md) — P3b editing (**implemented**, v3; notes in §11): generation floor, region IDs, filtered validation, imprint, holes, weld

## Research (`research/`)

- [research/index.md](research/index.md) — The index of all research documents
- [research/README.md](research/README.md) — Start with this page. It reports what the research found about the requirements, proposes an architecture and lists the open questions
