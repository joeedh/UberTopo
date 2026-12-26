# Docs Index

Index of everything under `docs/`. Update this file whenever a doc is added, moved, renamed or removed (see `CLAUDE.md`).

## Top level

| Doc | Description |
|---|---|
| [requirements.md](requirements.md) | Project requirements |
| [decisions.md](decisions.md) | Project decision log, DEC-001 onward, and open questions |
| [procedural-decisions.md](procedural-decisions.md) | The owner's decisions on the procedural systems (PD-001 to PD-037), from 2026-12-20 |
| [building.md](building.md) | Building and testing: CMake presets, test tiers, the local check, CI, when a phase is done |
| [plugins.md](plugins.md) | C++ plugins that use UberTopo (`dcc/`): an example of a command, what is validated and what isn't, the build handler |
| [debugging.md](debugging.md) | Running debugging guide: how to add an entry, and every entry title by topic file (UV entries are in debugging-uv.md) |
| [debugging/shell-and-git.md](debugging/shell-and-git.md) | Debugging: Shell, scripts, git and the workstation |
| [debugging/build.md](debugging/build.md) | Debugging: Build and toolchain |
| [debugging/testing.md](debugging/testing.md) | Debugging: Tests and mutation checks |
| [debugging/memory.md](debugging/memory.md) | Debugging: Memory, lifetimes and sanitizers |
| [debugging/numerics.md](debugging/numerics.md) | Debugging: Numerics, curves and surfaces |
| [debugging/topology.md](debugging/topology.md) | Debugging: Topology, attributes and editing |
| [debugging/spatial.md](debugging/spatial.md) | Debugging: Spatial queries and derived caches |
| [debugging/dcc.md](debugging/dcc.md) | Debugging: coredcc integration (dcc/) |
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
- [spatial-queries.md](design/spatial-queries.md) — The face BVH: box tree, treelets, updates, exact `T(f)` leaf blocks, `FaceQuery` (crossings, `locate`, hits, spans, blocking), measurements
- [complex-spatial.md](design/complex-spatial.md) — A complex as coredcc `Spatial`: pick, box select and nearest queries by row, exact culling against cached boxes, touch semantics for region select, and when the face BVH is searched instead of a scan
- [numerics-foundations.md](design/numerics-foundations.md) — litestl's numerics foundations as used by UberTopo: wide ints, exact and adaptive predicates, hash128, Philox RNG and deterministic reduce: rationale, predicate domains, rejected alternatives, test design and measurements

### Procedural core

- [procedural-core.md](design/procedural-core.md) — **Draft v0.4** (DEC-025, DEC-027): the procedural core's requirements, persistent IDs, one IR, node groups, feedback cycles, determinism tiers, what is built of them; open items OI-PC-3, -7, -8

- [procedural-ir-text.md](design/procedural-ir-text.md) — The text of a procedural graph as `proc/` reads and writes it: the graph text, the values text, lists, grids, literals, types, switches, what is checked, limits, hashes, and the promise to read old texts

- [procedural-placements.md](design/procedural-placements.md) — Frames, prototypes with connectors, and placements: the agreed columns, mirroring, what each `place.*` op does and refuses, the reader for hosts, and what a type with shared parts tells the cache

- [procedural-buildings.md](design/procedural-buildings.md) — How to make a building with a graph: the order of the nodes, and what can go wrong when users change the inputs

- [procedural-barriers.md](design/procedural-barriers.md) — How to make a fence, a noise wall and a power line with a graph: the order of the nodes, when to join parts and when to place them, what a group should give, and what can go wrong when users change the inputs

- [procedural-terrain.md](design/procedural-terrain.md) — Ground from a grid of heights: nodes, block, commands, costs

- [procedural-generated-block.md](design/procedural-generated-block.md) — Guide for hosts that show what a graph makes: which kits to load, `Generators`, when to call `update`, the states and members of the block, picking, references to faces, spaces for a cut, commands, old documents

- [procedural-generators.md](design/procedural-generators.md) — **Draft** (PD-003 to PD-008 accepted): the minimum set of five generators, risks, questions for the owner. Its other sections, in `design/procedural-generators/`:
  - [nodes.md](design/procedural-generators/nodes.md) — The helper nodes by stage (stages 0 to 2 are built, the rest are proposals), and each generator's path through them
  - [assemblies.md](design/procedural-generators/assemblies.md) — Onshape and SolidWorks compared, connectors and mates, what is built of the minimum version and what plan 9 adds
  - [houdini.md](design/procedural-generators/houdini.md) — What to take from Houdini, and what not

