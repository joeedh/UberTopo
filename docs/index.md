# Docs Index

Index of everything under `docs/`. Update this file whenever a doc is added, moved, renamed or removed (see `CLAUDE.md`). Research documents are listed in [research/index.md](research/index.md).

## Top level

| Doc | Description |
|---|---|
| [requirements.md](requirements.md) | Project requirements |
| [decisions.md](decisions.md) | Project decision log, DEC-001 onward, and open questions |
| [procedural-decisions.md](procedural-decisions.md) | The owner's decisions on the procedural systems (PD-001 to PD-042), from 2026-12-20 |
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

- [procedural-core.md](design/procedural-core.md) — **Draft v0.4** (DEC-025, DEC-027): the procedural core's requirements, persistent IDs, one IR, node groups, feedback cycles, determinism tiers, what is built of them; open items OI-PC-3 and -8

- [procedural-code-layout.md](design/procedural-code-layout.md) — Which folder of `proc/` and `shape/` has what, and what a body is

- [procedural-ir-text.md](design/procedural-ir-text.md) — The text of a procedural graph as `proc/` reads and writes it: the graph text, the values text, lists, grids, literals, types, switches, what is checked, limits, hashes, and the promise to read old texts

- [procedural-placements.md](design/procedural-placements.md) — Frames, prototypes with connectors, and placements: the agreed columns, mirroring, what each `place.*` op does and refuses, the reader for hosts, and what a type with shared parts tells the cache

- [procedural-buildings.md](design/procedural-buildings.md) — How to make a building with a graph: the order of the nodes, and what can go wrong when users change the inputs

- [procedural-barriers.md](design/procedural-barriers.md) — How to make a fence, a noise wall and a power line with a graph: the order of the nodes, when to join parts and when to place them, what a group should give, and what can go wrong when users change the inputs

- [procedural-terrain.md](design/procedural-terrain.md) — Ground and roads: a complete example, all numbers, what is refused, rough ground, limits, costs
- [procedural-level-ground.md](design/procedural-level-ground.md) — Level ground under buildings and drives, and fences on the ground: order of the steps, all numbers, errors, costs

- [procedural-vegetation.md](design/procedural-vegetation.md) — How to make a wood or a hedge with a graph: the order of the nodes, what each number changes, recipes for denser woods, young trees and more species, why a plant is missing, the numbers of the stand, limits, times

- [procedural-generated-block.md](design/procedural-generated-block.md) — Guide for hosts that show what a graph makes: which kits to load, `Generators`, when to call `update`, the states and members of the block, picking, references to faces, spaces for a cut, commands, old documents

- [procedural-generators.md](design/procedural-generators.md) — **Draft** (PD-003 to PD-008 accepted): the minimum set of five generators, risks, questions for the owner. Its other sections, in `design/procedural-generators/`:
  - [nodes.md](design/procedural-generators/nodes.md) — The helper nodes by stage (stages 0 to 4 are built, stage 5 is a proposal), and each generator's path through them
  - [assemblies.md](design/procedural-generators/assemblies.md) — Onshape and SolidWorks compared, connectors and mates, what is built of the minimum version and what plan 9 adds
  - [houdini.md](design/procedural-generators/houdini.md) — What to take from Houdini, and what not

### UV generation

- [uv.md](design/uv.md) — The UV system as built (DEC-026): pipeline, stages and solver, determinism, measurements, accepted limits

### Requests from host projects

- [host-requests.md](design/host-requests.md) — What forgedcc and coredcc have asked UberTopo for that isn't built

## Plans (`plans/`)

Plans must be pressure-tested by a fresh-context agent before implementation.

