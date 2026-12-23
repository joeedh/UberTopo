# Debugging guide: UV generation

UV generation's entries from [the debugging guide](debugging.md): uv/, uvlab, the UV tests
and benchmarks, Blender as an oracle, the .blend meshes, and the UV solver stages. Moved
here verbatim in W20 (2026-12-08); the entry format is the guide's. Add new UV entries
here.

## A grid texture bends on a flat wall

- **Symptom:** a house of 7 flat faces, unwrapped with the default options, had a visibly bent
  grid on one wall. Every chart was accepted, with a distortion of up to 1.36:1.
- **Cause:** the merge pass accepted any union within 1.4:1. Automatic charting had made 5
  charts without stretch, and merging joined them into bent ones. The rule for coplanar charts
  didn't help, because a wall and a roof slope already shared a chart.
- **Fix / technique:** `MergeOptions::keep_flat`. To see whether merging bends a chart, compare
  the unwrap with `keep_flat` off, or with merging off, and look at the largest `Angle` and
  `Area` values. The p95 misses a bend in a small area.
- **Fixed (2026-12-21):** the flat-chart rule in `uv/chart/merge.cc`; see [design/uv.md](design/uv.md), the pipeline's first stage.

## A UvTestMesh test finds polygon p's chart at the wrong face row

- **Symptom:** `test_uv_chart_set`'s seam test, as first written, expected polygon 0 in
  chart 0 and polygon 2 in chart 1. Both checks failed, though the charts were right.
- **Cause:** the builder fills every domain in sorted-ID order (`builder.h`), so face row
  f isn't polygon f. Chart ids follow the smallest face row, and so does every other
  row-order rule (chart faces, corner numbering).
- **Fix / technique:** map polygons and positions through `UvBuildReport::face_of`,
  `vert_of` and `coedge_of` (or `Case::face()` / `vert()` in `uv_chart_check.h`), and
  assert relations between charts ("polygons 0 and 1 share a chart") rather than chart
  numbers.

## A UV metric changes under an axis permutation of the mesh

- **Symptom:** `test_uv_metrics_probe`'s invariance probe, as first written, failed for
  `permuted_axes` only: every singular-value metric matched, but `AngleError`'s mean went
  from 0.63 to 0.48. The quads were planar and the UV map affine.
- **Cause:** a quad's T(f) diagonal is the CDT's choice in the face's projection axis.
  Permuting the axes changes that axis, and a square grid's two diagonals tie, so the CDT
  can pick the other one. The singular values of an affine map are the same on every
  triangle, but corner angles, and so `AngleError`, depend on which triangles there are.
- **Fix / technique:** give invariance probes triangle faces (T(f) is then the face
  itself), or compare only the metrics that depend on J alone. A probe that must keep
  quads should compare per-face results, not per-triangle ones.

## A debug-render test finds no pixel of a line's colour

- **Symptom:** `test_uv_debug_views` drew a zero-UV triangle's black outline and counted
  the pixels that were exactly black. It found none, though the outline was clearly drawn.
- **Cause:** the lines use Wu's algorithm (`uv/debug/raster.h`). Unless a line runs
  through pixel centres, its coverage is split between the two pixels that straddle it,
  so no pixel gets the full colour. Here the triangle lay along v = 0, which fell between
  two rows of pixels.
- **Fix / technique:** don't count pixels of an exact line colour. Render with and without
  the overlay and compare. A black line only darkens pixels, so every changed pixel must be
  darker in each channel. Exact colours can be tested only on fills, or on lines placed
  through pixel centres, as in `test_uv_debug_raster`.

## A .blend mesh fails to build with InternalError, keyed by an edge

- **Symptom:** uvlab reported "the build failed; builder: InternalError" for three of
  the seven converted .blend meshes (Nami, MakeHuman, Toon). `build_blend_complex`
  couldn't drop the offending faces, because the key was an edge, not a polygon.
- **Cause:** a face with two corners at the same position, but different Blender
  points. The edge between them has zero length, so `coedge_half_plane` finds no point
  off the edge's axis and `radial_order` fails. The builder reports that as
  `InternalError` on the edge (`topo/builder.cc`, step 5), not as `DegenerateLoop` on the
  face. Nami has 8 such faces out of 46.