### UV generation

- [uv.md](design/uv.md) — The UV system as built (DEC-026): pipeline, stages and solver, determinism, measurements, accepted limits

### Requests from host projects

- [host-requests.md](design/host-requests.md) — What forgedcc and coredcc have asked UberTopo for that isn't built

## Plans (`plans/`)

Plans must be pressure-tested by a fresh-context agent before implementation.

- [procedural-tasklist.md](plans/procedural-tasklist.md) — Master tasklist for the procedural systems: the eleven plans, in order, with what each covers and needs; what plans 3 to 6 found for the next ones; later tasks and open questions
- [2026-12-23-bridge-spike.md](plans/2026-12-23-bridge-spike.md) — Procedural plan 2, the bridge spike (**done**): a coredcc `GraphDef` to IR text to a result, run again without coredcc; id rules for groups
- [2026-12-23-bridge-spike-outcome.md](plans/2026-12-23-bridge-spike-outcome.md) — What the bridge spike showed: answers, what goes to plans 3 to 7, what is for the owner. The reports, in `plans/2026-12-23-bridge-spike-outcome/`:
  - [stages-1-2-text-and-bridge.md](plans/2026-12-23-bridge-spike-outcome/stages-1-2-text-and-bridge.md) — The text of a graph, a first bridge, and what editing does to a feedback pair
  - [stage-3-evaluator.md](plans/2026-12-23-bridge-spike-outcome/stage-3-evaluator.md) — The evaluator, the id rule against a reference, and what each part of the rule is for
  - [stage-4-geometry.md](plans/2026-12-23-bridge-spike-outcome/stage-4-geometry.md) — The fence run from text without coredcc, and renaming a body against making it
  - [stage-5-bridge.md](plans/2026-12-23-bridge-spike-outcome/stage-5-bridge.md) — The bridge that keeps what an edit didn't change, and random edits
  - [stage-6-proof.md](plans/2026-12-23-bridge-spike-outcome/stage-6-proof.md) — Runs A, B and C, the tests for each question, times, and why extruding a box takes 2 ms
  - [stage-6-generators.md](plans/2026-12-23-bridge-spike-outcome/stage-6-generators.md) — Generators G2 and G3 as graphs, and where they had to be bent
- [2026-12-23-evaluator-core-outcome.md](plans/2026-12-23-evaluator-core-outcome.md) — Plan 3 for a reader who doesn't know it: what the evaluator can and can't do, and the open points of all stages. The reports, in `plans/2026-12-23-evaluator-core-outcome/`, each with differences from the plan, measurements, and what wasn't tested:
  - [stage-1-lists.md](plans/2026-12-23-evaluator-core-outcome/stage-1-lists.md) — Lists of records in `proc/`
  - [stage-2-lists-in-the-bridge.md](plans/2026-12-23-evaluator-core-outcome/stage-2-lists-in-the-bridge.md) — Lists as parameters in a document, stored values that don't fit, G2 and G3 with lists
  - [stage-3-grids.md](plans/2026-12-23-evaluator-core-outcome/stage-3-grids.md) — Grids of samples, data sources, the file form
  - [stage-4-grids-in-the-bridge.md](plans/2026-12-23-evaluator-core-outcome/stage-4-grids-in-the-bridge.md) — Grids as blocks in a document, stamps, G3's terrain
  - [stage-5-switch-and-tiers.md](plans/2026-12-23-evaluator-core-outcome/stage-5-switch-and-tiers.md) — `switch`, exact ops and strict runs, several runs at once
  - [stage-6-cache.md](plans/2026-12-23-evaluator-core-outcome/stage-6-cache.md) — The cache's limit, `max_bytes`, estimates against measured sizes, times
  - [stage-7-collections.md](plans/2026-12-23-evaluator-core-outcome/stage-7-collections.md) — Collections, columns and their ops, draw keys, what was read to call them exact, times with 100,000 rows
  - [stage-8-proof.md](plans/2026-12-23-evaluator-core-outcome/stage-8-proof.md) — The facade graph with and without coredcc, its times with 4 and 1,000 walls, a profile of runs with 100,000 rows, and remedies
