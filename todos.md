<!-- 
format:

## Section
[ ]: Todo item 1.
[ ]: Todo item 2.
[x]: Completed todo item.
-->

## Face BVH (docs/plans/2026-11-24-bvh.md, 2026-11-26-bvh-stage-b.md)
[x]: W12 final doc pass over bvh §6.1: add the `query-types-and-api.md` §1.4 note on kernel `locate` (found missing in a spot check).
[ ]: Test a failed rollback of `rebuild_regions`/`compact` against the BVH (stage-b §12); no input is known that makes `compact` fail after its snapshot, so it needs an injected fault.
[ ]: BVH D3 owner action: after the region change (docs/decisions.md DEC-020), check saved complexes. A region that moved reports `RegionsStale` under `validate(Global)` until `rebuild_regions`; a vertex or wire off its face's plane fails `ContainerGeometry`, and a rebuild does not fix it, so it must be moved or removed. Pointer: docs/plans/2026-11-24-bvh.md §9 D3.
[ ]: BVH W9 untested guards: the cutoff margin (`kNear = 0`) and the redo of a long tie group in `topo/query/hits.cc` survive mutation, as no test has a computed t off by nearly its bound (2⁻⁴⁴). Add a scene with such t's, or remove the guards. Pointer: docs/plans/2026-11-24-bvh.md §13 W9.
[ ]: BVH W4a survivor: a mutation that reads past the last block's triangles in `topo/side_winding.h` survives, as a Release run cannot see it. Run the nesting and volume tests under ASan or a Debug build, or add a sentinel check. Pointer: docs/plans/2026-11-24-bvh.md §13 W4a.
[ ]: BVH perf: nesting and container checks still cull linearly over B's triangles (2000 tests of 1.9·10⁴ take 21 ms on one band, so a hall ten times larger takes about 2 s). Build a tree over B when a model needs it; `FaceBvh` can serve. Pointer: docs/plans/2026-11-24-bvh.md §8 R4.
[ ]: BVH cross-compiler check: the plan's reviews did not cover MSVC or gcc builds of the BVH code. Confirm the `gcc-*` and `msvc-*` jobs run `test_bvh`, `test_spans` and `test_locate` green on master. Pointer: docs/building.md; docs/plans/2026-11-24-bvh.md §10 and §12 ("Not covered").
[ ]: BVH deferred, not started (plan §1 "Not in scope"): instances and a scene-level tree; tile hand-off; wires and included vertices as hits (need a client radius); closest-point, frustum and box queries; queries on curved carriers; render and simulation meshes; GPU; points scaled by 4 (`interior_point4`) in the tree (§4.5). Pointer: docs/plans/2026-11-24-bvh.md §1, §4.9.
[ ]: BVH owner decision pending: whether the tree replaces `FaceGrid`. Both are kept until then. Pointer: docs/decisions.md DEC-020.
[ ]: BVH follow-up: if incremental-regions lands its changed-faces diff (its §3), switch `EditBvh` from row marking to it. Pointer: docs/plans/2026-11-24-bvh.md §4.12; docs/plans/2026-11-24-incremental-regions.md.
[ ]: BVH low priority: revisit node layouts with treelets. Quantised 64 B nodes cut lines by 17–21 % but did not change traversal time, and an fp32 filter adds STLB misses. Pointer: docs/design/spatial-queries.md §6.1.
[ ]: Test faces in several treelets at the editor's treelet size (96): `test_bvh_update` (`source/ubertopo/tests/test_bvh_update.cc`) runs them only at size 8 (stage-b §12, closing review).
[ ]: Run `test_bvh_update` and `test_edit_bvh` under the gcc-tsan preset: the copies queried on another thread were checked under ASan, which does not detect races, and no TSan run is recorded (stage-b §3.2, §12).