- **Fix / technique:**
  - First (W6): the reader (`tests/support/blend_mesh.h`) dropped faces with two corners at
    one position.
  - Now (owner decision, 2026-12-03): the builder checks each loop for two consecutive
    corners at one position (distinct vertices, exactly equal coordinates) and reports
    the face as `DegenerateLoop`, keyed by the face. Since W8b the check is
    `classify_face`'s first rule, shared with the editor. The
    reader keeps such faces, and `build_blend_complex` drops them through the builder's
    report. It drops only on codes for which `build_code_keys_face` is true; any other
    error ends the build, so an edge row is never read as a polygon index.
  - Nami now reads 46 faces with none dropped by the reader. The builder drops 12 (8
    `DegenerateLoop`, 4 `NotProjectable`), and 34 faces are built, as before.
  - Equal positions that aren't consecutive (a loop touching itself, W5's F2 kind 5) are
    still accepted; FaceTess gives them no T(f). Close but unequal positions (W5's G2)
    are accepted too: the builder has no tolerance.
  - To find such a case, print the face's positions and the coedge's axis where the
    half-plane fails: the two axis points come out identical.

## The UV overlap test runs out of memory on stacked charts

- **Symptom:** uvlab aborted with "allocation error of size 3521751180 (Vector data)"
  while measuring Ace's `ArmSymbolMap` layout.
- **Cause:** that layout maps about 10 600 faces onto the same 0.1 × 0.1 square, so
  every pair of their boundary segments touches. The hits grow quadratically (about
  2 × 10⁸ in one grid cell), and `find_overlaps` stored all of them.
- **Fix / technique:** `OverlapOptions::max_hits_per_chunk` (8192) caps the hits per
  chunk of grid cells. A chunk that reaches the cap stops testing, and
  `OverlapReport::truncated_chunks` counts such chunks. The counts are then lower bounds,
  and containment isn't tested. The cap is per chunk, so the report still doesn't depend
  on the thread count. uvlab shows "+" after a truncated overlap count. To locate the
  dense cell, print the cell and its segment count when a chunk's hits pass a
  threshold.

## A UV debug golden changes after adding an overlay

- **Symptom:** after adding a field to `uv::debug::Overlays`, the golden
  `warped-charts-bare` changed and `test_reserved` found black pixels in a render that
  should have none.
- **Cause:** the tests build `Overlays` positionally (`Overlays{false, false, ...}`). A
  field inserted in the middle shifted every later value by one, and the last field
  (`pins`) fell back to its default, `true`. The pins' black borders were the black
  pixels.
- **Fix / technique:** add new `Overlays` fields at the end, and extend the positional
  initializers in `test_uv_debug_views.cc` to name every field. When a golden changes
  unexpectedly, write the views with `UBERTOPO_UV_DEBUG_DIR` and look before printing new
  goldens.

## Blender's unwrap warnings don't reach the Python script

- **Symptom:** `bpy.ops.uv.unwrap` returns `{'FINISHED'}` on a closed mesh, but the
  console shows "Warning: Unwrap failed to solve 1 of 1 island(s)". Python sees no
  report, and the island's UVs are left as they were before the call.
- **Cause:** in background mode Blender prints operator reports with C `printf` to the
  process's stdout. They never pass through Python's `sys.stdout`, and the C runtime
  buffers them when stdout is a pipe.
- **Fix / technique:** `tools/uv/blender_compare.py` redirects file descriptor 1 to a
  temporary file around the call (`os.dup2`), and flushes the C runtime's stdout before
  and after (`ctypes.CDLL("ucrtbase").fflush(None)` on Windows). The captured text goes
  into the results as the method's `warnings`, and uvlab shows it in the case note.

## A Blender pin doesn't keep its UV bit for bit

- **Symptom:** in W7's stored results, `pins_kept` is below `pins` for some layouts,
  even with Angle Based, where pins are hard constraints.
- **Cause:** Blender solves an island with a single pin without it and then translates
  the island onto the pin, which can round the pinned UV by an ulp (P7, S5 k=5, most
  .blend layouts). Minimum Stretch also moves every pin of an island it fails to solve
  (P1 kind=2, P6 targets=4).
- **Fix / technique:** none needed; it is Blender's behaviour. `test_uvlab_blender`
  checks that Angle Based and Conformal keep every pin within 10⁻⁶, and that the count
  of bit-exact pins, taken in our corner order, equals the script's count in Blender's
  loop order. The second check is what catches a corner-order mismatch.

## Other Blender API surprises (W7)

Found while writing `tools/uv/blender_compare.py`, against Blender 5.3:

- `Mesh.validate()` deletes faces it doesn't like (it is not a check). The script
  never calls it on the mesh it unwraps; it validates a copy only to report
  `validate_would_change`.
- The per-corner pin attribute `.pn.<map>` disappears after an edit-mode round trip
  when no corner is pinned. Call `MeshUVLoopLayer.pin_ensure()` before every write.
- Writing `loop_start` with `foreach_set` is enough to define the faces in Blender 5.x
  (faces are offsets); `Mesh.update(calc_edges=True)` builds the edges without merging
  vertices, so Blender's loop i is the export's corner i.
- `--factory-startup` still loads the default scene, whose cube is selected. Edit mode
  takes every selected mesh (multi-object editing), so the script removes every object
  before it builds a case.
- Minimum Stretch (SLIM) runs `iterations` steps (10 by default) and is not exact on
  planar charts: an angle p95 of about 10⁻³ on S1, where Angle Based and Conformal
  reach 10⁻⁶.

## blender-* runs are refused as "stale Blender data"

- **Symptom:** uvlab refuses `blender-abf` and the others on a generated case with
  "stale Blender data: the mesh changed since it was stored".
- **Cause:** the case's generator changed, so its `mesh_hash` (or its counts) no longer
  match `source/ubertopo/tests/data/uv/blender/manifest.json`. The stored UVs are per
  corner, so they can't be applied to a different mesh.
- **Fix / technique:** regenerate with `node tools/uv/blender_compare.mjs --generated`
  and commit the data with the generator change. `test_uvlab_blender` fails on the same
  mismatch, naming the case.
- **The .blend meshes go stale too,** when a change to the builder or the reader changes
  which faces are built. W6's `DegenerateLoop` change did it to Nami, MakeHuman and Toon
  (18 refused runs in the blend report). Their data is local, so no test catches it:
  regenerate with `UBERTOPO_BLEND_DIR=... node tools/uv/blender_compare.mjs --blend` after
  any such change.

## Blender's unwrap of an n-gon measures far from exact on a face that should be

- **Symptom:** a `blender-*` run on one large or non-planar n-gon shows distortion or
  flips that theory rules out: F5's planar 1000-gon flips 132 triangles under Angle Based
  and Conformal, and the wavy 64-gon flips 2 where the planar baseline flips none.
- **Cause:** Blender triangulates an n-gon itself before it solves, and its triangles
  differ from T(f)'s. The UVs come back per corner, and uvlab measures them on T(f)'s
  triangles. A map that is exact or injective on Blender's triangles need not be on ours:
  a non-planar face has a different shape on each triangulation. On the planar 1000-gon
  Blender's own solve isn't exact (angle p95 6.5·10⁻⁴), and that small error is enough to
  flip some of T(f)'s thin triangles.
- **Fix / technique:** don't use Blender's numbers as evidence on such faces (W8's table
  uses theory for F5). To compare like with like, triangulate the face before export.

## A translation probe isn't bit-identical although the translation is exact

- **Symptom:** translating a case by a representable power of two (N1, by 2²⁴) changes
  the normalized UVs in the last bits, in `double` and `float`, though every input
  coordinate moved exactly. `Lattice` keeps them identical.
- **Cause:** the chart's frame is centred on the mean of its positions
  (`chart_set.cc`). The sum of the translated positions rounds differently from the sum
  of the originals, so the centre moves by the translation plus a rounding error (N1's
  mean z, 57.375/81, translated by 2²⁴ rounds at 2⁻²⁸).
- **Fix / technique:** centre on a point that moves exactly with the chart: the box
  midpoint (min and max are exact), rounded to a coarse power-of-two grid. Phase 3's
  W10a does this. Any statistic that sums positions breaks bit-identity under
  translation.

## A solver reports "converged" on a stalled line search, or never converges on an exact chart

- **Symptom:** (found in review, before the solver exists) a relative-decrease test
  |ΔE| ≤ τ·E declares convergence after an iteration that made no progress, so the stall
  escalation never fires; and on a chart whose exact map has energy 0, the test becomes
  0/0.
- **Cause:** a line search that finds no decrease returns ΔE = 0, which passes any
  relative-decrease test. An exact chart's energy reaches 0 or a denormal.
- **Fix / technique:** check in order: non-finite values; an energy floor relative to
  the first iterate (2⁻⁸⁰); a small gradient; then a small but positive decrease together
  with a small gradient. An iteration without a decrease is a stall, never convergence
  (`uv/param/defaults.h`).

## Preconditioned CG is far slower than a direct solve on LSCM

- **Symptom:** Eigen's CG on LSCM's normal equations at 10⁵ triangles takes 7 000–12 000
  iterations and 19–78 s, against 0.5 s for a simplicial LDLᵀ. At a loose tolerance
  (2⁻²⁰) its solution is still up to 4.6 % off.
- **Cause:** LSCM's system with two pins is badly conditioned (κ grows with the mesh
  size), and IC(0) doesn't help on it: it took about as many iterations as Jacobi (more
  at the tighter tolerances), each about twice as expensive. The residual tolerance bounds the residual, not the error, which is up
  to κ times larger.