- [2026-12-23-evaluator-core.md](plans/2026-12-23-evaluator-core.md) — Procedural plan 3, the evaluator core (**done**, merged 2026-12-24): goal, stages, risks, results of the pressure test, questions for the owner and forge-planner. The design, in `plans/2026-12-23-evaluator-core/`:
  - [lists.md](plans/2026-12-23-evaluator-core/lists.md) — Lists of records as parameters: keys and places, the values text, the bridge, payload types
  - [grids.md](plans/2026-12-23-evaluator-core/grids.md) — Grids of samples inside and outside the text, data sources, stamps
  - [collections.md](plans/2026-12-23-evaluator-core/collections.md) — Collections, columns, draw keys for `random.pick`, the stage 0 ops, column types and errors
  - [runner.md](plans/2026-12-23-evaluator-core/runner.md) — `switch`, determinism tiers, the cache's limits with measured sizes, threads, ids inside groups, compatibility
  - [proof.md](plans/2026-12-23-evaluator-core/proof.md) — The graph that the last stage builds, node by node with types
  - [tests.md](plans/2026-12-23-evaluator-core/tests.md) — The tests by stage, and the failures that draft 1's tests would have missed
- [2026-12-24-barriers-and-power-lines.md](plans/2026-12-24-barriers-and-power-lines.md) — Procedural plan 6, barriers and power lines (G2) (**built**, merged): stations along a path, sweeps, turned shapes, wires, joining placed parts into one body; decisions, what was tried, risks, claims, questions for the owner. By topic, in `plans/2026-12-24-barriers-and-power-lines/`:
  - [ops.md](plans/2026-12-24-barriers-and-power-lines/ops.md) — Every op with inputs, outputs, ids and errors
  - [proof.md](plans/2026-12-24-barriers-and-power-lines/proof.md) — The proof graphs, what they have to show, the tests, the measurements
  - [pressure-test.md](plans/2026-12-24-barriers-and-power-lines/pressure-test.md) — The 10 findings on draft 1, and what changed for each
- [2026-12-24-barriers-and-power-lines-outcome.md](plans/2026-12-24-barriers-and-power-lines-outcome.md) — The outcome of plan 6: what is built, the proofs, times, what later plans need. By stage, in `plans/2026-12-24-barriers-and-power-lines-outcome/`:
  - [stage-1-paths.md](plans/2026-12-24-barriers-and-power-lines-outcome/stage-1-paths.md) — The type `curve`, `curve.polyline`, `curve.stations`: how rounding is kept out of the number of stations, tests, times
  - [stage-2-shapes.md](plans/2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md) — `section.make`, `sweep`, `revolve`, `shape.mirror`, `body.set_columns`: what each refuses and why, random tests against the full check, times
  - [stage-3-wires.md](plans/2026-12-24-barriers-and-power-lines-outcome/stage-3-wires.md) — Wires in a body, `wire.span`, `build_regions` without faces: what wires share, how exact their ends are, times on flat and uneven ground
  - [stage-4-joining.md](plans/2026-12-24-barriers-and-power-lines-outcome/stage-4-joining.md) — The type `assembly`, `body.realize`: which parts are joined and which copied, ids, regions, how validity is checked, random tests, times
  - [stage-5-proof.md](plans/2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md) — The three proof graphs, P1 to P9, where each test is, what replaced the guessed G2, what we might regret about the ops, times
