# Docs Index

Index of everything under `docs/`. Update this file whenever a doc is added, moved, renamed or removed (see `CLAUDE.md`).

## Top level

| Doc | Description |
|---|---|
| [requirements.md](requirements.md) | Project requirements |
| [decisions.md](decisions.md) | Project decision log: DEC-001 C++20/litestl, DEC-002 no third-party libs in core, DEC-003 litestl submodule + additions in litestl, DEC-004 allowed third-party (formats/compression/LAZ), DEC-005 Chromium shell + N-API, DEC-006 NW.js / defer N-API migration & Python / SoA B-rep modelled on Sculptcore, DEC-007 coord type as template param / concepts / open attribute system, DEC-008 core data model OIs resolved / litestl push / 40 KB file rule, DEC-009 hash/tuple encoding/RNG layout, DEC-010 P1 attribute core decisions, DEC-011 litestl work merged to master, DEC-012 compile-time attribute schemas, DEC-013/014 P2, DEC-015 P1b value pools (mark-and-sweep), DEC-016 P3a editing (physical undo, derived regions, local validation), DEC-017 P3b editing (stable hinted region IDs, generation floor, filtered validation), DEC-018 P4a curves (detmath, certified bounds, geometry store in Complex, canonical-map hashing, UTCX format 3, curved edges), DEC-019 P4b surfaces (hole-and-fill road on terrain, `road3` with horizontal t, same-parameter pcurves, certified surface validation, the refined skeleton, UTCX format 4), DEC-020 face BVH (T(f) of every face owned by `topo`, fans not presented as tessellations, client precedence), DEC-021 `connect_loops` (a cut through holes is one primitive), DEC-022 exact Booleans (a stored CSG tree, exact arrangement, rounding), DEC-023 face BVHs in a coredcc scene (one `AnyBvhSource` primitive per tree), DEC-024 P4c (C1 `heightfield` terrain, interior points in T(f), per-edge `.e.tol`, implicit pcurves, `slope3`, certified daylighting, UTCX format 5), DEC-025 procedural core (in-house scripting language, wired `Ref` IDs with literal refs a hard error, cycles off by default as a run switch to compare cyclic and non-cyclic workflows, explicit feedback edges with a state input in place of out-of-graph one-frame lag, fast and strict determinism tiers, region-keyed dependencies, evaluator location deferred); open questions |
| [building.md](building.md) | Building and testing: CMake workflow presets for the ten configurations, the local check (`tools/check.mjs`), GitHub Actions CI, when a phase is done |
| [debugging.md](debugging.md) | Running debugging guide |
| [uvlab.md](uvlab.md) | The UV runner `ut_uvlab` (plan 2026-12-02-uv-generation W6, W7): how to run it, its options and output (contact sheet, per-run reports, JSON), the method interface and the `reference` and `planar` baselines, Blender's stored unwraps (`blender-*` methods) and how to regenerate them, the expected column (W8's expectation table), converting and reading the local .blend meshes, the overlap hit cap, its tests |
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

- [spatial-queries.md](design/spatial-queries.md) — The face BVH (plan 2026-11-24-bvh, Stage A, W5–W9; Stage B W10a–W11b): the box tree in `spatial/` (128-byte 4-wide nodes, binned SAH, independent of thread count), cut into treelets under a top tree and updated for the faces that changed, kept by the editor (`Editor::face_bvh()`), leaf blocks of exact `T(f)` triangles, `FaceBvh` and staleness by 14 column stamps; `FaceQuery` with exact crossings, `locate` by telescoping sums, ordered hits with an accurate t and Eulerian reordering of ties, spans, near-first blocking queries, `offset_to_side`, `merge_spans` by the client's ranks, batches; measurements, with what queries read in a cache model, other node layouts, treelet sizes and update costs

### Procedural core