- **Fix / technique:** use a factorization; for very large charts, a better ordering
  and a supernodal factor (plan OI-UV-10). Measure a solution against a direct one, not
  only by its residual.

## A chart's centred positions change when the mesh is translated

- **Symptom:** under W3a's rule, a chart translated by a representable amount (N1
  against N2) could get different centred positions in the last bits, and so different
  frames and solver input.
- **Cause:** the mean of the vertices rounds differently after a translation, and so
  does p − centre.
- **Fix / technique:** centre on the box midpoint rounded to a power-of-two grid
  between E/16 and E/8 (`uv/param/frame.h`). A translation by a multiple of the step
  then moves the centre exactly, and p − centre is exact for both. `test_uv_classes`
  checks this bit for bit.

## A UV stage hangs on a case with thousands of charts

- **Symptom:** `test_uv_expect_lscm` ran for minutes on K1 at n = 100 (10,000 charts of
  two triangles) and grew to 1.6 GB. n = 10 took milliseconds.
- **Cause:** single stages (LSCM, Tutte) leave every chart centred at the origin,
  because packing comes later. The self-overlap test (`uv/metrics/overlap.cc`) bins
  boundary segments into one grid over the whole layout. With every chart on top of
  the others, all 30,000 segments fell into the same cells. With
  `between_charts = false` the inner loop still visited every pair in a cell and only
  then skipped the pairs from different charts: O(n²).
- **Fix / technique:** a cell's entries are in segment order, and segments are in
  chart order, so the inner loop stops at the first segment of another chart. K1 at
  n = 100 now takes about 8 s per coordinate type, most of it the evaluator's own
  overlap test across charts. To find a hang like this, put timing prints between a
  run's stages (build, chart set, solve, acceptance, evaluation). The step that grows
  with the chart count, not the triangle count, is the culprit.

## GMRES on Tutte's mean-value system stalls short of its tolerance

- **Symptom:** Tutte rejected G6 (seed 2, double) as NotConverged after 70 Krylov
  iterations. The residual relative to |b| fell to 4e-9 and stayed there, against a
  tolerance of 2^-40.
- **Cause:** the system's rows differ in scale by orders of magnitude, because
  mean-value weights go as 1 / edge length and G6 has very short edges. The residual
  relative to |b| has a rounding floor near eps |A| |x| / |b|. Two more effects made it
  worse:
  - stopping a restart on the Arnoldi estimate ended restarts early, because on an
    ill-conditioned system the estimate drifts from the true residual;
  - a normwise backward error with |A|_F was far too loose: it stopped at a relative
    residual of 1e-3, because the large rows dominate |A|.
- **Fix / technique:** stop on the componentwise backward error,
  max_i |r_i| / ((|A| |x|)_i + |b_i|), which reached 3e-12 here. Set the tolerance to
  2^-32, which is 2^8 below float's resolution, the precision the UVs are stored in.
  Drive the Arnoldi estimate 2^8 below the target within a restart. When an iterative
  solve stalls, print the true residual and the componentwise backward error at every
  restart. A stall in the first with progress in the second is a scaling problem, not
  a solver bug.

## ABF++ drives an angle toward 0 and stops short of its constraints

- **Symptom:** on T11's open boxes, D2's sphere with a hole of radius 0.01 and D6's cusp,
  ABF++'s angle stage used its whole budget (or stalled). Every step was cut by the
  angle guard, the smallest angle fell by a factor of 5 per iteration down to 1e-17,
  the constraint violation stayed at 0.046 (T11), and the reconstruction's LDLT then
  reported its system singular ("the LSCM solve failed").
- **Cause:** ABF's energy has no barrier at 0, and on these charts its constrained
  minimum lies at an angle of 0. Each Newton step asks for a negative angle; the guard
  (`max_step`, which keeps angles in (0, pi)) allows 80 % of the way, so the angle
  decays geometrically while the step's other components barely move. Adding the
  constraints' projected curvature to the Hessian (an experiment) brought the violation
  down to 4e-8 on T11, but the angle still went to 0, so it is the problem, not the
  solver. A law-of-sines frame from such angles is near-degenerate, and its conformal
  coefficients grow as 1/sqrt of its sines, so the reconstruction's matrix looked
  singular to the pivot test.