- [2026-12-24-generated-output.md](plans/2026-12-24-generated-output.md) — A block that shows a graph's output in a document, for the strategy's milestone K1 (draft 2, **approved**, being built): what is saved, who runs the graph, what a renderer sees, stages, questions for the owner. With the [pressure test](plans/2026-12-24-generated-output/pressure-test.md)
- [2026-12-24-generated-output-outcome.md](plans/2026-12-24-generated-output-outcome.md) — Its outcome so far. Stage 1: the kit `ubertopo.procedural` and one table with all ops. Stage 2: the block `ubertopo.Generated`, `Generators`, picking, kept documents. Stage 4: references to faces, spaces for a cut
- [2026-12-24-simple-building-outcome.md](plans/2026-12-24-simple-building-outcome.md) — The outcome of plan 5: what is built, what differs from the plan, the proofs, the times, what isn't tested, and what is left for later plans. By stage, in `plans/2026-12-24-simple-building-outcome/`:
  - [stage-1-outlines.md](plans/2026-12-24-simple-building-outcome/stage-1-outlines.md) — Small ops on tables, `layout.grid`, outlines
  - [stage-2-bodies.md](plans/2026-12-24-simple-building-outcome/stage-2-bodies.md) — The types `shape` and `body`, `extrude`, `body.finish`
  - [stage-3-openings.md](plans/2026-12-24-simple-building-outcome/stage-3-openings.md) — `face.openings`, random buildings against the full check, the share of ids
  - [stage-4-roofs.md](plans/2026-12-24-simple-building-outcome/stage-4-roofs.md) — `roof.pitched`
  - [stage-5-proof.md](plans/2026-12-24-simple-building-outcome/stage-5-proof.md) — The proof graphs, P1 to P8, times, old texts
- [2026-12-24-simple-building.md](plans/2026-12-24-simple-building.md) — Procedural plan 5, the simple building (G1) (**done**, merged 2026-12-24): decisions, what was tried, stages, risks, claims, questions for the owner. By topic, in `plans/2026-12-24-simple-building/`:
  - [shape.md](plans/2026-12-24-simple-building/shape.md) — The types `shape` and `body`: points, faces and spaces as tables, ids, draw keys, names of classes and materials
  - [ops.md](plans/2026-12-24-simple-building/ops.md) — Every op with inputs, outputs, checks and errors
  - [proof.md](plans/2026-12-24-simple-building/proof.md) — The proof graphs, what they have to show, the other tests, the measurements
  - [pressure-test.md](plans/2026-12-24-simple-building/pressure-test.md) — The 11 findings on draft 1, and what changed for each
- [2026-12-24-placement-record-outcome.md](plans/2026-12-24-placement-record-outcome.md) — The outcome of plan 4: a summary, each stage with its differences from the plan and its measurements, what CI has tested, what is open
- [2026-12-24-placement-record.md](plans/2026-12-24-placement-record.md) — Procedural plan 4, the placement record (**done**, merged 2026-12-24): instances, prototypes with named connectors, frames; decisions, stages, risks, claims, the owner's answers. The design, in `plans/2026-12-24-placement-record/`:
  - [record.md](plans/2026-12-24-placement-record/record.md) — The columns of a placement, parents, moving, turning and copying, the reader for hosts, refs, ids, draw keys, mirroring, room for joints
  - [frames.md](plans/2026-12-24-placement-record/frames.md) — Position and turn with exact quarter turns, attaching parts, frames against a body's grid and how shifts are rounded
  - [prototypes.md](plans/2026-12-24-placement-record/prototypes.md) — Prototypes, connectors, ids inside them, depths, the cache's count of parts, saved states
  - [ops.md](plans/2026-12-24-placement-record/ops.md) — Every op with inputs, outputs, ids, draw keys and errors; graphs for strings of parts, wires and random turns; what changes in G2
  - [proof.md](plans/2026-12-24-placement-record/proof.md) — The graph of poles, arms and insulators that the last stage builds, with the numbers it has to give
  - [tests.md](plans/2026-12-24-placement-record/tests.md) — The tests by stage with the failure each one catches, and the measurements
  - [host.md](plans/2026-12-24-placement-record/host.md) — For forge-planner: what a list of instances needs from render-geometry, picking, socket types
  - [pressure-test.md](plans/2026-12-24-placement-record/pressure-test.md) — The findings of the two checks (14 on draft 1, 8 on draft 2), and what changed for each