- [procedural-tasklist.md](plans/procedural-tasklist.md) — Master tasklist for the procedural systems: the eleven plans, in order, with what each covers and needs; what plans 3 to 8 found for the next ones; later tasks and open questions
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
- [2026-12-26-wires-as-copies.md](plans/2026-12-26-wires-as-copies.md) — Wires of generated power lines, drawn as copies of thin tubes (**draft 2**, built and merged): the tube, what wires share, clicks, costs, what changes in forgedcc, questions for the owner. With the [pressure test](plans/2026-12-26-wires-as-copies/pressure-test.md) and the [outcome](plans/2026-12-26-wires-as-copies/outcome.md) of both stages: faults put in on purpose, times
- [2026-12-26-bodies-as-copies.md](plans/2026-12-26-bodies-as-copies.md) — Poles, posts and other repeated bodies of generated objects, drawn as copies (**draft 4**, after three pressure tests, **approved**, built): what it gains on both renderers, which bodies, the cut view, the graph's time for wires, stages, questions for the owner
  - [pressure-test.md](plans/2026-12-26-bodies-as-copies/pressure-test.md) — The 14 findings on draft 1, what held, new times for many small bodies and for cuts, and what wasn't checked
  - [wires-kept-test.md](plans/2026-12-26-bodies-as-copies/wires-kept-test.md) — A pressure test of keeping wires between runs (section 7, stage 2), by reading: where to keep them, the key, what forgets them, memory, tests and experiments
  - [wires-kept-outcome.md](plans/2026-12-26-bodies-as-copies/wires-kept-outcome.md) — Stage 2 as built: values that ops keep in the evaluator's cache, times before and after, faults put in on purpose, what wasn't checked
  - [list-test.md](plans/2026-12-26-bodies-as-copies/list-test.md) — A test of stages 3 and 4 before they are built: clicks on listed bodies tried with a prototype, 13 findings, costs, the order of commits, faults that the planned tests miss
  - [list-outcome.md](plans/2026-12-26-bodies-as-copies/list-outcome.md) — Stage 3 as built: the setting that makes repeated bodies copies, what differs from the plan, times with it on and off, faults put in on purpose, and what forgedcc has to do for stage 4
  - [forgedcc-test.md](plans/2026-12-26-bodies-as-copies/forgedcc-test.md) — A test of stage 4 with a prototype: times on both renderers against the stop rule, 12 findings, what held, and every place in forgedcc that takes a copy for a wire
- [2026-12-27-vegetation-stand.md](plans/2026-12-27-vegetation-stand.md) — Procedural plan 8 (**built and merged**): trees and shrubs scattered over ground as copies, with a size for each, and numbers of the stand for simulations; faster tables of 100,000 rows; why a moved road needs no ranged cache keys
  - [ops.md](plans/2026-12-27-vegetation-stand/ops.md) — The size of an instance, and each new op: points, noise, spacing, distances, sums and layers
  - [proof.md](plans/2026-12-27-vegetation-stand/proof.md) — The two graphs, the thirteen checks, tests, pictures and measurements
  - [pressure-test.md](plans/2026-12-27-vegetation-stand/pressure-test.md) — The 15 findings on draft 1, which claims held, the main graph node by node, measurements, and what wasn't checked
- [2026-12-27-vegetation-stand-outcome.md](plans/2026-12-27-vegetation-stand-outcome.md) — The outcome of plan 8: what was built, times against the goals, what differs from the plan, what is open, with a file for each stage
  - [stage-1-ids.md](plans/2026-12-27-vegetation-stand-outcome/stage-1-ids.md) — Lists of ids that keep their order, times before and after, memory, and the faults that the tests found
  - [stage-2-graphs.md](plans/2026-12-27-vegetation-stand-outcome/stage-2-graphs.md) — Both graphs as text, what changed in the ops, what is awkward
  - [stage-3-size.md](plans/2026-12-27-vegetation-stand-outcome/stage-3-size.md) — A size for each instance in the ops, and what drawing and joining needed for it
  - [stage-4-size-shown.md](plans/2026-12-27-vegetation-stand-outcome/stage-4-size-shown.md) — That size in areas, thicknesses, picking and `body.realize`, the limits, what it does to curved faces, and times
  - [stage-5-points.md](plans/2026-12-27-vegetation-stand-outcome/stage-5-points.md) — Points on a fixed grid, noise, random numbers and turns: how the noise is spread, which ops run again after a change, times, and faults
  - [stage-6-spacing.md](plans/2026-12-27-vegetation-stand-outcome/stage-6-spacing.md) — Room between plants: how the search works, inputs that could take long, how far a change reaches, numbers, times and memory of the stand, and what takes the time outside the ops
  - [stage-6b-books.md](plans/2026-12-27-vegetation-stand-outcome/stage-6b-books.md) — Less bookkeeping of ids for values from groups: how pairs are collected, times before and after, and why books aren't shared
  - [stage-7-queries.md](plans/2026-12-27-vegetation-stand-outcome/stage-7-queries.md) — Points in an area, distances, and how far a plant is from a road with its slopes: what exactly is measured, how many plants each mask takes, times, and faults
  - [stage-8-record.md](plans/2026-12-27-vegetation-stand-outcome/stage-8-record.md) — The stand as numbers: stems, heights, crowns and leaf area for both tiles, what a forester would doubt, how the sums are made, times, and faults
  - [stage-9-proof.md](plans/2026-12-27-vegetation-stand-outcome/stage-9-proof.md) — The thirteen checks of the whole stand and which test has each, all times against the goals, where the time outside the ops and in a block's update goes, and what would make it shorter
  - [stage-9b-updates.md](plans/2026-12-27-vegetation-stand-outcome/stage-9b-updates.md) — Faster updates of a block: which triangles are kept, for how long and how much memory they take, roads fitted on several threads, times before and after, and faults
  - [stage-10-end.md](plans/2026-12-27-vegetation-stand-outcome/stage-10-end.md) — The guide, the kept text and how many plants it needs, a review of the whole branch, what is left as it is