- **Fix / technique:** the reconstruction keeps a triangle's 3-D frame when its solved
  angles would make a near-degenerate frame, so the chart gets finite UVs and is
  rejected NotConverged, for W13's chain. To see where an SQP solve goes, print per
  step the multipliers' max norm, the stationarity, |p|, the smallest variable and
  |C|: a variable shrinking by a constant factor while |C| stays put is a guard-bound
  iteration chasing a minimum on the boundary.
- **Since W11b:** the angle stage stops as soon as a triangle's angles would make a
  near-degenerate frame (NotConverged, "an ABF++ angle collapsed ..."), after 6–19
  iterations instead of 25–30, before the reduced matrix needs regularizing. To see
  the old run, set `AbfOptions::stop_on_collapse` to false.

## A UV test or uvlab exits with code 127 and "allocation error"

- **Symptom:** `test_uv_expect_tutte`, its `--long` variant or `ut_uvlab` stops
  partway with `allocation error of size 2424060008 (Vector data)` (or a smaller
  size) and exit code 127. The same binary passed minutes earlier.
- **Cause:** the machine's commit charge, not the code. The run makes one 2.4 GB
  allocation, and other worktrees' builds and UV tests running at the same time had
  left about 2 GB of commit free. A binary from before the change failed the same
  way at that moment, which ruled out the change.
- **Fix / technique:** check free commit, not free RAM:
  `(Get-CimInstance Win32_OperatingSystem).FreeVirtualMemory` (in KB). Rerun when
  it is several GB above the failing size. To separate pressure from a real bug,
  run a known-good binary under the same load.
- **Under ctest** the same failure can show as `Exit code 0xc0000409` (`abort()`,
  fast-fail code 7 in the Application event log), with the allocation message only in
  `Testing/Temporary/LastTest.log` or with `--output-on-failure`. At `-j4` the short
  suite's family tests run together, and the 2.4 GB allocation fails when 9 GB of
  commit is free (seen 2026-12-06); at `-j2`, or alone, they pass.

## A flip-guarded ARAP line search flips a good triangle

- **Symptom:** `test_uv_flip_guard`'s guarded ARAP solves (Newton, L-BFGS and gradient
  descent under litestl's `FlipGuard2d`) flipped 6 good triangles in 15 solves, even
  though `max_step` matched the exact root of det J(x + t·dx) on every built triangle.
  The final dets were clearly negative (down to -0.15), so it wasn't rounding at the
  end. Guarded symmetric Dirichlet never flipped.
- **Cause:** ARAP has no barrier at zero area. When the energy keeps pulling a
  triangle toward a flip, each line search stops at 0.8 of the guard's limit, so det
  shrinks geometrically until it rounds to 0 or below. `FlipGuard2d` then counts the
  row as already invalid and sets no limit for it, and the next step carries the
  triangle well past zero. Symmetric Dirichlet's energy is infinite at zero area, so
  its line searches back off long before det gets that small.
- **Fix / technique:** a margin per guard row. W12 built it as UberTopo's own guard
  kind, `UvFlipGuard`; it has since moved into litestl's `FlipGuard2d` (litestl PR #35,
  `uv/param/guard.h`). Each row has a margin (`kGuardMargin` times its rest 2A), and the limit is the root
  of det − margin. A row already at its margin blocks any step that shrinks det
  (limit 0), and only a row with det ≤ 0 counts as invalid. The test also runs the
  same guard with every margin 0 on the same solves and prints its flips. To find which rows a guard lets
  through, put a witness guard kind in the problem: one that records any row with
  det ≤ 0 at any point the solver evaluates. Then print each hit row's class and its
  det at the start and at the end.

## ARAP's pin similarity, fitted to a reflected layout, gives the wrong scale

- **Symptom:** P4 (pins that demand a reflection) failed ARAP's Exact entry with a max
  log2 sigma of 1.08. LSCM solved the same chart exactly.
- **Cause:** ARAP fits the pins' similarity to an LSCM layout to choose its target
  scale. The fit used the layout with v already negated for the mirrored solve. An
  orientation-keeping similarity can't map a reflected layout onto the pins, so the
  least-squares fit shrank the scale.
- **Fix / technique:** fit the similarity in the chart's own orientation, the way
  LSCM's reflection test does, and negate v only for the solve. When a mirrored chart
  is wrong by a constant factor, check which steps see v negated.

## Tutte+SD takes half an hour on a chart of 10⁶ triangles

- **Symptom:** `test_uv_expect_tutte_sd --long` takes about two hours. Z1 takes 6–22 s
  a run at 10⁵ triangles but 461–2,344 s at 10⁶.
- **Cause:** Newton's numeric LDLᵀ factorization, once per iteration, takes 97–99 % of
  the solve. litestl's LDLᵀ is simplicial (a scalar scatter loop). At 10⁶ it does
  Σ (column count)² ≈ 1.4·10¹¹ multiply-subtracts a factorization, which takes 52–69 s.
  The symbolic analysis is not redone: `Solver` runs AMD and the elimination tree
  once per solve. The iteration count multiplies that cost. From Tutte's circle, a
  square chart's compressed triangles sit on SD's σ⁻² wall, where a full Newton step
  only moves σ to 4σ/3. The energy then falls by about half per iteration, for 17 of
  21 iterations at 10⁵.
- **Fix / technique:** print each `StrategyReport` (seconds, factorizations,
  backtracks, steps_capped, energy_trace). Time the kernels again at the final
  iterate through `Solver::assembler()`. Factor `assembler().matrix()` with a
  separate `Ldlt`, and read `nnz_l()` and Σ (column count)² from `l_col_ptr()`. An
  energy trace that halves with no backtracks and no caps means the start, not the
  line search or the guard, sets the iteration count. Starting from LSCM's layout,
  when it has no flips, took the grid from 21 Newton iterations to 1, but that
  changes results. See "Tutte+SD performance" in
  `plans/2026-12-03-uv-phase3-built.md`. The owner approved the LSCM start
  on 2026-12-05 (built log, "Tutte+SD LSCM start").

