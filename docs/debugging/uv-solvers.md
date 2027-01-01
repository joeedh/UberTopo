# Debugging: UV solvers

Part of [the UV debugging guide](../debugging-uv.md): LSCM, ABF++, ARAP and Tutte+SD, factorizations, preconditioners and line searches.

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
- **Cause:** float input makes the cone only nearly developable. SD's minimum therefore stays
  at about 3·10⁻¹⁵ instead of reaching 0, and that minimum lies above the absolute energy floor (`kNlEnergyFloor`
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

## `drop_zeros` makes the sphere's LSCM factor bigger

- **Symptom:** with `SupernodalOptions::drop_zeros` on, LSCM on Z1's grid at 10⁶ stores
  42 % fewer entries in L (1.10·10⁸ to 6.4·10⁷) and runs in 5.7 s in place of 8.3 s
  (one thread). On the sphere it stores 7 % more (9.9·10⁷ to 1.06·10⁸), the analysis
  takes 8.1 s in place of 3.3 s, and the stage 13.2 s in place of 7.7 s.
- **Cause (likely):** the orderings compress rows with identical patterns into
  supervariables. Without dropping, every vertex's u and v rows share a pattern (full
  2 × 2 blocks). The sphere has exact zeros in only about a third of its u–v couplings. Dropping those
  zeros gives the u rows and v rows different patterns. The orderings then lose the compression,
  process twice as many rows and find a worse ordering. On the grid every
  interior coupling drops, which keeps the pairs alike and removes a third of A.
- **Fix / technique:** compare `LinearStats::nnz_l` and the analysis time with and
  without the option (`bench_uv_xl --drop-zeros`). W9b step 6 leaves it off for LSCM.

## A very large chart among many small ones factors on one thread

- **Symptom:** a stage with more than 16 charts, one of them huge, is slow at 12 threads, while the same chart alone is fast.
- **Cause:** `run_single_stage` solves charts in `parallel_for_chunks`, 16 charts a chunk. A chunk that runs on a pool worker runs litestl's loops serially, so the huge chart's factorization gets one thread. With 16 charts or fewer, the calling thread runs the single chunk and the factorization is parallel.
- **Fix / technique:** not built (W9b step 6, owner decision 4). The proposed fix solves charts above a size limit on the calling thread before the rest; it changes no bits.

## ARAP stays near 6 s after the scalar mode

- **Symptom:** on Z1's sphere at 10⁶ triangles, ARAP's local/global stage takes 6.1 s at one thread, against a 5 s target for the scalar Laplacian.
- **Cause:** the scalar mode cuts the factorization and the two-column solve (0.94 s and 0.066 s an iteration). What remains is `Solver::prepare` (1.41 s), which assembles the 2 × 2 pattern, the analysis (0.68 s), and the local step with the 2 × 2 energy and gradient (about 0.09 s an iteration).
- **Fix / technique:** not built. The owner accepted 6.1 s against the 15 s target (W9b step 6, decision 1). A scalar local/global loop in UberTopo, with ARAP's rotations fitted by its own code, would remove `prepare`'s 2 × 2 assembly.