- [2026-12-25-terrain-and-road.md](plans/2026-12-25-terrain-and-road.md) — Procedural plan 7, a terrain tile with a road (G3) (**being built**, [outcome](plans/2026-12-25-terrain-and-road-outcome.md) so far), with [ops.md](plans/2026-12-25-terrain-and-road/ops.md), [proof.md](plans/2026-12-25-terrain-and-road/proof.md) and [pressure-test.md](plans/2026-12-25-terrain-and-road/pressure-test.md), the findings on draft 1
- [2026-11-23-region-maintenance.md](plans/2026-11-23-region-maintenance.md) — Cheaper region rebuilds (OI-P3-1): Stage A **implemented** (2.6–3× faster `build_regions`); Stage B replaced by the incremental-regions plan
- [2026-11-24-incremental-regions.md](plans/2026-11-24-incremental-regions.md) — Incremental region maintenance (Stage B, v2): **W0, W1, W4 implemented**; W2, W3, W5 **deferred**
- [2026-11-25-boolean-repair.md](plans/2026-11-25-boolean-repair.md) — S7 of exact Booleans: repair after rounding by arranging the rounded faces again, with winding numbers per label
- [2026-11-25-exact-booleans.md](plans/2026-11-25-exact-booleans.md) — P5: exact Booleans on `Lattice` from a stored CSG tree (v3): **S1–S4, S6, S7 implemented**; S5 not started
- [2026-11-29-delegated-undo.md](plans/2026-11-29-delegated-undo.md) — Delegated undo (**draft v3**): `Editor<C>` transactions as coredcc commands, the `EditCommand<C>` adapter, a model oracle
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

- [research/README.md](research/README.md) — **Start here.** Synthesis across all research tracks: answers to the requirements questions (2- vs 3-manifold, holes, attributes, curves, queries), the convergent architecture, cross-track disagreements, consolidated open questions, next steps.

- [research/sculptcore-brep-reference.md](research/sculptcore-brep-reference.md) — Sculptcore's SoA mesh B-rep as a reference: what carries over, what must change, what to add

- [research/uv-unwrapping.md](research/uv-unwrapping.md) — UV unwrapping: parameterization methods (Tutte, LSCM, ABF++, ARAP, SLIM, BFF), quality metrics, charting, packing, UDIM and lightmap conventions, with sources

- [research/instance-transform-models.md](research/instance-transform-models.md) — Survey: what Maya, 3ds Max, Houdini, Fusion 360, SolidWorks, Onshape and USD store for the transform of an instance (pivots, scale, mirroring, order), and what that suggests for the placement record
- [research/surface-intersection.md](research/surface-intersection.md) — Research, not scheduled: certified surface–surface intersection and a proposed curve kind; OI-SSI-1 to -5
- [research/point-set-relaxation.md](research/point-set-relaxation.md) — Survey, not scheduled: dart throwing and particle relaxation for blue or green noise on surfaces; OI-PS-1 to -5
- [research/uv-xl-factorization.md](research/uv-xl-factorization.md) — Factorizing very large UV charts (W9b step 1): measurements and the supernodal LDLᵀ design, since built

### B-rep topology (`research/brep-topology/`)

- [README.md](research/brep-topology/README.md) — B-rep topology data structures — research
- [01-survey-classical.md](research/brep-topology/01-survey-classical.md) — 01 — Survey: classical B-rep topology structures (literature)
- [02-survey-systems.md](research/brep-topology/02-survey-systems.md) — 02 — Survey: topology in industrial kernels and open libraries
- [03-faces-with-holes.md](research/brep-topology/03-faces-with-holes.md) — 03 — Faces with holes (inner loops)
- [04-surface-vs-volumetric.md](research/brep-topology/04-surface-vs-volumetric.md) — 04 — Is a 2-manifold enough? Surfaces vs. volumetric cell complexes
- [05-invariants-operators-validity.md](research/brep-topology/05-invariants-operators-validity.md) — 05 — Topological invariants, Euler operators, validity, robust editing
- [06-memory-layout-performance.md](research/brep-topology/06-memory-layout-performance.md) — 06 — Memory layout, performance, parallelism, persistence, and naming
- [07-geometry-embedding.md](research/brep-topology/07-geometry-embedding.md) — 07 — Embedding geometry in topology
- [08-critique-and-recommendation.md](research/brep-topology/08-critique-and-recommendation.md) — 08 — Critique of existing designs, and the recommended UberTopo topology

### CAD kernels, representations & robustness (`research/cad-kernels/`)