## A benchmark linked against sculptcore's SuiteSparse fails to start, or OpenMP aborts

- **Symptom:** an offline benchmark built with clang-cl against the SuiteSparse 7.12
  and OpenBLAS static libraries in `sculptcore-deps/windows/clang-22-x64/relwithdebinfo`
  links, then fails to start from Git Bash with "error while loading shared libraries:
  libomp.dll". Pinned to one core (process affinity set after the start), it aborts
  with "OMP: Error #135: Cannot set thread affinity mask".
- **Cause:** CHOLMOD and OpenBLAS are built with OpenMP (`USE_OPENMP=ON`), so the
  executable needs LLVM's `libomp.lib` at link time and `libomp.dll` at run time.
  Neither is on the default paths. libomp also pins its own threads, and that fails
  once the process's affinity mask has been changed under it.
- **Fix / technique:**
  - Link `cholmod_static.lib`, `amd_static.lib`, `camd_static.lib`,
    `ccolamd_static.lib`, `colamd_static.lib`, `suitesparseconfig_static.lib`,
    `openblas.lib` and `<VS>\VC\Tools\Llvm\x64\lib\libomp.lib`, with `/MD`. Include
    `suitesparse/include/suitesparse`. No defines are needed.
  - Copy `<VS>\VC\Tools\Llvm\x64\bin\libomp.dll` next to the executable.
  - Set `KMP_AFFINITY=disabled` before running a pinned process.
  - Thread counts: call `openblas_set_num_threads(T)` and `omp_set_num_threads(T)`,
    and set `cholmod_common::nthreads_max`.
  - These libraries are for offline measurement only (W9b). Never add them to a
    CMakeLists in the repo.

## ARAP's global step costs as much to factor as LSCM

- **Symptom:** on Z1 at 10⁵ triangles, the matrix of ARAP's local/global step had the
  same n, nnz and nnz(L) as LSCM's (101 248 unknowns, 9.1 M entries in L with AMD), not
  those of a scalar Laplacian (49 729 unknowns, 2.2 M).
- **Cause:** the solver core assembles every problem with d × d blocks per vertex pair
  (`Problem(n, 2)`), so ARAP's matrix is L ⊗ I₂ stored with its u–v couplings as
  explicit zeros (all 352 572 of them). The symbolic analysis sees the zeros as
  entries, which multiplies the factorization's work by about 8. LSCM's matrix is the
  same apart from its boundary: its interior u–v couplings cancel exactly on a flat
  chart and to below 2⁻⁴⁰ of the largest entry on a curved one.
- **Fix / technique:** count a matrix's explicit zeros, and its u–v entries by the
  parity of row and column (fixed variables are whole blocks, so parity holds). Fixed
  in W9b step 6: `UvLinearSolver`'s scalar mode (`uv/param/linear.h`) factors L alone
  and solves u and v as two right-hand sides. `ArapTrail::local_global_scalar` and
  `LinearStats::scalar_fallbacks` say whether it was used. See
  `research/uv-xl-factorization.md`.

## `Ldlt` reports `Singular` on a healthy SD Hessian under another ordering

- **Symptom:** Tutte+SD's first Newton Hessian on Z1's grid at 10⁶ factors with AMD
  and METIS orderings, but `Ldlt` (and a supernodal prototype) report `Singular` at the
  same step under a nested-dissection ordering. `LdltInfo` names a pivot of 1.57.
- **Cause:** the pivot test is relative to the largest diagonal entry
  (`pivot_rel · max |a_ii|`, 2⁻⁴⁰). At Tutte's start the squashed triangles near the
  square's corners give a few hundred diagonal entries up to 1.8·10¹² (median 23), so
  the threshold is 1.64. The rejected pivot's row has a_kk = 8.95: nothing singular
  about it. Under AMD the smallest pivot is 1.92, which passes by 17 %.
- **Fix / technique:** print `LdltInfo` (step, row, value, threshold, max_diag) and
  compare the pivot with its own row's diagonal, not with the threshold. Check the
  diagonal's range (min, median, max) before trusting a `Singular` on a barrier-like
  energy. Not fixed: a per-column test is proposed in
  `research/uv-xl-factorization.md` §7.2.

## A nonlinear solve from an almost exact start stalls at its minimum

- **Symptom:** with Tutte+SD starting from LSCM's layout, S3 (a developable cone) in
  float is rejected NotConverged. Its energy goes from 4.9·10⁻¹⁵ to 3.4·10⁻¹⁵, the same
  final energy the solve from Tutte's start reaches and accepts. Newton, L-BFGS and
  gradient descent all end Stalled.
- **Cause:** float input makes the cone only nearly developable, so SD's minimum is
  about 3·10⁻¹⁵, not 0, and lies above the absolute energy floor (`kNlEnergyFloor`
  times the weighted area). LSCM's layout is already at that minimum up to rounding,
  so the first gradient is tiny, and the relative test (`kGradRel`, 2⁻³⁰ of the first
  gradient) asks for a gradient below the rounding noise of its own evaluation. From
  Tutte's start the first gradient is large, and the same test passes.
- **Fix / technique:** print the trail (`test_uv_expect_tutte_sd --trail --case S3`)
  and compare the start and final energies with `--start tutte`. A start energy within
  a small factor of the final one, with every strategy stalled, means the relative
  tests can't pass, not that the solve failed. Tutte+SD solves such a chart again from
  Tutte's start. An absolute gradient floor (`ConvergenceOptions::grad_floor_abs`)
  would also fix it, but needs a scale for SD's gradient, which W12 never chose.

## A chart flips between accepted and rejected when the solve changes by rounding