## Complex Spatial (docs/plans/2026-12-01-complex-spatial.md)
[ ]: Shared `TessCache` (W1b/W1c, owner 2026-12-02): one cache read by Spatial and the render source; not built.
[ ]: Collect counter on litestl's `PoolStore`, so only a collect drops kept entries; today any new curve moves `k.geom` and the next refill costs ~1.6 s on the daylit road.
[ ]: Test that no entry is dropped when `k.geom`'s version moves (needs a collect that frees a pool entry and an intern that reuses the slot between two refills).
[ ]: Test `pickScene` against a complex.
[ ]: OQ-S1: report persistent IDs instead of rows (needs a coredcc change; plan recommends rows for now).
[ ]: Owner to confirm region select's touch-not-enclose semantics (complex-region plan OQ-R1; plan still in docs/plans).
[ ]: ElementAccess slot (`topoStamp`, positions by handle) is not built; out of scope for SP1 to SP3 (docs/plans/2026-12-01-complex-spatial.md §1). Build only if a host needs positions without a query.
[ ]: Point and Edge nearest queries scan the cached arrays; only Face queries use the face BVH. No tree for vertices or edges (docs/design/complex-spatial.md §3, §4).
[ ]: Failed curved edges can have a carrier outside `localBounds`, because the bounds hold only the chord. A certified curve box (`curves::bounds`, approx.h) would cover them if a host needs it (plan §2.2, §7).
[ ]: No test of a heightfield face whose T(f) fails. The SP1 suite covers the loop-segment fallback with a planar bowtie instead (plan §9; source/ubertopo/tests/dcc/test_dcc_spatial.cc).
[ ]: Owner decision: should `elementsInRegion` also offer enclose (whole element inside the box), not only touch? It needs a mode argument in coredcc's slot (docs/design/complex-spatial.md §1).
[ ]: Box select misses a box drawn wholly inside a face whose T(f) failed (`NoTess` faces). Rare; fix or accept (docs/design/complex-spatial.md §4).
[ ]: Instances and splitting an AnyBvh tree into treelets are not built; DEC-023 in docs/decisions.md lists both as open.
[ ]: Run `test_daylit_road` in clang-cl Debug on an unloaded machine. The SP1 Debug run left it out; it takes about 1350 s there (docs/debugging.md, "test_daylit_road times out in Debug").
[ ]: Confirm forgedcc's mesh extraction uses the same convention: tile-local positions, frame origin not added, and the origin only in the object transform (plan §2.2, OQ-S3). A host calling `core.object.new` directly must set `location` to the origin, or use `ubertopo.complex.newObject`.
[ ]: ValidateMode for a host block (docs/plans/2026-11-29-delegated-undo.md §10, "Found") is not built. The complex-spatial plan lists it as out of scope: it is a validation question, not a Spatial one.

## UV phase 3 review (docs/plans/2026-12-08-uv-w20-review.md)
[ ]: Fix the LSan leak in `test_tess_overlay_long` and `test_uv_cases_long` (§2.4).
[ ]: Answer the owner's question: why does K1 n=100 cost about 2.5 ms per chart (§3, item 9)?
[x]: D6 done 2026-12-08: the zlib writer moved to litestl `io/deflate.h` (PR #45, merged as e933bc5); the CLAUDENOTE is gone.
[ ]: Check that the sanitizer jobs pass in CI (`gcc-asan`, `gcc-ubsan`, `gcc-tsan`, `msvc-asan`). The `test-sanitized` preset now excludes label `long` (CMakePresets.json), and `test_uv_expect_tutte` timed out at 1,800 s under `gcc-asan` before that change. No CI run has shown it yet.
[ ]: Check that a CI full run passes with the UV test changes (plan P1-P5). The six touched long tests passed locally on 2026-12-08 (2,060 s in all, on a slow day); only that local run is recorded.
[ ]: `test_uv_determinism_long` runs in the release jobs, but only `win-clang-cl.txt` and `win-msvc.txt` exist under `source/ubertopo/tests/data/uv/determinism/`. W18 decision 4 wanted Linux hash files from CI, and CI uploads the test log only on failure. Decide how to record the Linux files (e.g. a manual Linux run).
[ ]: `ut_uvlab` is not run by CI, so its exit code (1 when a run had an error, see `docs/uvlab.md`) is checked only by hand. Decide whether a CI job should run it.
[ ]: `test_dcc_tess_refresh` (W1c, label `long`) is built only with `UBERTOPO_COREDCC`, so no CI preset runs it, and it has never been timed. Add it to a job or retire it.

## litestl foundations (docs/plans/2026-11-17-p0-litestl-foundations.md)
[ ]: Owner to run the litestl suite on Windows with Sculptcore's clang toolchain once (R1; untestable in the agent's environment).
[ ]: Acceptance check not recorded as done: the 18 existing litestl tests pass unmodified in Sculptcore's build after its next litestl bump (plan §6.7; DEC-011 asks for a rebuild on the Windows clang toolchain).
[ ]: Clang Debug + UBSan configuration not run: clang's UBSan runtime is not installed here, so gcc Debug + UBSan was used. Run `clang-ubsan` where the runtime exists (plan §7).
[ ]: Owner decision: predicate cases at `LITESTL_TEST_SCALE=1` are about 400k per predicate, against the 2·10^6 planned. Accept that, or raise the scale for the CI tier. Owner decision (plan §11 W2): the double predicates are a port of Shewchuk's public-domain `predicates.c`, not a free re-implementation (DEC-002 says re-implement). Confirm the port.

## Value pools (docs/plans/2026-11-18-p1b-value-pools.md)
[ ]: W6 bound missed: `PoolStore` copy at 10^6 refs is 17-20x the copy at 10^5 (bound 15x). Fix: an O(1) shared page directory; deferred until a real workload needs it.
[x]: Record the `tests/lsan.supp` CRLF lesson (WSL parse failure, fixed by `.gitattributes` `eol=lf`) in docs/debugging.md.
[ ]: Pool ids are registration order, so a reordered owner layout breaks old streams. Remapping ids by pool key on read is deferred until plugins exist (see docs/decisions.md DEC-015, docs/design/core-data-model/03-attributes.md §11).
[ ]: Not built: packed 4-byte `PoolRef` (it is 8 bytes now) and N-API/TS exposure of pools (DEC-006 defers N-API; docs/design/core-data-model/03-attributes.md §11).