- [procedural-core.md](design/procedural-core.md) — **Draft v0.3** (DEC-025). Core solver principles and layering for the procedural systems derived from UberTopo: the owner's requirements and decisions verbatim (2026-12-05), persistent IDs wired from node outputs (`Ref<Kind>`, resolve nodes, literal refs a hard error), one IR with graphs, scripts and groups as spellings of it, the in-house scripting language's constraints, instanceable node groups (instance paths in IDs, shared cache), cycles default-off as a run switch for comparing cyclic and non-cyclic workflows, with every back-edge an explicit feedback edge reading a keyed state input from the previous evaluation (a computed `has_feedback` group property, run-time detection of hidden cycles through the spatial index), fast and strict determinism tiers, region-keyed dynamic dependencies, the spatial query and shared sampling layers above the core; open items OI-PC-3, -5, -7 and -8
- [uv.md](design/uv.md) — The UV system as built (DEC-026): where the code is, the pipeline (charting, cuts, the per-chart fallback chain, acceptance, feedback, packing, the write), the stages and their solver, determinism and probes, what is measured (the table, `bench_uv`, uvlab, the mutation script) and the limits the owner accepted

## Plans (`plans/`)

Plans must be pressure-tested by a fresh-context agent before implementation.

- [2026-11-17-p0-litestl-foundations.md](plans/2026-11-17-p0-litestl-foundations.md) — P0 (**implemented**; v2 reviewed): wide ints, exact/adaptive predicates, hash128 (SipHash-2-4-128), Philox RNG, deterministic reduce in litestl
- [2026-11-18-p1-attribute-core.md](plans/2026-11-18-p1-attribute-core.md) — P1 (**implemented**; v3 after two reviews; intern pools deferred to P1b): litestl `attr/` — paged COW columns with partial tails, open column interface, simultaneous mixing, groups with builtin slots, locked registry, page-size-independent hashing/serialization, page-size benchmark
- [2026-11-18-p1b-value-pools.md](plans/2026-11-18-p1b-value-pools.md) — P1b (**implemented**; v3 after two reviews; owner chose mark-and-sweep over refcounts): litestl `attr/` value pools — `InternPool<T>` with variable-size immutable entries and inner refs, value-type `PoolStore` (O(pages) snapshots, shared nodes, two-level COW dedup index), `Column<PoolRef>`, `collect`/`audit`/three-phase `canonicalize`, canonical I/O, `import`; benchmark and mutation checks
- [2026-11-18-p4a-curves.md](plans/2026-11-18-p4a-curves.md) — P4a (**implemented**; v2 after a fresh-context review; implementation notes in §11; owner: in-house deterministic transcendentals, legacy formats kept): litestl `detmath` and read-only canonical-map hashing; `curves/` library (polynomial-κ Cesàro curves with certified Taylor evaluation, variable offsets, alignments, catenaries, polylines, B-splines), certified bounds, flattening and quintic Hermite approximation, quad-precision oracle; geometry store in `Complex` (PoolRef columns, `.e.range`, UTCX format 3); curved edges in the editor and validator. P4b (surfaces, pcurves, road on terrain) to follow
- [2026-11-21-ci-matrix.md](plans/2026-11-21-ci-matrix.md) — CI (**implemented**; v2 after a fresh-context review): the WSL configuration matrix moves to GitHub Actions; `CMakePresets.json`, native Windows presets (clang-cl, MSVC, MSVC ASan), `UT_SANITIZE`, litestl's tests in the Linux presets, `tools/check.mjs`
- [2026-11-22-region-barrier-cost.md](plans/2026-11-22-region-barrier-cost.md) — The `rebuild_regions` barrier's cost (**implemented**; v2 after a fresh-context review): Local and OnCommit validate only the region-dependent checks (`validate_regions`, region-container geometry) instead of the combinatorial and embedding layers, the editor index re-keys only region-dependent entries, the face-box grid is left alone; 1.3–2.2 s → build_regions plus about 25 ms at 10⁵ faces, undo 0.4–0.75 s → 2 ms
- [2026-11-23-region-maintenance.md](plans/2026-11-23-region-maintenance.md) — Cheaper region rebuilds (OI-P3-1; v2 after a fresh-context review): a phase profile of `build_regions` (most of its cost is bookkeeping, not geometry); Stage A (**implemented**, `build_regions` 2.6–3× faster), a bit-identical linear rewrite of that bookkeeping; Stage B, an outline of incremental maintenance, replaced by the incremental-regions plan below (D1 decided: region indices stay sorted, option (c))
- [2026-11-24-edit-index-regions.md](plans/2026-11-24-edit-index-regions.md) — The editor's index without region-keyed state (B0 of the plan above; **implemented**; v2 after a fresh-context review): a merge barrier's undo falls from 220–250 ms to under 1 ms at 1.1·10⁵ faces, and the barrier to what a split's costs; regions' winning hints become a cache validated by column versions
- [2026-11-24-incremental-regions.md](plans/2026-11-24-incremental-regions.md) — Incremental region maintenance (Stage B; v2 after a fresh-context review; **W0, W1 and W4 implemented**: benchmark models, the `RegionBuilder` engine and the flat region checks; W2, W3 and W5 **deferred**): a copy-on-write base copy diffed at each barrier, only touched shells rebuilt, naming recomputed from per-shell summaries, a flat parallel form of the region checks with unchanged coverage; measurements after B0 (73 ms build, 27 ms checks at 1.1·10⁵ faces); one shell the size of the model (terrain) deferred
- [2026-11-25-boolean-repair.md](plans/2026-11-25-boolean-repair.md) — S7 of exact Booleans: repair after rounding by arranging the rounded faces again, with winding numbers per label
- [2026-11-25-exact-booleans.md](plans/2026-11-25-exact-booleans.md) — P5: exact Booleans on `Lattice` from a stored CSG tree (v3 after two reviews; **S1 to S4, S6 and S7 implemented**; S5 not started, the BVH it needed is on master): one arrangement of all operands with homogeneous integer points, labels per cell, names that survive edits
- [2026-11-29-delegated-undo.md](plans/2026-11-29-delegated-undo.md) — Delegated undo (**draft v3 after two fresh-context reviews**): `Editor<C>` transactions as coredcc commands, with process-wide transaction ids and journal generations, `undo_expect`/`redo_expect`, release that clears on out-of-order discards, a fix for `rollback()` absorbing outside writes, upper-bound byte sizes; an `EditCommand<C>` adapter with a top check, two-pass undo and pending releases, interactive commands as a four-state machine, a `finishInteractive` slot in coredcc; a model oracle for the tests; the build prerequisite for linking coredcc
- [2026-12-01-complex-spatial.md](plans/2026-12-01-complex-spatial.md) — coredcc `Spatial` and `Invalidation` on the complex block (**v3, SP1 implemented**): bounds, and nearest vertices, edges and faces by row, so coredcc's scene can see a complex; a cache keyed on column stamps that keeps each edge's flattening and each face's samples across refills (a drag tick on the daylit road refills in ~2 ms, not 1.5 s); the EditCommand notices coredcc's scene needs; OQ-S3 decided: `ubertopo.complex.newObject` puts the frame origin in the object's location; pick and region queries deferred to SP2
- [2026-12-02-complex-pick.md](plans/2026-12-02-complex-pick.md) — SP2 of the complex Spatial (**v2, implemented**): the optional `pick` slot, so coredcc's `pickScene` finds a complex's vertices, edges and faces by row and its faces hide what is behind them; culling by the query's planes against cached boxes; `elementsInRegion` follows as SP3
- [2026-12-03-complex-region.md](plans/2026-12-03-complex-region.md) — SP3 of the complex Spatial (**v2, implemented**): the optional `elementsInRegion` slot, so coredcc's `pickRegion` (box select) finds the vertices, edges and faces that touch a convex region; exact segment and triangle clipping with coredcc's plane tolerance, box culls, and an independent barycentric oracle
- [2026-12-03-complex-serialize.md](plans/2026-12-03-complex-serialize.md) — Saving complexes (**v2; S1 and S2 implemented**): `serialize` / `deserialize` on the complex's block provider through `topo::write` / `topo::read`, so coredcc can save documents with geometry; S1 adds read limits, topology validation of loaded complexes, refusal during an open edit and a non-aborting write; S2 (litestl PR) a memory budget across the whole read
- [2026-11-30-datapath-undo.md](plans/2026-11-30-datapath-undo.md) — Datapath writes into complexes (**v3; D0-D6 implemented, D7 deferred**; builds on the delegated-undo plan and answers its OQ-6): coredcc undo modes for datapath members (member and block-type handlers), complex setters that write only into an open `EditCommand` transaction, `ubertopo.complex.set` with gesture folding (journal merge deferred), undo groups (`beginGroup`/`endGroup`), `checkUndo`/`checkRedo` preflight with a per-journal depth offset, roll-forward on a failed undo, a lost history (`HistoryLost`) as an undo barrier with a notice; interactive drags recommended for sliders; D8 stops outside writes at the source (const access to a held complex, a debug-build litestl write guard); `ubertopo.complex.drag` keeps every path a slider drag writes; `test_dcc_random` covers sets, gestures, groups, drags by path and injected undo faults
- [2026-11-29-p4c-daylighting.md](plans/2026-11-29-p4c-daylighting.md) — P4c (v2 after a fresh-context review; owner confirmed D1–D3; done 2026-11-29, DEC-024): `heightfield` (C1 bicubic) terrain, `drape3` curves, `slope3` cut/fill slopes, certified daylighting by root finding, per-edge tolerance `.e.tol`, implicit pcurves on heightfield faces, interior points in T(f), UTCX format 5; acceptance: a daylit road across a heightfield tile. The rest of P4b's P4c list moves to P4d
- [2026-12-02-uv-generation.md](plans/2026-12-02-uv-generation.md) — UV generation (**v3: W8 done, revised after a fresh-context review (§16), every §15 recommendation accepted by the owner on 2026-12-03**; phases 1 and 2 built through W8; owner decisions D1–D10, P1–P7 and OI-UV-5 of 2026-12-02; T(f) consumers' feedback in §13; W8's expectation table, budgets, triangle-class thresholds and wall-time targets in §8.3): several UV layouts with their seam and pin attributes, a shared tessellation cache with copy-on-write Delaunay flips, charting from seams and automatically, a generic solver framework in litestl `solve/` (term kinds, deterministic gather assembly, a ladder of strategies, flip-guarded line search), LSCM/ABF++/ARAP/Tutte+SD with fallback, UDIM and lightmap packing over several atlases; phase 1 (metrics, heat-map renders, pathological cases, the `uvlab` runner), phase 2 (expected behaviour per case, Blender as an offline oracle), phase 3 in its own file
- [2026-12-03-uv-phase3.md](plans/2026-12-03-uv-phase3.md) — UV generation, phase 3 work items (**draft, plan v3, revised after its review**): what phase 3 must meet (the W8 expectation table), the lessons of phases 1 and 2, order and dependencies, and W8b–W19 in detail (W8's follow-ups, litestl LDLᵀ and solver core, the factorization for very large charts, overlay, flips and triangle classes, LSCM/Tutte and acceptance, ABF++, ARAP and Tutte+SD, the fallback chain, cuts and feedback, automatic charting, packing, the API, CSG keeping layouts, probes and determinism, benchmarks)
- [2026-12-06-uv-w9b-step6.md](plans/2026-12-06-uv-w9b-step6.md) — W9b step 6 (**v2 after a fresh-context review**): the UV stages factor through `UvLinearSolver` (litestl's supernodal LDLᵀ by default, `Ldlt` as the test oracle), ARAP's local/global stage factors the scalar Laplacian and solves u and v as two right-hand sides, the XL benchmarks against owner decision 5's targets, and `Auto`'s ordering threshold measured on the UV stages' matrices
- [2026-12-07-uv-w13-fallback.md](plans/2026-12-07-uv-w13-fallback.md) — W13 of UV phase 3 (**v2 after a fresh-context review, built**): the per-chart fallback chain (requested method, LSCM, Tutte+SD, one face per chart, each face in T(f)'s projection), `parameterize`, the per-chart report, and the small-mesh stub tests that force each step
- [2026-12-07-uv-w14-cuts-feedback.md](plans/2026-12-07-uv-w14-cuts-feedback.md) — W14 of UV phase 3 (**v2 after a fresh-context review, built**): topology cuts (path, tree–cotree, orientation), feedback splits by region growing, the seam pipeline `unwrap_seams`, `write_added_seams`, and the `kUnwrap` table test
- [2026-12-07-uv-w15-auto-charting.md](plans/2026-12-07-uv-w15-auto-charting.md) — W15 of UV phase 3: automatic charting (farthest-point seeds, growth by priority, Lloyd passes), the planar fast path, the modes `Seams` / `Auto` / `SeamsThenAuto` through W14's pipeline, C4's table test, and uvlab's `auto` view
- [2026-12-07-uv-w15b-chart-merge.md](plans/2026-12-07-uv-w15b-chart-merge.md) — W15b of UV phase 3 (the owner's 2026-12-07 decision): a merge pass after automatic charting that merges neighbouring charts when the union is a disk accepted at step 1 within the default bound, smallest chart first, two planar charts only into a planar union, bounded attempts and solved faces
- [2026-12-08-uv-w16-packing.md](plans/2026-12-08-uv-w16-packing.md) — W16 of UV phase 3: packing (conservative coverage raster with padding, bitmap scan placement with five orientations, the skyline fast mode, texture mode with UDIM tiles, plain pages and groups, lightmap mode, fixed and Fit density, page limits and overflow, pinned charts, the packing report) and the `kPack` entries' test
- [2026-12-08-uv-w17-api.md](plans/2026-12-08-uv-w17-api.md) — W17 of UV phase 3: the `unwrap` API over a complex and over an editor, pack mode `None`, `Editor::set_attr_bulk`, the write path (UVs, seams with the Auto-mode rule, chart ids, `uv.L.page`), the §4.8 guarantees and C6's second unwrap after an edit
- [2026-12-08-uv-w18-probes.md](plans/2026-12-08-uv-w18-probes.md) — W18 of UV phase 3, measure only: §5.3's invariance and sensitivity probes, thread-count determinism, per-platform UV hash files, and the table's `ProbeDiff` entries (N1, N2, F3) measured
- [2026-12-08-uv-w19.md](plans/2026-12-08-uv-w19.md) — W19 of UV phase 3: `bench_uv` against §8.3's wall-time targets, the private .blend meshes through uvlab (report kept local), uvlab's slow default report profiled (OI-UV-11), a bounded mutation run over `uv/`, and `docs/design/uv.md`
- [2026-12-02-uv-generation-built.md](plans/2026-12-02-uv-generation-built.md) — UV generation's built notes: what each finished work item (W0–W7, and W8 as drafted) settled where the plan was silent, what changed from it, the owner's decisions taken during the build and what was left for later; moved out of the plan verbatim in v3
- [2026-11-24-connect-loops.md](plans/2026-11-24-connect-loops.md) — `connect_loops` / `disconnect_loops` (implemented): cutting a face through its holes in one primitive, valid before and after, in place of design 01 §7's transient bridge edge
- [2026-11-26-bvh-stage-b.md](plans/2026-11-26-bvh-stage-b.md) — Stage B of the face BVH: treelet pages, `FaceBvh::update` for the faces that changed, `EditBvh` in the editor, quality and compaction policies (v3 after two reviews; **implemented**, W10a–W11b and a closing pass of mutations and review)
- [2026-11-24-bvh.md](plans/2026-11-24-bvh.md) — A face BVH with region-aware queries (v5 after three reviews; **W0–W9 implemented**; Stage B decided, see the next plan): one owner for T(f) and API layers that keep fans from being taken for tessellations, exact segment–triangle crossings without retries, a box cull for nesting, a flat tree with self-contained leaves, `locate`, ordered hits and region spans; treelet pages and updates as a later stage
- [2026-11-18-p4b-surfaces.md](plans/2026-11-18-p4b-surfaces.md) — P4b (**implemented**; v2 after a fresh-context review; owner decisions recorded; implementation notes in §13): `road3` ruled road surface in (s, t) with P4a border carriers, `graph2`/`segment2` pcurves on the same parameter as their edges, the refined skeleton (curved edges flattened into every geometric test, closing OI-P4a-1 for the skeleton), certified surface validation, UTCX format 4 with format-3 migration, a few editor primitives on surfaced faces, and the acceptance case: a road stitched into a terrain sheet with a fill face. Plane, Heightfield, queries, daylighting and fitting move to P4c
- [2026-11-18-p3b-editing.md](plans/2026-11-18-p3b-editing.md) — P3b (**implemented**; v3 after two fresh-context reviews; implementation notes in §11): generation floor (UTCX format 2), `compact`, stable hinted region IDs (DEC-017) and container hints by carrier, editor indices with rollback re-indexing, filtered validation and OnCommit mode, `imprint`/`unimprint`, `add_hole`/`remove_hole`, `weld`, wire-face crossings
- [2026-11-18-p3-editing.md](plans/2026-11-18-p3-editing.md) — P3 (**P3a implemented**; v2 after a fresh-context review, amendments C1–C17): `Editor<C>` with savepoint transactions and exact row-capture rollback, journal (physical undo, redo by re-execution, lineage, pool root), attribute propagation, P3a primitives (vertices, wires, split/join edge and face, make/kill/flip face, embed, hints, regions barrier), projected-face edit rules, `validate_local`, canonical lowest-free allocator, randomised edit test
- [2026-11-18-p2-cell-complex.md](plans/2026-11-18-p2-cell-complex.md) — P2 (**implemented**: P2a + P2b; v2 reviewed; amendment A1 v3 (opt-in projected faces, canonical CDT) reviewed twice): UberTopo `geom/` (Lattice, derived exact predicates), `ident/` (persistent IDs, typed refs), `topo/` domains and `Complex<C>`, bulk builder, exact radial order, `build_regions()`, validator, freeze/thaw, determinism suite

## Research (`research/`)

- [research/README.md](research/README.md) — **Start here.** Synthesis across all research tracks: answers to the requirements questions (2- vs 3-manifold, holes, attributes, curves, queries), the convergent architecture, cross-track disagreements, consolidated open questions, next steps.

- [research/sculptcore-brep-reference.md](research/sculptcore-brep-reference.md) — Sculptcore's SoA mesh B-rep as a reference: what carries over, what must change, what to add

- [research/uv-unwrapping.md](research/uv-unwrapping.md) — UV unwrapping: parameterization methods (Tutte, LSCM, ABF++, ARAP, SLIM, BFF), quality metrics, charting, packing, UDIM and lightmap conventions, with sources

- [research/point-set-relaxation.md](research/point-set-relaxation.md) — Point-set relaxation (high-level survey, not scheduled): dart throwing followed by a kernel-based particle relaxation with anisotropy, blue or green noise by kernel shape and per-class-pair kernels, on general surfaces; prior art (SPH blue noise, spectrum-targeted optimization, anisotropic blue noise, farthest-point optimization, Lloyd/CCVT), industry practice, risks (lost guarantees, crystallization, partition-stable determinism), open items OI-PS-1 to -5
- [research/uv-xl-factorization.md](research/uv-xl-factorization.md) — Factorizing very large UV charts (W9b step 1): nested dissection and a supernodal LDLᵀ measured against litestl, Eigen and CHOLMOD at 10⁵ and 10⁶ triangles; the proposed litestl design, steps and XL targets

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