- **Symptom:** after a change that moves a layout only by rounding (another
  elimination order, 1.5·10⁻¹⁵ of the layout's size), T4 kind=0 is rejected as "the
  chart overlaps itself" by LSCM and ARAP, where it was accepted before.
- **Cause:** the case sits on acceptance's boundary by construction. T4 kind=0 is a
  bow-tie pinched at a vertex, and the pinch is two UV vertices that the exact layout
  puts at the same point. In float they land about 10⁻¹⁵ apart, and acceptance's exact
  touch test (`uv/metrics/overlap.h`) fires when one lies on a boundary segment through
  the other. Which side of the segment it lands on is decided by the last bits of the
  solve.
- **Fix / technique:** list pairs of UV vertices closer than about 10⁻⁴ and print
  their float bits (`%a`) under both solves. Two vertices meant to coincide, sitting a
  few 10⁻¹⁵ apart, mean the verdict is rounding, not a regression. Such cases can't be
  oracle cases for a test that asserts the same acceptance. W14's cuts are what should
  resolve T4.

## `drop_zeros` makes the sphere's LSCM factor bigger

- **Symptom:** with `SupernodalOptions::drop_zeros` on, LSCM on Z1's grid at 10⁶ stores
  42 % fewer entries in L (1.10·10⁸ to 6.4·10⁷) and runs in 5.7 s in place of 8.3 s
  (one thread). On the sphere it stores 7 % more (9.9·10⁷ to 1.06·10⁸), the analysis
  takes 8.1 s in place of 3.3 s, and the stage 13.2 s in place of 7.7 s.
- **Cause (likely):** the orderings compress rows with identical patterns into
  supervariables. Without dropping, every vertex's u and v rows share a pattern (full
  2 × 2 blocks). On the sphere only about a third of the u–v couplings are exact zeros,
  so dropping them leaves u and v with different patterns: the compression is lost,
  and the ordering works on twice the rows and finds a worse one. On the grid every
  interior coupling drops, which keeps the pairs alike and removes a third of A.
- **Fix / technique:** compare `LinearStats::nnz_l` and the analysis time with and
  without the option (`bench_uv_xl --drop-zeros`). W9b step 6 leaves it off for LSCM.

## The UV stages see a random vertex numbering, whatever the mesh's order

- **Symptom:** relabelling a test mesh's vertices and reordering its polygons at random
  doesn't change the factor's size under AMD (9.560·10⁶ against 9.557·10⁶ entries for
  LSCM on Z1's grid at 10⁵), although AMD depends strongly on the numbering.
- **Cause:** the builder fills every domain in sorted persistent-ID order
  (`topo/builder.h`), and the test meshes derive IDs by hashing indices
  (`tests/support/uv_mesh.h`). A chart's UV vertices are numbered by first appearance
  over its faces in row order (`uv/chart/chart_set.h`), so the numbering is
  effectively random from the start.
- **Fix / technique:** when choosing between orderings for UV systems, use litestl's
  shuffled measurements, not its row-major ones: UberTopo never hands a solver a
  structured numbering.

## One chart's truncated overlap test rejects every chart of a stage

- **Symptom:** a chart whose own boundary is clean is rejected "the chart overlaps
  itself" by a stage, but accepted when the stage runs on it alone.
- **Cause:** acceptance (`uv/param/accept.cc`) runs one overlap test over the whole
  chart set and reads its `overlap_truncated` once. If any chart's test hits the
  per-chunk hit cap, every solved chart of that run is rejected Overlaps.
- **Fix / technique:** test the chart with `find_chart_overlaps` on its own UVs. The
  fallback chain (`uv/param/chain.h`) does this for every Overlaps rejection and re-runs
  a leaked chart alone (`ParamReport::leak_reruns`), so one chart can't push another
  down the chain. `accept.cc` itself is unchanged, so the single stages still behave
  this way.

## A fallback-chain test reports fewer attempts than steps it stubbed

- **Symptom:** with the same stub method at steps 1, 2 and 3, a chart has two attempts,
  not four, before step 4.
- **Cause:** the chain skips a step whose method is the same object as an earlier
  step's (so requesting LSCM doesn't run LSCM twice).
- **Fix / technique:** give each stubbed step its own instance.

## A composed `UvTestMesh` won't build (`build_complex` returns false)

- **Symptom:** a test mesh made by copying one mesh and appending another's polygons
  fails to build, with no other message; the pipeline under test reports nothing.
- **Cause:** `UvTestMesh::layout()` stores one UV per corner that exists when it is
  called. Copying a mesh copies its layout; the appended polygons' corners have no UV
  slot, and `build_complex` rejects the size mismatch.
- **Fix / technique:** clear the copied `layouts` and call `layout()` again after the
  last polygon (`both()` in `tests/test_uv_cuts.cc`).

## Cutting a closed chart along one edge leaves it closed

- **Symptom:** a cut pass adds a seam to a closed chart (a tetrahedron, or any chart
  whose two farthest vertices are adjacent), but the rebuilt chart is still `Closed`,
  and the next pass picks the same edge.
- **Cause:** a one-edge slit's two sides share their UV vertices at both ends, so the
  chart set's topology (χ, boundary loops) doesn't change.
- **Fix / technique:** `plan_cut` extends a one-edge path by one more edge from its far
  end; a cut pass counts as progress only if it adds a new edge
  (`uv/chart/cut.cc`, `uv/seam_pipeline.cc`).

## The seam pipeline's long sweep spends 50 s on one case

- **Symptom:** `test_uv_expect_unwrap --all` takes about a minute, 52 s of it on K1 n=100.
- **Cause:** K1 n=100 has 10⁴ one-face charts, and ABF++ (step 1) is slow on that many
  tiny charts: `test_uv_expect_abf --case K1` takes 20–27 s per coordinate type on its
  own. This predates W14; the pipeline adds little on top.
- **Fix / technique:** none in W14. The full sweep runs under the `long` label; the short
  test runs a list of small cases (`kShortCases`).

## Automatic charting gives different chart counts in double, float and Lattice

- **Symptom:** `test_uv_expect_auto` reports 7 charts for C4's cylinder in double and 6
  in float and Lattice (the sphere and torus differ likewise).
- **Cause:** on a symmetric mesh many growth costs tie exactly in double. Ties break by
  persistent-ID rank, but in float or Lattice the positions round differently, so costs
  that tied now differ in the last bits and the heap takes faces in another order.
- **Fix / technique:** none needed: each run is deterministic for its coordinate type.
  Compare counts per type, not across types; `test_uv_expect_auto` prints each.

