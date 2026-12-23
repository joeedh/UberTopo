# Docs Index

Index of everything under `docs/`. Update this file whenever a doc is added, moved, renamed or removed (see `CLAUDE.md`).

## Top level

| Doc | Description |
|---|---|
| [requirements.md](requirements.md) | Project requirements |
| [decisions.md](decisions.md) | Project decision log: DEC-001 C++20/litestl, DEC-002 no third-party libs in core, DEC-003 litestl submodule + additions in litestl, DEC-004 allowed third-party (formats/compression/LAZ), DEC-005 Chromium shell + N-API, DEC-006 NW.js / defer N-API migration & Python / SoA B-rep modelled on Sculptcore, DEC-007 coord type as template param / concepts / open attribute system, DEC-008 core data model OIs resolved / litestl push / 40 KB file rule, DEC-009 hash/tuple encoding/RNG layout, DEC-010 P1 attribute core decisions, DEC-011 litestl work merged to master, DEC-012 compile-time attribute schemas, DEC-013/014 P2, DEC-015 P1b value pools (mark-and-sweep), DEC-016 P3a editing (physical undo, derived regions, local validation), DEC-017 P3b editing (stable hinted region IDs, generation floor, filtered validation), DEC-018 P4a curves (detmath, certified bounds, geometry store in Complex, canonical-map hashing, UTCX format 3, curved edges), DEC-019 P4b surfaces (hole-and-fill road on terrain, `road3` with horizontal t, same-parameter pcurves, certified surface validation, the refined skeleton, UTCX format 4), DEC-020 face BVH (T(f) of every face owned by `topo`, fans not presented as tessellations, client precedence), DEC-021 `connect_loops` (a cut through holes is one primitive), DEC-022 exact Booleans (a stored CSG tree, exact arrangement, rounding), DEC-023 face BVHs in a coredcc scene (one `AnyBvhSource` primitive per tree), DEC-024 P4c (C1 `heightfield` terrain, interior points in T(f), per-edge `.e.tol`, implicit pcurves, `slope3`, certified daylighting, UTCX format 5), DEC-025 procedural core (in-house scripting language, wired `Ref` IDs with literal refs a hard error, cycles off by default as a run switch to compare cyclic and non-cyclic workflows, explicit feedback edges with a state input in place of out-of-graph one-frame lag, fast and strict determinism tiers, region-keyed dependencies, evaluator location deferred), DEC-026 the UV system as built (a per-chart pipeline with a five-step fallback chain, measured rather than gated, Strict determinism, every factorization through `UvLinearSolver`), DEC-027 procedural systems (the graph evaluator in UberTopo, running without coredcc, coredcc's `GraphDef` as the only edited graph through a bridge in `dcc/`, one repository for now), DEC-028 regions say whether they are solid, empty or unknown (stated by whatever makes them, never guessed); open questions |
| [procedural-decisions.md](procedural-decisions.md) | The owner's decisions on the procedural systems, from 2026-12-20: PD-001 skeletal system in coredcc, deformation in UberTopo; PD-002 group randomness from an explicit seed; PD-003 to PD-008 the minimum set of generators (buildings first), empty interiors, the bulk builder for new bodies, straight skeleton then water after the set, `Lattice` coordinates; PD-009 one mate op |
| [building.md](building.md) | Building and testing: CMake workflow presets for the ten configurations, the push and full test tiers (labels `long`, `san_slow`; how to run pruned tests), the local check (`tools/check.mjs`), GitHub Actions CI (`ci.yml`, scheduled `ci-full.yml`), when a phase is done |
| [debugging.md](debugging.md) | Running debugging guide (UV generation's entries are in debugging-uv.md) |
| [debugging-uv.md](debugging-uv.md) | The debugging guide's UV generation entries: uv/, uvlab, the UV tests and benchmarks, Blender as an oracle, the .blend meshes, the UV solver stages (moved out of debugging.md in W20) |
| [uvlab.md](uvlab.md) | The UV runner `ut_uvlab` (plan 2026-12-02-uv-generation W6, W7; phase timers from W19): how to run it, its options and output (contact sheet, per-run reports, JSON, `timing.json`), the method interface and the `reference` and `planar` baselines, Blender's stored unwraps (`blender-*` methods) and how to regenerate them, the expected column (W8's expectation table), converting and reading the local .blend meshes, the overlap hit cap, its tests |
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
- [07-topology-api.md](design/core-data-model/07-topology-api.md) — Realised `geom/`, `ident/`, `topo/` API (P2): coordinates and frames, derived predicates, canonical CDT, IDs and refs, domain schemas, Complex, radial order, builder (with opt-in projected faces), regions, three-layer validator, freeze/serialisation/hashes, test generators; §13 pool owner contract for P4; §14 editing (P3a): Editor, primitives, journal, propagation, local validation; §15 editing additions (P3b): generation floor, barriers, region IDs, imprint/holes/weld, dirty-row index and face-box grid, filtered validation, OnCommit, redo check; §16 curves and the geometry store (P4a): store and accept rules, curve columns, canonical-map hashes, UTCX format 3 and legacy reading, carriers and the endpoint rule, curved editing, curve validation codes; §17 surfaces, pcurves and the refined skeleton (P4b): `road3`/`graph2`/`segment2`, accept rules, `Skeleton<C>` and its readers, `set_face_surface` and `SurfacedFace`, surface validation codes, UTCX format 4, the road-on-terrain generator

### Spatial queries

- [nurbs-surfaces.md](design/nurbs-surfaces.md) — **Draft v0.1**, not reviewed: B-spline and analytic surface kinds, a "parametric" face class for faces that project onto no axis, the `ssi3` procedural intersection edge (certified segments, precision-independent parameter), tangent and singular cases, tolerant edges, operators, order of work with STEP and IGES import last; open items OI-NS-1 to -7
- [spatial-queries.md](design/spatial-queries.md) — The face BVH (plan 2026-11-24-bvh, Stage A, W5–W9; Stage B W10a–W11b): the box tree in `spatial/` (128-byte 4-wide nodes, binned SAH, independent of thread count), cut into treelets under a top tree and updated for the faces that changed, kept by the editor (`Editor::face_bvh()`), leaf blocks of exact `T(f)` triangles, `FaceBvh` and staleness by 14 column stamps; `FaceQuery` with exact crossings, `locate` by telescoping sums, ordered hits with an accurate t and Eulerian reordering of ties, spans, near-first blocking queries, `offset_to_side`, `merge_spans` by the client's ranks, batches; measurements, with what queries read in a cache model, other node layouts, treelet sizes and update costs
- [complex-spatial.md](design/complex-spatial.md) — A complex as coredcc `Spatial`: pick, box select and nearest queries by row, exact culling against cached boxes, touch semantics for region select, and when the face BVH is searched instead of a scan

### Procedural core

- [procedural-core.md](design/procedural-core.md) — **Draft v0.4** (DEC-025, DEC-027: the evaluator lives in UberTopo and runs without coredcc). Core solver principles and layering for the procedural systems derived from UberTopo: the owner's requirements and decisions verbatim (2026-12-05), persistent IDs wired from node outputs (`Ref<Kind>`, resolve nodes, literal refs a hard error), one IR with graphs, scripts and groups as spellings of it, the in-house scripting language's constraints, instanceable node groups (instance paths in IDs, shared cache), cycles default-off as a run switch for comparing cyclic and non-cyclic workflows, with every back-edge an explicit feedback edge reading a keyed state input from the previous evaluation (a computed `has_feedback` group property, run-time detection of hidden cycles through the spatial index), fast and strict determinism tiers, region-keyed dynamic dependencies, the spatial query and shared sampling layers above the core; open items OI-PC-3, -7 and -8 (OI-PC-5 closed by DEC-027)

- [procedural-generators.md](design/procedural-generators.md) — **Draft** (2026-12-20; set, order and §8's recommendations accepted, PD-003 to PD-008; node lists still proposals): a minimum set of five generators in order, the helper nodes by stage with what exists, assemblies (Onshape and SolidWorks compared), what to take from Houdini, risks, questions answered by the owner

### UV generation

- [uv.md](design/uv.md) — The UV system as built (DEC-026): where the code is, the pipeline (charting, cuts, the per-chart fallback chain, acceptance, feedback, packing, the write), the stages and their solver, determinism and probes, what is measured (the table, `bench_uv`, uvlab, the mutation script) and the limits the owner accepted

### Requests from host projects

- [host-requests.md](design/host-requests.md) — What forgedcc and coredcc have asked UberTopo for that isn't built: queries for clearance, overlap and wall thickness between solids (forgedcc's proposal, not accepted; recommended as its own plan, overlap and clearance first)

## Plans (`plans/`)

Plans must be pressure-tested by a fresh-context agent before implementation.

- [procedural-tasklist.md](plans/procedural-tasklist.md) — Master tasklist for the procedural systems: the eleven plans to write, in order, with what each covers and needs; later tasks and open questions
- [2026-11-17-p0-litestl-foundations.md](plans/2026-11-17-p0-litestl-foundations.md) — P0 (**implemented**; v2 reviewed): wide ints, exact/adaptive predicates, hash128 (SipHash-2-4-128), Philox RNG, deterministic reduce in litestl
- [2026-11-18-p1b-value-pools.md](plans/2026-11-18-p1b-value-pools.md) — P1b (**implemented**; v3 after two reviews; owner chose mark-and-sweep over refcounts): litestl `attr/` value pools — `InternPool<T>` with variable-size immutable entries and inner refs, value-type `PoolStore` (O(pages) snapshots, shared nodes, two-level COW dedup index), `Column<PoolRef>`, `collect`/`audit`/three-phase `canonicalize`, canonical I/O, `import`; benchmark and mutation checks
- [2026-11-23-region-maintenance.md](plans/2026-11-23-region-maintenance.md) — Cheaper region rebuilds (OI-P3-1; v2 after a fresh-context review): a phase profile of `build_regions` (most of its cost is bookkeeping, not geometry); Stage A (**implemented**, `build_regions` 2.6–3× faster), a bit-identical linear rewrite of that bookkeeping; Stage B, an outline of incremental maintenance, replaced by the incremental-regions plan below (D1 decided: region indices stay sorted, option (c))
- [2026-11-24-incremental-regions.md](plans/2026-11-24-incremental-regions.md) — Incremental region maintenance (Stage B; v2 after a fresh-context review; **W0, W1 and W4 implemented**: benchmark models, the `RegionBuilder` engine and the flat region checks; W2, W3 and W5 **deferred**): a copy-on-write base copy diffed at each barrier, only touched shells rebuilt, naming recomputed from per-shell summaries, a flat parallel form of the region checks with unchanged coverage; measurements after B0 (73 ms build, 27 ms checks at 1.1·10⁵ faces); one shell the size of the model (terrain) deferred
- [2026-11-25-boolean-repair.md](plans/2026-11-25-boolean-repair.md) — S7 of exact Booleans: repair after rounding by arranging the rounded faces again, with winding numbers per label
- [2026-11-25-exact-booleans.md](plans/2026-11-25-exact-booleans.md) — P5: exact Booleans on `Lattice` from a stored CSG tree (v3 after two reviews; **S1 to S4, S6 and S7 implemented**; S5 not started, the BVH it needed is on master): one arrangement of all operands with homogeneous integer points, labels per cell, names that survive edits
- [2026-11-29-delegated-undo.md](plans/2026-11-29-delegated-undo.md) — Delegated undo (**draft v3 after two fresh-context reviews**): `Editor<C>` transactions as coredcc commands, with process-wide transaction ids and journal generations, `undo_expect`/`redo_expect`, release that clears on out-of-order discards, a fix for `rollback()` absorbing outside writes, upper-bound byte sizes; an `EditCommand<C>` adapter with a top check, two-pass undo and pending releases, interactive commands as a four-state machine, a `finishInteractive` slot in coredcc; a model oracle for the tests; the build prerequisite for linking coredcc
- [2026-12-01-complex-spatial.md](plans/2026-12-01-complex-spatial.md) — coredcc `Spatial` and `Invalidation` on the complex block (**v3, SP1 implemented**): bounds, and nearest vertices, edges and faces by row, so coredcc's scene can see a complex; a cache keyed on column stamps that keeps each edge's flattening and each face's samples across refills (a drag tick on the daylit road refills in ~2 ms, not 1.5 s); the EditCommand notices coredcc's scene needs; OQ-S3 decided: `ubertopo.complex.newObject` puts the frame origin in the object's location; pick and region queries deferred to SP2
- [2026-12-03-complex-region.md](plans/2026-12-03-complex-region.md) — SP3 of the complex Spatial (**v2, implemented**): the optional `elementsInRegion` slot, so coredcc's `pickRegion` (box select) finds the vertices, edges and faces that touch a convex region; exact segment and triangle clipping with coredcc's plane tolerance, box culls, and an independent barycentric oracle
- [2026-12-03-complex-serialize.md](plans/2026-12-03-complex-serialize.md) — Saving complexes (**v2; S1 and S2 implemented**): `serialize` / `deserialize` on the complex's block provider through `topo::write` / `topo::read`, so coredcc can save documents with geometry; S1 adds read limits, topology validation of loaded complexes, refusal during an open edit and a non-aborting write; S2 (litestl PR) a memory budget across the whole read
- [2026-11-30-datapath-undo.md](plans/2026-11-30-datapath-undo.md) — Datapath writes into complexes (**v3; D0-D6 implemented, D7 deferred**; builds on the delegated-undo plan and answers its OQ-6): coredcc undo modes for datapath members (member and block-type handlers), complex setters that write only into an open `EditCommand` transaction, `ubertopo.complex.set` with gesture folding (journal merge deferred), undo groups (`beginGroup`/`endGroup`), `checkUndo`/`checkRedo` preflight with a per-journal depth offset, roll-forward on a failed undo, a lost history (`HistoryLost`) as an undo barrier with a notice; interactive drags recommended for sliders; D8 stops outside writes at the source (const access to a held complex, a debug-build litestl write guard); `ubertopo.complex.drag` keeps every path a slider drag writes; `test_dcc_random` covers sets, gestures, groups, drags by path and injected undo faults
- [2026-12-02-uv-generation.md](plans/2026-12-02-uv-generation.md) — UV generation (**v3: W8 done, revised after a fresh-context review (§16), every §15 recommendation accepted by the owner on 2026-12-03**; phases 1 and 2 built through W8; phase 3 built through W20; owner decisions D1–D10, P1–P7 and OI-UV-5 of 2026-12-02; T(f) consumers' feedback in §13; W8's expectation table, budgets, triangle-class thresholds and wall-time targets in §8.3): several UV layouts with their seam and pin attributes, a shared tessellation cache with copy-on-write Delaunay flips, charting from seams and automatically, a generic solver framework in litestl `solve/` (term kinds, deterministic gather assembly, a ladder of strategies, flip-guarded line search), LSCM/ABF++/ARAP/Tutte+SD with fallback, UDIM and lightmap packing over several atlases; phase 1 (metrics, heat-map renders, pathological cases, the `uvlab` runner), phase 2 (expected behaviour per case, Blender as an offline oracle), phase 3 in its own file
- [2026-12-03-uv-phase3.md](plans/2026-12-03-uv-phase3.md) — UV generation, phase 3 work items (**plan v3, accepted 2026-12-03; W8b–W19 built and merged, W20 built**): what phase 3 must meet (the W8 expectation table), the lessons of phases 1 and 2, order and dependencies, the owner's scope limits of 2026-12-06, and W8b–W20 in detail with each item's status and the owner's decisions (W8's follow-ups, litestl LDLᵀ and solver core, the factorization for very large charts, overlay, flips and triangle classes, LSCM/Tutte and acceptance, ABF++, ARAP and Tutte+SD, the fallback chain, cuts and feedback, automatic charting and chart merging, packing, the API, CSG keeping layouts, probes and determinism, benchmarks and the design doc, the review of the docs and tests)
- [2026-12-16-tests-on-a-shared-library.md](plans/2026-12-16-tests-on-a-shared-library.md) — the owner's build-size experiment (**built**; v2 after a fresh-context pressure test): on Windows, tests link one export-all DLL (`UT_TESTS_SHARED`) instead of the static libraries, cutting tests' `.exe` and `.pdb` by 78% in clang-cl Debug; needed litestl PRs 52 and 53, shared with coredcc; the 20% test trim was dropped by the owner
- [2026-12-20-uv-commands.md](plans/2026-12-20-uv-commands.md) — UV layout commands, asked for by forgedcc (**v2 after a pressure test; stage 1 built**): `ubertopo.complex.unwrap` unwraps a complex into a named layout as one undo step; limits on `pack()`'s memory, `UnwrapOptions::clear_unplaced`, `UnwrapReport::txns`; stage 2 (list, delete, rename) is an outline and needs an undoable column removal
- [2026-12-20-b3-render-geometry.md](plans/2026-12-20-b3-render-geometry.md) — B3's first half (**v2 after a pressure test; approved; stage 1 built, `changes` not**): a complex as a source of coredcc's `RenderGeometry` over T(f), with normals, face numbers and layouts as `uv:<name>`; beside it face references, the regions on a face's sides and a report, so that forgedcc can remove its extractor
- [2026-12-21-dcc-edit-validation.md](plans/2026-12-21-dcc-edit-validation.md) — Edits through a coredcc block check only what they touched, and `complex_block` checks the block's type
- [2026-12-22-script-geometry.md](plans/2026-12-22-script-geometry.md) — A pointer to forgedcc's plan for making, reading and editing complexes from TS scripts (live members, topology views, `make`, `setPositions`, columns, the first operators), with UberTopo's stages; built on the branch `forgedcc/script-geometry` (**approved**)
- [2026-12-22-clearance-overlap-thickness.md](plans/2026-12-22-clearance-overlap-thickness.md) — Clearance, wall thickness and overlap, asked for by forgedcc (**v4 after three pressure tests, not approved**): read-only queries with coredcc commands; clearance over surface sets and thickness by the largest inscribed ball (no FEM) each ship alone; overlap is an outline awaiting its own review
- [2026-12-21-tess-cache-small.md](plans/2026-12-21-tess-cache-small.md) — Smaller first pages in `TessCache`, and smaller keys, so that a box takes under 4 KiB in place of 84 (under 16 once edited, in place of 119), asked for by forgedcc (**built**)
- [2026-12-20-ci-test-budget.md](plans/2026-12-20-ci-test-budget.md) — CI budget (**v2 after a fresh-context review; implemented; warm-cache jobs 116–241 s**): each push CI job within 4 minutes, build included; ccache with `actions/cache`, a smaller push build (`UT_BUILD_FULL_TIER=OFF`); `long` and the new `san_slow` label move slow tests to a full tier (`<name>-full` presets, `ci-full.yml` four times a day, `[ci full]` commits or a dispatch); a budget report per job and cached ctest costs
- [2026-12-16-tests-on-a-shared-library-sizes.csv](plans/2026-12-16-tests-on-a-shared-library-sizes.csv) — the plan's measurement: every test, benchmark and tool executable of the clang-cl Debug builds with its `.exe` and `.pdb` sizes in bytes, static (baseline) and on the shared test library (the shared columns come from the stage-3 build, refreshed in stage 4)
- [2026-12-08-uv-w20-review.md](plans/2026-12-08-uv-w20-review.md) — W20 of UV phase 3 (**built**: phase A review, phase B the owner's "Do p1-p7 and d1-d9"): the documentation review (fixes, the D1–D9 changes, private-data locations reported) and every phase-3 test with its run time, coverage, overlap and decision (P1–P7: K1 n=100 moved to the family long tests, three long tests removed or narrowed, sanitizer presets exclude `long`), with suite times before and after
- [2026-12-02-uv-generation-built.md](plans/2026-12-02-uv-generation-built.md) — UV generation's built notes for phases 1 and 2 (W0–W8): what each finished work item settled where the plan was silent, what changed from it, the owner's decisions taken during the build and what was left for later; moved out of the plan verbatim in v3
- [2026-12-03-uv-phase3-built.md](plans/2026-12-03-uv-phase3-built.md) — UV generation's built notes for phase 3 (W8b–W19, with W1b, W1c, W9a and W17b): the same kind of notes, W9b's measurements, the fallback, cut, charting, packing, API, probe and determinism results, and W19's benchmark tables and mutation run; split from the phases 1–2 log verbatim in W20
- [2026-11-26-bvh-stage-b.md](plans/2026-11-26-bvh-stage-b.md) — Stage B of the face BVH: treelet pages, `FaceBvh::update` for the faces that changed, `EditBvh` in the editor, quality and compaction policies (v3 after two reviews; **implemented**, W10a–W11b and a closing pass of mutations and review)
- [2026-11-24-bvh.md](plans/2026-11-24-bvh.md) — A face BVH with region-aware queries (v5 after three reviews; **W0–W9 implemented**; Stage B decided, see the next plan): one owner for T(f) and API layers that keep fans from being taken for tessellations, exact segment–triangle crossings without retries, a box cull for nesting, a flat tree with self-contained leaves, `locate`, ordered hits and region spans; treelet pages and updates as a later stage
- [2026-11-18-p3b-editing.md](plans/2026-11-18-p3b-editing.md) — P3b (**implemented**; v3 after two fresh-context reviews; implementation notes in §11): generation floor (UTCX format 2), `compact`, stable hinted region IDs (DEC-017) and container hints by carrier, editor indices with rollback re-indexing, filtered validation and OnCommit mode, `imprint`/`unimprint`, `add_hole`/`remove_hole`, `weld`, wire-face crossings

## Research (`research/`)

- [research/README.md](research/README.md) — **Start here.** Synthesis across all research tracks: answers to the requirements questions (2- vs 3-manifold, holes, attributes, curves, queries), the convergent architecture, cross-track disagreements, consolidated open questions, next steps.

- [research/sculptcore-brep-reference.md](research/sculptcore-brep-reference.md) — Sculptcore's SoA mesh B-rep as a reference: what carries over, what must change, what to add

- [research/uv-unwrapping.md](research/uv-unwrapping.md) — UV unwrapping: parameterization methods (Tutte, LSCM, ABF++, ARAP, SLIM, BFF), quality metrics, charting, packing, UDIM and lightmap conventions, with sources

- [research/surface-intersection.md](research/surface-intersection.md) — Certified surface–surface intersection (research, not scheduled): a procedural intersection edge evaluated on demand, what certification must cover, method families, Hohmeyer's loop-free criterion and precision-independent parameterization, degenerate cases, exact quadric pairs, alternatives, a proposed curve kind for UberTopo, open items OI-SSI-1 to -5
- [research/point-set-relaxation.md](research/point-set-relaxation.md) — Point-set relaxation (high-level survey, not scheduled): dart throwing followed by a kernel-based particle relaxation with anisotropy, blue or green noise by kernel shape and per-class-pair kernels, on general surfaces; prior art (SPH blue noise, spectrum-targeted optimization, anisotropic blue noise, farthest-point optimization, Lloyd/CCVT), industry practice, risks (lost guarantees, crystallization, partition-stable determinism), open items OI-PS-1 to -5
- [research/uv-xl-factorization.md](research/uv-xl-factorization.md) — Factorizing very large UV charts (W9b step 1): nested dissection and a supernodal LDLᵀ measured against litestl, Eigen and CHOLMOD at 10⁵ and 10⁶ triangles; the proposed litestl design, steps and XL targets (since built: litestl's `SupernodalLdlt`, used by the UV stages from W9b step 6)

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
- [learned-tile-generation.md](research/environment-generation/learned-tile-generation.md) — Evaluation of a learned multi-pass tile generator: training signal, sliceability by content class (field/object/network), boundary ports, determinism; recommends learned semantic refinement over learned tile selection
- [bidirectional-multiscale-generation.md](research/environment-generation/bidirectional-multiscale-generation.md) — Architecture proposal: multiscale diffusion over semantic fields, author-extensible procedural generators with boundary contracts, and fine-to-coarse constraint feedback; staged training and prototype plan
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