- [README.md](research/cad-kernels/README.md) — CAD kernels, geometric representations and numerical robustness
- [booleans-and-operations.md](research/cad-kernels/booleans-and-operations.md) — Modelling operations: Booleans, offsets, fillets, sweeps, intersection, trimming
- [clearance-and-thickness.md](research/cad-kernels/clearance-and-thickness.md) — What CAD tools report for clearance, interference and wall thickness; rolling ball against ray; why thickness needs no FEM; algorithms to re-implement
- [kernel-survey.md](research/cad-kernels/kernel-survey.md) — Survey and critique of geometry kernels
- [recommendations.md](research/cad-kernels/recommendations.md) — Recommendations: representation, robustness, borrow vs build
- [representations.md](research/cad-kernels/representations.md) — Geometric representations for multi-LOD environment modelling
- [robustness-and-exact-arithmetic.md](research/cad-kernels/robustness-and-exact-arithmetic.md) — Robustness: tolerances, exact arithmetic and large coordinates
- [tessellation-lod.md](research/cad-kernels/tessellation-lod.md) — Tessellation and multi-LOD output

### Curves & surfaces (`research/curves/`)

- [README.md](research/curves/README.md) — Curves and Surfaces for Procedural Environment Modelling — Research Index
- [clothoids-and-spirals.md](research/curves/clothoids-and-spirals.md) — Clothoids, Spirals and Curvature-Defined Curves
- [curve-library-design.md](research/curves/curve-library-design.md) — Curve Library Design for UberTopo (proposal)
- [numerical-evaluation.md](research/curves/numerical-evaluation.md) — Numerical Evaluation of Curvature-Defined (Transcendental) Curves
- [road-alignment-standards.md](research/curves/road-alignment-standards.md) — Road and Rail Alignment Geometry and Interchange Standards
- [space-curves-and-frames.md](research/curves/space-curves-and-frames.md) — Space Curves and Moving Frames
- [spline-approximation-and-offsets.md](research/curves/spline-approximation-and-offsets.md) — Polynomial Approximation of Transcendental Curves, and Offsets
- [surfaces-from-curves.md](research/curves/surfaces-from-curves.md) — Surfaces Built from Curves, and Curve/Surface Data in the B-rep

### Procedural modeling systems (`research/procedural-systems/`)

- [README.md](research/procedural-systems/README.md) — Procedural modeling systems: research overview
- [academic-foundations.md](research/procedural-systems/academic-foundations.md) — Academic foundations of procedural modeling
- [critique-and-recommendations.md](research/procedural-systems/critique-and-recommendations.md) — Critique of existing procedural systems and recommended architecture for UberTopo
- [determinism-and-identity.md](research/procedural-systems/determinism-and-identity.md) — Determinism, seeded randomness, stable identity and overrides
- [evaluation-engine-design.md](research/procedural-systems/evaluation-engine-design.md) — Evaluation engine design for procedural modeling
- [large-world-and-lod.md](research/procedural-systems/large-world-and-lod.md) — Large worlds, partitioned generation and multi-LOD semantics
- [survey-dcc-and-engine-systems.md](research/procedural-systems/survey-dcc-and-engine-systems.md) — Survey: general-purpose procedural systems (DCC tools and game engines)
- [survey-domain-and-game-systems.md](research/procedural-systems/survey-domain-and-game-systems.md) — Survey: domain-specific generators and game world generation

### Environment generation (`research/environment-generation/`)

- [README.md](research/environment-generation/README.md) — Environment generation research
- [buildings.md](research/environment-generation/buildings.md) — Building generation: massing, roofs, facades, openings, typologies
- [infrastructure.md](research/environment-generation/infrastructure.md) — Physical infrastructure
- [interiors.md](research/environment-generation/interiors.md) — Interiors and floor plans
- [ml-generation.md](research/environment-generation/ml-generation.md) — ML-based environment generation (state as of late 2026): a skeptical review
- [learned-tile-generation.md](research/environment-generation/learned-tile-generation.md) — Evaluation of a learned multi-pass tile generator; recommends learned semantic refinement
- [bidirectional-multiscale-generation.md](research/environment-generation/bidirectional-multiscale-generation.md) — Architecture proposal: multiscale diffusion over semantic fields with extensible procedural generators
- [real-world-data-sources.md](research/environment-generation/real-world-data-sources.md) — Real-world data ingestion and procedural fill-in
- [road-networks.md](research/environment-generation/road-networks.md) — Road networks, junctions, rail, and transport structures
- [sensing-properties-and-lod.md](research/environment-generation/sensing-properties-and-lod.md) — Cross-cutting: LOD ladders and sensing-relevant properties
- [terrain.md](research/environment-generation/terrain.md) — Terrain generation
- [urban-layout.md](research/environment-generation/urban-layout.md) — City layout, land use, blocks and parcels
- [vegetation-and-biomes.md](research/environment-generation/vegetation-and-biomes.md) — Vegetation and biomes
- [water.md](research/environment-generation/water.md) — Water: rivers, lakes, wetlands, coasts, canals, bathymetry