## A pin in a test mesh has no effect

- **Symptom:** a test sets `UvTestLayout::pin[c] = 1` on a mesh whose layout came from
  `UvTestMesh::layout()`, but the chart set reports no pinned UV vertex (W15b's pinned
  merge test saw `MergeReport::excluded` 0).
- **Cause:** `layout()` fills every corner's UV with `uv::unset_uv()`, and a pin whose
  target is unset is ignored (`ChartInfo::pins_ignored`), not applied.
- **Fix / technique:** give the pinned corner a UV as well (`l.uv[c] = float2(...)`).

## Packed charts take one texel more than their size
- **Symptom:** K1's 10⁴ unit squares packed at 4096 with padding 4 wasted 0.275 of the
  page, where 36-texel squares on a 40-texel pitch should waste 0.23; the density was
  34.9 texels a metre, not 35.9.
- **Cause:** each chart was rasterized with its box minimum at 0. With a coverage margin
  e > 0, pixel −1 (the square [−1, 0)) grown by e then meets the chart, so every mask was
  ⌈s + e⌉ + 1 texels wide instead of ⌈s + 2e⌉.
- **Fix / technique:** move each chart so its box minimum sits at (e, e) before
  rasterizing (`chart_mask` in `uv/pack/pack.cc`); integer offsets then move the mask
  exactly. Found by comparing the measured density with the pitch arithmetic.

## The packing scan spends seconds on a few large charts
- **Symptom:** K5's 11 charts at 4096 texels took 14 s a run to pack.
- **Cause:** `find_first` tested a candidate's mask rows from the bottom; for large charts
  the collision is often near the top, so each skip cost hundreds of row tests.
- **Fix / technique:** test the row that collided last first (`hot` in
  `uv/pack/place.cc`); the order of the tests doesn't change the answer. 0.8 s a run.

## A loop-head rotation changes the cut on a closed chart (W18)
- **Symptom:** `test_uv_probes`, C2 kind=2 (the holed torus): rotating each loop's first
  corner (`uvprobe::rotated_loop_heads`, IDs kept) gave the same chart count and steps
  but a different set of cut edges and UVs 0.76 of the chart's diameter apart.
- **Cause:** `ChartSet` numbers UV vertices in order of first appearance over the
  corners, and a loop's corner order follows its head. `uv/chart/cut.cc` keyed and
  sorted the chart graph's edges by those indices, so the cotree's BFS and the
  adjacency order followed the loop heads, not the persistent IDs (§4.4).
- **Fix / technique:** key the edges by their ends' ranks (persistent ID, then index).
  In general, treat chart-local UV vertex indices as order-dependent: any tie-break or
  traversal order over them must go through `uv_id`. The probe matrix's "E" (added
  seams differ) finds this class of bug; "T" (T(f) triangles changed) separates it
  from a change of triangulation.

## A 180-degree rotation changes T(f) on planar rectangles (W18, not fixed)
- **Symptom:** `test_uv_probes`, C2 kind=1 (an open cylinder of planar rectangles): the
  probe (−x, −y, z) changes every face's T(f) diagonal (64 triangles), and the pipeline
  then ends with 2 charts at step 1 instead of 1 at step 3.
- **Cause (likely):** T(f) comes from `geom::triangulate_poly` in the face's projection
  axis (`FaceTess`), whose 2-D picture an exact rotation mirrors or turns, so it can
  pick the other diagonal. A rectangle's two diagonals tie in the 3-D Delaunay test
  (its corners are cocircular), so the overlay's flips (`tess_overlay.h`, strict test)
  leave either one; only the operator could change, and T(f), the judge set, never
  does.