- [2026-12-28-small-site.md](plans/2026-12-28-small-site.md) — Procedural plan 9 (**draft 2**, pressure-tested, approved, being built): a fenced compound with buildings from a table, a gate that opens, a camera mast, copied lamps, level ground, a drive and planting; decisions, stages, limits, questions for the owner
  - [ops.md](plans/2026-12-28-small-site/ops.md) — A group that runs for each row, joints, copies of an assembly, level ground, lines on the ground, and what is put off
  - [graph.md](plans/2026-12-28-small-site/graph.md) — The compound as text, with its values, as the prototype ran it
  - [proof.md](plans/2026-12-28-small-site/proof.md) — What was tried, times, also of a document's blocks, faults found, and the checks
  - [poses.md](plans/2026-12-28-small-site/poses.md) — Joint values for each copy of an assembly: columns of the frames, the list `poses`, rules, errors, and what the prototype showed
  - [pressure-test.md](plans/2026-12-28-small-site/pressure-test.md) — The twelve claims, nine findings (the drive's bed under buildings, cliffs, crowns in the mast, narrow joints), the document side with coredcc, and what nobody has tested
- [2026-12-28-small-site-outcome.md](plans/2026-12-28-small-site-outcome.md) — The outcome of plan 9 so far: what is built, times, what differs from the plan
  - [stage-1-rows.md](plans/2026-12-28-small-site-outcome/stage-1-rows.md) — A group for each row of a table: checks, errors, times for 3 to 300 buildings, and faults
  - [stage-2-ground.md](plans/2026-12-28-small-site-outcome/stage-2-ground.md) — Level ground and lines on it: checks, times, and faults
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
- [2026-12-25-terrain-and-road.md](plans/2026-12-25-terrain-and-road.md) — Procedural plan 7, a terrain tile with a road (G3) (**built**, merged, [outcome](plans/2026-12-25-terrain-and-road-outcome.md) with a file for each stage), [ops.md](plans/2026-12-25-terrain-and-road/ops.md), [proof.md](plans/2026-12-25-terrain-and-road/proof.md), [pressure-test.md](plans/2026-12-25-terrain-and-road/pressure-test.md)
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
- [2026-12-27-bent-faces.md](plans/2026-12-27-bent-faces.md) — Bending, twisting or smoothing a mesh that already exists (approved; **stages 1 to 3 of 4 built**: the tolerance, the refusal of holes in bent faces, and `ubertopo.complex.triangulate` with the option `split` of `setPositions`, [outcome](plans/2026-12-27-bent-faces/outcome-stage-2.md)): a command that splits faces into triangles, a tolerance for faces that are flat except for rounding, and a command for bands (stage 3, the plan below). With the pressure tests of [draft 1](plans/2026-12-27-bent-faces/pressure-test.md) and [draft 2](plans/2026-12-27-bent-faces/pressure-test-2.md), and the [measurements](plans/2026-12-27-bent-faces/measurements.md)
- [2026-12-27-mesh-bands.md](plans/2026-12-27-mesh-bands.md) — A command that cuts a finished mesh into bands, so that it has corners where it should bend (approved; **the command `ubertopo.complex.cutBands` is built**, [outcome](plans/2026-12-27-mesh-bands/outcome-stage-2.md) with times and limits): how a caller says where the cuts go, special cases, rounding, keys, speed. With the [pressure test](plans/2026-12-27-mesh-bands/pressure-test.md) of draft 1
- [2026-12-27-turned-cuts.md](plans/2026-12-27-turned-cuts.md) — Cutting the faces of a turned mesh about as fast as before the turn (**built**): the cycles round the pieces are sorted once, after all cuts. With its pressure test and times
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
- [research/README.md](research/README.md) — **Start here.** What the research says about the requirements, the architecture that follows from it, open questions