### Attributes, queries & large-world data (`research/attributes-and-queries/`)

- [README.md](research/attributes-and-queries/README.md) — Attributes, Geometry Queries and Large-World Data Management
- [attribute-propagation.md](research/attributes-and-queries/attribute-propagation.md) — Attribute Propagation Through Topology Edits
- [attribute-systems-survey.md](research/attributes-and-queries/attribute-systems-survey.md) — Attribute Systems: A Survey of Existing Designs
- [embedded-geometry-attributes.md](research/attributes-and-queries/embedded-geometry-attributes.md) — Embedding Curves and Surfaces as Attribute Data
- [large-world-coordinates-and-tiling.md](research/attributes-and-queries/large-world-coordinates-and-tiling.md) — Large-World Coordinates, Precision, Tiling and Streaming
- [lod-and-simplification.md](research/attributes-and-queries/lod-and-simplification.md) — Level of Detail, HLOD and Semantics-Preserving Simplification
- [query-types-and-api.md](research/attributes-and-queries/query-types-and-api.md) — Geometry Query Types and a Unified Query API
- [recommendations.md](research/attributes-and-queries/recommendations.md) — Recommendations: Attribute System and Query Architecture for UberTopo
- [spatial-acceleration-structures.md](research/attributes-and-queries/spatial-acceleration-structures.md) — Spatial Acceleration Structures

### Simulation requirements (drone defense) (`research/simulation-requirements/`)

- [README.md](research/simulation-requirements/README.md) — Simulation Requirements Research
- [acoustic-drone-localization.md](research/simulation-requirements/acoustic-drone-localization.md) — Acoustic Drone Detection and Localization: Simulation Chain Requirements
- [eo-ir-camera-simulation.md](research/simulation-requirements/eo-ir-camera-simulation.md) — EO/IR Camera Simulation: What the Environment Model Must Supply
- [outdoor-acoustics.md](research/simulation-requirements/outdoor-acoustics.md) — Outdoor and Urban Acoustic Propagation: What the Simulations Need
- [requirements-matrix.md](research/simulation-requirements/requirements-matrix.md) — Derived Requirements Matrix
- [rf-propagation.md](research/simulation-requirements/rf-propagation.md) — RF Sensing and Propagation: Radar, RF Detection, GNSS
- [simulators-and-engines.md](research/simulation-requirements/simulators-and-engines.md) — Simulators, Engines and Interchange Formats
- [validation-and-variation.md](research/simulation-requirements/validation-and-variation.md) — Validation, Uncertainty Quantification and Scenario Variation
- [vulnerability-surveys.md](research/simulation-requirements/vulnerability-surveys.md) — Site Vulnerability Surveys and Drone-Swarm Simulation

### Physical simulation of assemblies (`research/physical-simulation/`)

- [README.md](research/physical-simulation/README.md) — Physical simulation of CAD assemblies, including printed parts
- [assembly-fem.md](research/physical-simulation/assembly-fem.md) — Finite element analysis of CAD assemblies
- [calibration.md](research/physical-simulation/calibration.md) — Calibrating simulations of CAD assemblies with printed parts
- [drones.md](research/physical-simulation/drones.md) — Structural and physical simulation of drones
- [fdm-parts.md](research/physical-simulation/fdm-parts.md) — Predicting how FDM parts behave, from the slicer's toolpath
- [material-point-method.md](research/physical-simulation/material-point-method.md) — Is the material point method good enough for physical answers?
- [mpm-experiment.md](research/physical-simulation/mpm-experiment.md) — Testing a small MPM program against flows with known answers
- [rocket-engines.md](research/physical-simulation/rocket-engines.md) — Commercial liquid rocket engines: what simulation does, and what we could support
- [solvers-and-integration.md](research/physical-simulation/solvers-and-integration.md) — Solvers, and how simulation could fit into UberTopo