- **Technique:** an axis map is exact, but T(f) of cocircular faces is not invariant
  under it, so a different chart outcome there is a tessellation tie, not rounding.
  Reported to the owner (W18's built log), not fixed.

## Feedback splits still follow the loop heads after W18b (accepted as a tie effect)
- **Symptom:** `test_uv_probes_long`, the loop-head probe: 22 runs (T2, D2, D4, D6, C4,
  Z1) keep their chart counts and steps but split along different edges ("E" in the
  matrix, UVs 0.5–1 of the chart's diameter apart); D6 h=4 double goes from 55 to 36
  charts.
- **What W18b ruled out:** `plan_split` now sums each face's corners in vertex-ID order
  and adds the face graph's edges in edge-row order, so its centroids, weights and
  adjacency no longer depend on the loop heads. That removed 2 of W18's 24 runs (D5),
  not the rest.
- **Likely remaining sources (not verified, not fixed; the owner allowed one attempt):**
  - the pinch pass in `plan_split` walks the chart's UV vertices in chart-local order
    (first appearance over the corners, so by the loop heads) and relabels faces as it
    goes, so the walk order can change the result;
  - the worst-area seed and the overlap faces come from the solver's UVs and metrics,
    which differ by rounding under the loop heads, and a grid has many exact ties for
    the worst score.
- **Technique:** to find which, rerun one case (`test_uv_probes --all --case D4 -v`)
  with the split's seeds and labels printed on both sides; the first differing stage
  is the source.

## A benchmark runs 2–2.5 times slower than the same code did days before (W19)

- **Symptom:** `bench_uv_xl --stage lscm --kind sphere --threads 1 --kernel sse2` took
  18.4 s on 2026-12-08, against 7.7 s for the same stage, binary options and litestl
  solver on 2026-12-06 (built log, W9b step 6). The threaded run was slower by the same
  factor (8.2 s against 3.5 s). The machine was idle (no other process above 1 % CPU),
  on AC power, and High priority changed nothing.
- **Cause:** not found. The code is the same (no change under litestl `solve/` since),
  so it is the machine's state (the hybrid CPU's clocks or core placement, the power
  plan). The reported clock was the 2.1 GHz base.
- **Technique:** before comparing a benchmark with an older figure, rerun the older
  figure's own command as a calibration in the same session, and record both. Compare
  figures only within one session; across days, compare ratios to the calibration run.

## uvlab's `timing.json` gave 0 ns for the `unwrap` and `auto` runs (W19)

- **Symptom:** the phase timers summed to a fraction of the lab's total on the .blend
  meshes; the missing time was in the pipeline runs, whose `ns` was 0.
- **Cause:** `run_pipeline` hands `run_one` a precomputed `MethodOutput`, and only
  `run_method` sets `MethodOutput::ns`.
- **Fix:** `run_pipeline` times `unwrap_auto` and sets `mo.ns` itself.

## Packing at a high density uses gigabytes (2026-12-20)

- **Symptom:** `pack()` at a fixed density that makes one chart far larger than a page takes memory and time that grow
  with the density. Found by reading the code, not by a test.
- **Cause:** a chart was rasterized at full scale, one run per texel row and triangle, before anything asked whether
  it fits a page.
- **Fix:** `over_page` compares the chart's box with the page first. `test_dcc_unwrap` packs at 10⁶ texels per unit.

## An Auto-mode unwrap's layout rebuilds to different charts (W17)

- **Symptom:** after `unwrap` in Auto mode, the chart set rebuilt from the written layout (Seams mode) had different charts from the unwrap's own result.
- **Cause:** `write_added_seams` set the seams that automatic charting added, but left the layout's old seams, which Auto mode had ignored. The old seams still cut the rebuild.
- **Fix / technique:** the write clears the seams the unwrap replaces (every edge whose coedges all lie on the final chart set), then sets the added ones (the seam rule in `uv/api.cc`). An edge with a coedge outside the final set keeps its bit, since a chart the unwrap did not touch may rely on it. With `write_added_seams = false`, Auto mode clears nothing, so the rebuild check cannot hold there.

## A probe that permutes a test mesh changes its IDs too (W18)

- **Symptom:** a probe that moves a test mesh's positions or polygons also changed the persistent IDs, so its UVs differed for a reason the probe did not intend.
- **Cause:** `build_complex` derives each element's ID from its index (`derive_generator(root, "v", i)`), and the pipeline breaks ties by ID.
- **Fix / technique:** `UvTestMesh` takes optional `vert_key` and `face_key` vectors. `permuted_positions` and `permuted_polygons` fill them, so IDs follow the elements (`tests/support/uv_probe.h`). The `renumber_ids` flag is only for the probe that deliberately changes IDs.

## A merge pass joins a cube's flat sides into a cross

- **Symptom (predicted in the W15b plan review, then ruled out by the rule):** with merging on, the six planar sides of a cube would merge into a cross, and C4's cube entries (`Charts <= 6`, `Exact`) would fail.
- **Cause:** a fold between two flat charts is developable, so a solve of the union is accepted within the bound even though the union is not flat.
- **Fix / technique:** two coplanar charts merge only into a coplanar union, which `chart_is_coplanar` decides with no solve. Counted as `MergeReport::rejected_fold`. A coplanar chart may still merge into a curved one.

## A pin on a flat chart has no effect in Auto mode

- **Symptom:** a chart with a pinned UV vertex lies wherever the planar projection puts it, not where the pin asks.
- **Cause:** the planar fast path (`PlaneMethod`) and the projections of steps 4 and 5 ignore pins. Acceptance measures the chart normalized, so it does not notice.
- **Fix / technique:** the pipeline leaves a chart with any pinned UV vertex out of the fast path (`ChainOptions::planar` stays 0 for it). Tutte+SD at step 4 still keeps pins; the report counts the pinned faces projected by a projection.

## A very large chart among many small ones factors on one thread

- **Symptom:** a stage with more than 16 charts, one of them huge, is slow at 12 threads, while the same chart alone is fast.
- **Cause:** `run_single_stage` solves charts in `parallel_for_chunks`, 16 charts a chunk. A chunk that runs on a pool worker runs litestl's loops serially, so the huge chart's factorization gets one thread. With 16 charts or fewer, the calling thread runs the single chunk and the factorization is parallel.
- **Fix / technique:** not built (W9b step 6, owner decision 4). The proposed fix solves charts above a size limit on the calling thread before the rest; it changes no bits.

## ARAP stays near 6 s after the scalar mode

- **Symptom:** on Z1's sphere at 10⁶ triangles, ARAP's local/global stage takes 6.1 s at one thread, against a 5 s target for the scalar Laplacian.
- **Cause:** the scalar mode cuts the factorization and the two-column solve (0.94 s and 0.066 s an iteration). What remains is `Solver::prepare` (1.41 s), which assembles the 2 × 2 pattern, the analysis (0.68 s), and the local step with the 2 × 2 energy and gradient (about 0.09 s an iteration).
- **Fix / technique:** not built. The owner accepted 6.1 s against the 15 s target (W9b step 6, decision 1). A scalar local/global loop in UberTopo, with ARAP's rotations fitted by its own code, would remove `prepare`'s 2 × 2 assembly.

## The UV family tests take minutes, and ASan jobs time out

- **Symptom:** under `gcc-asan`, five family `_long` tests and the short `test_uv_expect_tutte` hit the 1,800 s timeout. The other family short tests took 1,000–1,600 s.
- **Cause:** K1 at n = 100 (10⁴ charts of two triangles) was 88–93 % of each family short test. The cost is about 2.5 ms per chart, in every family and type, and was not profiled to find the stage.
- **Fix / technique:** the family short tests leave K1 n = 100 to their `_long` twins (`family_long_point` in `uv_family_test.h`), and the sanitized presets exclude label `long`. To find a heavy point, run the test with `-v`, which prints each run's time.

## A leak report under LSan in the long overlay and UV case tests (open)

- **Symptom:** `gcc-asan` reports 224 bytes in 4 allocations in `test_tess_overlay_long` and `test_uv_cases_long`.
- **Cause (suspected, not confirmed):** `TessCache::build_from`'s per-band staging vector (`topo/tess_cache.cc`, `stage<double>`), allocated on a pool worker, looks like a thread-local buffer that is never freed at exit. It is not a UV bug.
- **Fix / technique:** none yet. Listed as open in [todos.md](../todos.md).


