# Factorizing very large UV charts (W9b step 1)

Research note for W9b of [plan 2026-12-03-uv-phase3](../plans/2026-12-03-uv-phase3.md)
and OI-UV-10 of [plan 2026-12-02-uv-generation](../plans/2026-12-02-uv-generation.md).
Measured 2026-12-05 on branch `w9b-measure` (master e5e3735, litestl 36a86c2).

The owner chose (OI-UV-10, 2026-12-05) a nested-dissection ordering and a supernodal
LDLᵀ, written in litestl, deterministic in `Strict` mode. This note measures what each
buys on UberTopo's own matrices, and proposes the design, the steps and the XL targets.
Nothing was built in litestl.

Status (2026-12-08): the design was built afterwards. litestl has `SupernodalLdlt` and
nested dissection (`solve/supernodal.h`, `solve/nd.h`), and every UberTopo UV stage
factors through it since W9b step 6 (2026-12-06). The owner's answers to §10 and the
measured XL results are in the phase-3 plan's W9b.

## 1. Summary

- **At 10⁶ triangles, the factorization can go from about 65 s to about 5 s on one
  thread, deterministically.** On Z1's flat grid (LSCM, n = 1.0 M), single-threaded:
  - litestl's simplicial `Ldlt` with AMD (today): 65 s; Eigen's: 62 s;
  - the same `Ldlt` with a nested-dissection ordering: 24 s (**the ordering alone,
    2.8×**). The work (Σ c², §3) falls from 1.40·10¹¹ to 5.55·10¹⁰;
  - a supernodal multifrontal prototype with AMD: 12 s (**the supernodal factorization
    alone, 5.4×**);
  - both: 5.1 s (SSE2) or 4.3 s (AVX2, the same bits) (**13–15×**);
  - CHOLMOD supernodal with METIS and OpenBLAS (FMA and a tuned BLAS, so its bits depend on the
    machine): 2.1 s.
- **Deterministic parallelism works:** the prototype's factor has the same hash at 1, 2,
  4, 8 and 16 threads, and with SSE2 or AVX2. 16 threads take it from 5.1 s to 1.2 s.
  CHOLMOD's best on this machine is 1.8 s, at 8 threads.
- **The prototype ordering is close to METIS on the flat grid (within 5 % of its work)
  but not on the sphere (27–47 % more).** The litestl version needs separator
  refinement (§8.7 step 1).
- **Two problems outside the factorization showed up (§7):**
  - ARAP's global matrix is L ⊗ I₂ stored with explicit zeros, which makes it cost as
    much as LSCM's, about 8× the scalar Laplacian.
  - litestl's `Singular` test is relative to the largest diagonal. On the SD Hessian at
    10⁶, whose diagonal spans 7 to 1.8·10¹², it rejects a healthy pivot under the ND
    ordering. AMD passes with 17 % to spare.

## 2. The matrices

Z1 in double. Kind 0 is the flat grid: 224² vertices at 10⁵ triangles, 707² at 10⁶.
Kind 1 is the sphere of radius 64 cut pole to pole, with 158 and 500 bands. Each matrix
is the one the code factors, as assembled: upper triangle, fixed variables removed.

| Name | Where it is built | Unknowns | Factored |
|---|---|---|---|
| `lscm` | `uv/param/lscm.cc`, `solve_lscm`: `LscmKind` in a `Problem(n, 2)`, two pinned blocks fixed; the `Direct` strategy's Hessian | 2 per vertex | once |
| `arap` | `uv/param/arap.cc`, step 3 (local/global): `ArapLocalKind` (+ edge springs) in a `Problem(n, 2)`, one anchor fixed; the `LocalGlobal` strategy's constant matrix | 2 per vertex | once per chart |
| `sdhess` | `uv/param/tutte_sd.cc`: `IsoKind(SymmetricDirichlet)`, edge springs and the flip guard, gauge by `add_gauge`; the first `Newton` iteration's projected Hessian, at Tutte's start | 2 per vertex | every Newton iteration |
| `tuttesym` | `uv/param/tutte.cc`, before `ldlt.compute(mv)`: the symmetrized mean-value Laplacian on interior vertices (boundary on the circle), GMRES's preconditioner | 1 per interior vertex | once |

- The matrices were exported with the following temporary code, which is not committed:
  - a temporary hook, `w9b_dump_matrix`, in litestl's `solve/csr.cc`. It was called
    from `Run::factor` in `solve/strategy.cc` (every factorization the solver core
    makes) and before `ldlt.compute(mv)` in `uv/param/tutte.cc`. It wrote the CSR
    arrays (`"W9BM"`, n, storage, nnz, row_ptr, cols, vals) when n ≥ 20 000, and exited
    after a set number of matrices;
  - a temporary driver that ran one method on one Z1 point through the expectation
    harness's `run_case`, in double;
  - ARAP's first factorization is its LSCM initializer, so the second one is taken.
  - Both were removed before committing.
- **The u–v couplings** (entries between a vertex's u and another's v, or its own):

  | Matrix | u–v entries | exactly 0 | below 2⁻⁴⁰·max | larger |
  |---|---|---|---|---|
  | grid `lscm` 10⁶ | 3.50 M | 3.50 M | 0 | 5 648 (the boundary) |
  | sphere `lscm` 10⁶ | 3.49 M | 1.29 M | 2.19 M | 7 396 |
  | `arap` (both) | 3.5 M | all | – | 0 |
  | `sdhess` (both) | 3.5 M | 0 | up to 1.7 M | the rest |

  - LSCM's interior u–v terms cancel analytically; on the sphere they cancel only to
    rounding. On the grid, the cotangent weights of the diagonals are exactly zero
    too (right angles), so more of the pattern is zero.

## 3. How it was measured

- **Candidates:**
  - litestl `Ldlt` (simplicial, up-looking) with litestl's `amd_order`;
  - Eigen `SimplicialLDLT` with its AMD;
  - CHOLMOD 5.3 (SuiteSparse 7.12.2), simplicial and supernodal, with AMD, METIS,
    NESDIS, and the prototype's ND order given; OpenBLAS 0.3.33 at 1, 4, 8, 16 threads;
  - `Ldlt` fed the prototype ND ordering, or METIS's (taken from CHOLMOD);
  - a supernodal multifrontal prototype ("MF") with the same orderings.
- **The external libraries:** sculptcore's deps build
  (`sculptcore/extern/sculptcore-deps/windows/clang-22-x64/relwithdebinfo`), linked
  only into a standalone benchmark outside the repo.
  - CHOLMOD was built with its GPL modules (Cholesky, Supernodal, Partition with the
    bundled METIS, Modify, MatrixOps) and OpenMP; no CUDA.
  - OpenBLAS: DYNAMIC_ARCH, OpenMP, MAX_THREADS 16, 32-bit ints.
  - CHOLMOD was only run and timed. Nothing in §8 is taken from its code or structure.
- **The ND prototype** (about 500 lines):
  - compresses vertices with identical closed neighbourhoods (merges each vertex's u
    and v: n/2 compressed vertices);
  - bisects with level structures from a pseudo-peripheral vertex, trying six root
    sets (both ends and iterated last levels) and distance-difference bisectors, and
    takes the most balanced threshold separator with balance ≥ 0.4;
  - no separator refinement;
  - stops at 128 compressed vertices and orders the leaves with litestl's `amd_order`;
    separators are numbered after both halves.
- **The MF prototype** (about 900 lines):
  - elimination tree, postorder, column counts (row-subtree walk), fundamental
    supernodes, relaxed amalgamation with the usual size and zero-fraction rules;
  - dense right-looking partial LDLᵀ per front, panels of 64, an 8 × 4 micro-kernel,
    each entry's products summed in index order;
  - subtree tasks plus column chunks of 32 in large fronts (§6);
  - built with `-ffp-contract=off`, no FMA; SSE2 by default, AVX2 as a second build.
- **Measures:**
  - nnz(L), and the work Σ c², where c is the number of off-diagonal entries in a
    column of L (the multiply-subtracts);
  - analyse, factorize and solve times; the backward error |Ax − b|∞ / (|A|·|x| + |b|)
    of one solve;
  - a hash of L and D for every MF run.
- **Machine:** Intel Core Ultra 9 386H (16 hybrid cores), 31.5 GB, Windows 11,
  clang-cl `/O2`.
  - Single-threaded runs were pinned to logical processor 3, a P-core
    (`docs/debugging.md`). Best of 3 at 10⁵, one run at 10⁶.
  - The simplicial runs at 10⁶ vary by up to ±30 % (a 1.7 GB factor, memory-bound;
    other sessions were running). The work column is exact; trust ratios of work over
    single timings.

## 4. Results

### 4.1 Fill and work

nnz(L) in millions; work Σ c².

| Matrix | n | nnz(A) M | L amd | L eigen | L nd | L metis | L nesdis | work amd | work eigen | work nd | work metis | work nesdis |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| grid 10⁵ lscm | 101 246 | 0.8 | 9.1 | 8.8 | 7.6 | 7.3 | 7.3 | 3.00e9 | 2.66e9 | 1.69e9 | 1.61e9 | 1.66e9 |
| grid 10⁵ arap | 101 248 | 0.8 | 9.1 | 8.8 | 7.6 | 7.3 | 7.2 | 3.00e9 | 2.66e9 | 1.72e9 | 1.59e9 | 1.59e9 |
| grid 10⁵ sdhess | 101 247 | 0.8 | 9.1 | 8.8 | 7.6 | 7.3 | 7.3 | 3.00e9 | 2.66e9 | 1.72e9 | 1.62e9 | 1.63e9 |
| grid 10⁵ tuttesym | 49 729 | 0.2 | 2.2 | 2.2 | 1.9 | 1.8 | 1.8 | 3.59e8 | 3.51e8 | 2.11e8 | 1.98e8 | 1.95e8 |
| sphere 10⁵ lscm | 99 538 | 0.7 | 7.5 | 7.3 | 7.4 | 6.4 | 6.4 | 2.03e9 | 1.85e9 | 1.67e9 | 1.21e9 | 1.31e9 |
| sphere 10⁵ arap | 99 540 | 0.7 | 7.7 | 7.5 | 7.4 | 6.6 | 6.3 | 2.16e9 | 2.06e9 | 1.68e9 | 1.36e9 | 1.21e9 |
| sphere 10⁵ sdhess | 99 539 | 0.7 | 7.5 | 7.4 | 7.4 | 6.3 | 6.3 | 2.04e9 | 1.91e9 | 1.67e9 | 1.16e9 | 1.21e9 |
| sphere 10⁵ tuttesym | 49 455 | 0.2 | 1.9 | 1.9 | 1.8 | 1.6 | 1.6 | 2.57e8 | 2.55e8 | 2.07e8 | 1.44e8 | 1.67e8 |
| grid 10⁶ lscm | 1 002 524 | 7.5 | 140.1 | 139.5 | 100.4 | 96.5 | 96.2 | 1.40e11 | 1.42e11 | 5.55e10 | 5.36e10 | 5.30e10 |
| grid 10⁶ arap | 1 002 526 | 7.5 | 140.1 | 139.5 | 100.4 | 96.7 | 96.2 | 1.40e11 | 1.42e11 | 5.53e10 | 5.35e10 | 5.31e10 |
| grid 10⁶ sdhess | 1 002 525 | 7.5 | 140.1 | 139.5 | 100.4 | 97.4 | 96.2 | 1.40e11 | 1.42e11 | 5.53e10 | 5.70e10 | 5.31e10 |
| grid 10⁶ tuttesym | 498 436 | 2.0 | 34.9 | 34.5 | 24.8 | 23.8 | 23.8 | 1.84e10 | 1.72e10 | 6.85e9 | 6.52e9 | 6.68e9 |
| sphere 10⁶ lscm | 998 998 | 7.5 | 119.9 | 121.6 | 100.9 | 87.3 | – | 1.01e11 | 1.10e11 | 5.85e10 | 4.26e10 | – |
| sphere 10⁶ arap | 999 000 | 7.5 | 121.1 | 119.5 | 100.9 | 88.1 | 86.7 | 1.05e11 | 1.02e11 | 5.86e10 | 4.40e10 | 4.24e10 |
| sphere 10⁶ sdhess | 998 999 | 7.5 | 121.2 | 120.9 | 100.9 | 85.9 | 86.6 | 1.05e11 | 1.07e11 | 5.85e10 | 3.98e10 | 4.24e10 |
| sphere 10⁶ tuttesym | 498 501 | 2.0 | 30.1 | 29.7 | 24.9 | 22.0 | 21.5 | 1.33e10 | 1.28e10 | 7.15e9 | 5.61e9 | 5.20e9 |

- "–": CHOLMOD ran out of memory on that run (other sessions held most of the
  machine's commit charge); the sphere's `arap` has the same pattern.

### 4.2 Single-threaded factorization (seconds)

`chol sup nd` is CHOLMOD supernodal given the prototype's ND ordering. Simplicial CHOLMOD
was run at 10⁶ only on the grid's `lscm`.

| Matrix | ldlt amd | eigen amd | ldlt nd | ldlt metis | chol simp amd | chol simp metis | chol sup amd | chol sup metis | chol sup nd | mf amd | mf nd | mf metis | mf nd avx2 | mf metis avx2 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| grid 10⁵ lscm | 0.95 | 0.66 | 0.47 | 0.49 | 0.76 | 0.43 | 0.11 | 0.09 | 0.09 | 0.36 | 0.22 | 0.18 | 0.15 | 0.15 |
| grid 10⁵ arap | 1.17 | 0.71 | 0.52 | 0.48 | 1.04 | 0.97 | 0.15 | 0.12 | 0.14 | 0.36 | 0.22 | 0.18 | 0.15 | 0.13 |
| grid 10⁵ sdhess | 1.22 | 0.74 | 0.55 | 0.55 | 1.01 | 0.52 | 0.12 | 0.09 | 0.09 | 0.34 | 0.23 | 0.19 | 0.15 | 0.15 |
| grid 10⁵ tuttesym | 0.10 | 0.09 | 0.06 | 0.05 | 0.11 | 0.07 | 0.03 | 0.03 | 0.03 | 0.05 | 0.03 | 0.03 | 0.02 | 0.02 |
| sphere 10⁵ lscm | 0.65 | 0.51 | 0.60 | 0.39 | 0.81 | 0.43 | 0.10 | 0.09 | 0.11 | 0.27 | 0.23 | 0.17 | 0.17 | 0.14 |
| sphere 10⁵ arap | 0.54 | 0.55 | 0.44 | 0.48 | 0.74 | 0.51 | 0.13 | 0.09 | 0.12 | 0.25 | 0.19 | 0.16 | 0.16 | 0.13 |
| sphere 10⁵ sdhess | 0.56 | 0.42 | 0.41 | 0.34 | 1.07 | 0.46 | 0.11 | 0.11 | 0.12 | 0.21 | 0.22 | 0.23 | 0.13 | 0.09 |
| sphere 10⁵ tuttesym | 0.06 | 0.07 | 0.05 | 0.04 | 0.07 | 0.05 | 0.03 | 0.03 | 0.03 | 0.04 | 0.03 | 0.02 | 0.03 | 0.02 |
| grid 10⁶ lscm | 65.17 | 62.01 | 23.68 | 31.71 | 69.21 | 21.92 | 4.75 | 2.11 | 2.28 | 12.13 | 5.07 | 5.36 | 4.32 | 3.81 |
| grid 10⁶ arap | 68.67 | 64.51 | 36.55 | 28.19 | – | – | 9.52 | 2.15 | 2.18 | 12.99 | 6.23 | 5.58 | 5.00 | 3.47 |
| grid 10⁶ sdhess | 54.25 | 57.00 | Singular † | 22.32 | – | – | 3.73 | 1.92 | 1.89 | 12.12 | Singular † | 5.64 | Singular † | 3.44 |
| grid 10⁶ tuttesym | 6.79 | 5.90 | 2.34 | 2.26 | – | – | 0.74 | 0.46 | 0.45 | 1.70 | 0.74 | 0.70 | 0.56 | 0.54 |
| sphere 10⁶ lscm | 40.20 | 42.43 | 22.26 | 16.64 | – | – | – | 1.66 | – | 8.70 | 5.45 | 4.15 | 3.52 | 2.69 |
| sphere 10⁶ arap | 40.33 | 38.67 | 22.16 | 16.58 | – | – | 2.88 | 1.64 | 2.01 | 8.58 | 5.05 | 3.95 | 3.49 | 2.71 |
| sphere 10⁶ sdhess | 40.41 | 40.98 | 22.17 | 15.09 | – | – | 2.85 | 1.56 | 1.99 | 8.56 | 5.18 | 3.68 | 3.54 | 2.54 |
| sphere 10⁶ tuttesym | 5.21 | 4.11 | 2.49 | 1.96 | – | – | 0.66 | 0.51 | 0.49 | 1.27 | 0.80 | 0.64 | 0.60 | 0.48 |

- † The pivot test's false positive (§7.2): both `Ldlt` and MF stop at the same pivot.
- Kernel rates at 10⁶ (work ÷ time): simplicial 2.1–2.8·10⁹/s; MF 10–11.5·10⁹/s
  (SSE2) and 13–16·10⁹/s (AVX2); CHOLMOD + OpenBLAS 24–26·10⁹/s. With the same ND
  ordering, MF takes 2.2–2.5× CHOLMOD's time (SSE2) or 1.7–1.9× (AVX2).

### 4.3 Ordering and analysis (seconds), and the supernodes

| Matrix | amd | nd (prototype) | CHOLMOD metis analyse | ldlt analyse, perm given | MF analyse | fundamental sn | relaxed sn | largest front | work in sn ≥ 32 wide | work in top fronts | subtree tasks |
|---|---|---|---|---|---|---|---|---|---|---|---|
| grid 10⁵ lscm | 0.035 | 0.301 | 0.312 | 0.053 | 0.059 | 30 743 | 9 653 | 898 | 0.81 | 0.60 | 40 |
| grid 10⁵ arap | 0.035 | 0.246 | 0.461 | 0.026 | 0.066 | 30 739 | 9 599 | 898 | 0.81 | 0.61 | 41 |
| grid 10⁵ sdhess | 0.039 | 0.241 | 0.349 | 0.026 | 0.082 | 30 739 | 9 599 | 898 | 0.81 | 0.61 | 41 |
| grid 10⁵ tuttesym | 0.017 | 0.255 | 0.195 | 0.032 | 0.022 | 30 208 | 7 587 | 445 | 0.63 | 0.59 | 40 |
| sphere 10⁵ lscm | 0.042 | 0.521 | 0.364 | 0.026 | 0.171 | 31 607 | 9 740 | 798 | 0.81 | 0.61 | 40 |
| sphere 10⁵ arap | 0.039 | 0.228 | 0.388 | 0.022 | 0.068 | 31 607 | 9 740 | 800 | 0.81 | 0.61 | 40 |
| sphere 10⁵ sdhess | 0.055 | 0.303 | 0.616 | 0.036 | 0.057 | 31 607 | 9 740 | 799 | 0.81 | 0.61 | 40 |
| sphere 10⁵ tuttesym | 0.019 | 0.198 | 0.187 | 0.008 | 0.023 | 31 400 | 8 081 | 395 | 0.63 | 0.59 | 40 |
| grid 10⁶ lscm | 0.662 | 4.175 | 5.440 | 0.526 | 0.949 | 302 309 | 95 016 | 2 830 | 0.94 | 0.60 | 40 |
| grid 10⁶ arap | 0.765 | 5.408 | 5.560 | 0.629 | 1.330 | 302 362 | 95 207 | 2 830 | 0.94 | 0.60 | 40 |
| grid 10⁶ sdhess | 0.618 | 4.063 | 4.409 | 0.526 | 1.012 | 302 365 | 95 211 | 2 830 | 0.94 | 0.60 | 40 |
| grid 10⁶ tuttesym | 0.385 | 3.662 | 2.308 | 0.148 | 0.313 | 300 647 | 76 086 | 1 411 | 0.87 | 0.59 | 42 |
| sphere 10⁶ lscm | 0.643 | 4.364 | 4.516 | 0.476 | 0.957 | 313 197 | 97 072 | 2 622 | 0.94 | 0.61 | 43 |
| sphere 10⁶ arap | 0.632 | 4.162 | 4.500 | 0.483 | 0.940 | 313 197 | 97 070 | 2 624 | 0.94 | 0.61 | 43 |
| sphere 10⁶ sdhess | 0.646 | 4.185 | 4.478 | 0.472 | 0.943 | 313 197 | 97 071 | 2 623 | 0.94 | 0.61 | 43 |
| sphere 10⁶ tuttesym | 0.426 | 4.382 | 2.758 | 0.154 | 0.314 | 312 696 | 80 348 | 1 311 | 0.87 | 0.59 | 41 |

- The supernode columns are for the ND ordering. "Top fronts" are those above the
  subtree tasks (§6).
- The prototype's ND spends about 90 % of its time bisecting (six level structures per
  bisection). MF's analysis spends 0.3–0.4 s of its 0.95 s on column counts by the
  row-subtree walk, which §8.2 replaces.

### 4.4 Threads (factorization, seconds)

| Matrix | CHOLMOD metis 1 | 4 | 8 | 16 | MF nd 1 | 2 | 4 | 8 | 16 | MF avx2 1 | 4 | 16 | MF hashes |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| grid 10⁵ lscm | 0.09 | 0.13 | 0.15 | 0.59 | 0.22 | 0.15 | 0.09 | 0.08 | 0.08 | 0.15 | 0.11 | 0.09 | same |
| grid 10⁵ arap | 0.12 | 0.17 | 0.23 | 0.34 | 0.22 | 0.14 | 0.09 | 0.08 | 0.08 | 0.15 | 0.09 | 0.08 | same |
| grid 10⁵ sdhess | 0.09 | 0.17 | 0.27 | 0.42 | 0.23 | 0.14 | 0.10 | 0.08 | 0.08 | 0.15 | 0.11 | 0.09 | same |
| grid 10⁵ tuttesym | 0.03 | 0.05 | 0.05 | 0.12 | 0.03 | 0.03 | 0.03 | 0.02 | 0.03 | 0.02 | 0.02 | 0.02 | same |
| sphere 10⁵ lscm | 0.09 | 0.15 | 0.17 | 0.28 | 0.23 | 0.16 | 0.12 | 0.09 | 0.10 | 0.17 | 0.11 | 0.09 | same |
| sphere 10⁵ arap | 0.09 | 0.10 | 0.14 | 0.57 | 0.19 | 0.13 | 0.11 | 0.08 | 0.09 | 0.16 | 0.10 | 0.09 | same |
| sphere 10⁵ sdhess | 0.11 | 0.17 | 0.19 | 0.33 | 0.22 | 0.13 | 0.13 | 0.12 | 0.07 | 0.13 | 0.09 | 0.09 | same |
| sphere 10⁵ tuttesym | 0.03 | 0.04 | 0.05 | 0.09 | 0.03 | 0.03 | 0.03 | 0.02 | 0.02 | 0.03 | 0.02 | 0.01 | same |
| grid 10⁶ lscm | 2.11 | 1.85 | 1.79 | 3.66 | 5.07 | 3.95 | 2.28 | 1.41 | 1.24 | 4.32 | 2.09 | 1.19 | same |
| grid 10⁶ arap | 2.15 | 1.99 | 3.20 | 11.43 | 6.23 | 3.01 | 1.88 | 1.28 | 1.09 | 5.00 | 1.83 | 0.95 | same |
| grid 10⁶ sdhess (MF metis) | 1.92 | 1.79 | 1.76 | 5.16 | 5.64 | 3.09 | 1.88 | 1.29 | 1.14 | 3.44 | – | – | same |
| grid 10⁶ tuttesym | 0.46 | 0.58 | 0.58 | 1.63 | 0.74 | 0.47 | 0.32 | 0.25 | 0.24 | 0.56 | 0.28 | 0.22 | same |
| sphere 10⁶ lscm | 1.66 | – | – | – | 5.45 | 3.18 | 2.12 | 1.49 | 1.25 | 3.52 | 1.54 | 1.08 | same |
| sphere 10⁶ arap | 1.64 | 1.56 | 1.68 | 3.79 | 5.05 | 3.04 | 2.06 | 1.46 | 1.18 | 3.49 | 1.56 | 1.04 | same |
| sphere 10⁶ sdhess | 1.56 | 1.54 | 1.58 | 2.90 | 5.18 | 3.12 | 2.08 | 1.46 | 1.21 | 3.54 | 1.75 | 1.10 | same |
| sphere 10⁶ tuttesym | 0.51 | 0.50 | 0.58 | 1.07 | 0.80 | 0.52 | 0.35 | 0.28 | 0.26 | 0.60 | 0.34 | 0.27 | same |

- "same": one hash for L and D across every thread count and both SSE2 and AVX2 builds.
- The grid's `sdhess` row uses METIS's ordering, because ND stops at the false
  `Singular` (§7.2). A failed factorization's partial contents do differ by thread
  count; only a successful one is defined.
- Multithreaded runs were not pinned. CHOLMOD with OpenMP slows down past 8 threads on
  this hybrid CPU.

### 4.5 Solve and accuracy

| Matrix | solve: ldlt amd | eigen | CHOLMOD metis | MF nd | backward error: ldlt | MF | CHOLMOD |
|---|---|---|---|---|---|---|---|
| grid 10⁵ lscm | 0.017 | 0.018 | 0.009 | 0.016 | 2.3e-15 | 1.1e-15 | 4.3e-16 |
| sphere 10⁵ lscm | 0.017 | 0.028 | 0.010 | 0.056 | 4.5e-17 | 3.6e-17 | 1.3e-17 |
| grid 10⁶ lscm | 0.220 | 0.329 | 0.147 | 0.204 | 6.5e-15 | 2.1e-15 | 5.2e-16 |
| grid 10⁶ arap | 0.268 | 0.364 | 0.122 | 0.252 | 5.9e-15 | 1.8e-15 | 6.6e-16 |
| sphere 10⁶ lscm | 0.195 | 0.221 | 0.102 | 0.201 | 5.7e-16 | 6.2e-17 | 2.1e-17 |
| sphere 10⁶ sdhess | 0.196 | 0.222 | 0.095 | 0.269 | 9.4e-16 | 2.5e-16 | 1.2e-16 |
| grid 10⁶ tuttesym | 0.056 | 0.068 | 0.038 | 0.057 | 6.0e-15 | 1.8e-15 | 5.3e-16 |

- Every solve is a single right-hand side and memory-bound. MF's solve is not tuned
  and is no faster than `Ldlt`'s; a supernodal solve with dense blocks should reach
  CHOLMOD's (about 2× faster).
- MF's backward error is 2–3× smaller than `Ldlt`'s, as expected from less fill.

### 4.6 Dropping the explicit zeros

The same matrices with exact zeros removed from the pattern (`lscm` and `arap` only).

| Matrix | work amd, as is → dropped | work nd, as is → dropped | ldlt nd (s) | MF amd (s) | MF nd (s), as is → dropped |
|---|---|---|---|---|---|
| grid 10⁵ lscm | 3.0e9 → 1.2e9 | 1.69e9 → 4.3e8 | 0.11 | 0.14 | 0.22 → 0.06 |
| grid 10⁵ arap | 3.0e9 → 4.1e8 | 1.72e9 → 1.9e8 | 0.06 | 0.06 | 0.22 → 0.04 |
| sphere 10⁵ lscm | 2.03e9 → 1.97e9 | 1.67e9 → 1.66e9 | 0.41 | 0.23 | 0.23 → 0.20 |
| sphere 10⁵ arap | 2.16e9 → 5.2e8 | 1.68e9 → 4.2e8 | 0.11 | 0.08 | 0.19 → 0.07 |
| grid 10⁶ lscm | 1.40e11 → 5.29e10 | 5.55e10 → 1.39e10 | 5.48 | 4.75 | 5.07 → 1.38 |
| grid 10⁶ arap | 1.40e11 → 2.02e10 | 5.53e10 → 6.1e9 | 2.25 | 2.27 | 6.23 → 0.82 |
| sphere 10⁶ lscm | 1.01e11 → 1.05e11 | 5.85e10 → 5.84e10 | 21.5 | 8.97 | 5.45 → 5.06 |
| sphere 10⁶ arap | 1.05e11 → 2.52e10 | 5.86e10 → 1.46e10 | 5.22 | 2.71 | 5.05 → 1.73 |

- Dropped `arap` is two independent copies of the scalar Laplacian. Factoring one copy
  and solving for two right-hand sides would halve the dropped figures again.
- The sphere's `lscm` gains nothing: its interior u–v entries are rounding noise, not
  exact zeros (§2).
- The grid's dropped pattern is the 5-point stencil (zero cotangents on the
  diagonals), so the sphere's figures are the representative ones.

## 5. What the ordering buys, and what the supernodal factorization buys

At 10⁶, single-threaded (§4.1–4.2):

| Step | Grid `lscm` | Sphere `lscm` | Grid `tuttesym` | Sphere `tuttesym` |
|---|---|---|---|---|
| Today: `Ldlt` + AMD | 65.2 s | 40.2 s | 6.79 s | 5.21 s |
| Ordering alone: `Ldlt` + prototype ND (+ METIS) | 23.7 s, 2.8× (work 2.5×) | 22.3 s, 1.8× (METIS 2.4×) | 2.34 s, 2.9× | 2.49 s, 2.1× (METIS 2.7×) |
| Supernodal alone: MF + AMD | 12.1 s, 5.4× | 8.7 s, 4.6× | 1.70 s, 4.0× | 1.27 s, 4.1× |
| Both: MF + ND, SSE2 | 5.07 s, 12.9× | 5.45 s, 7.4× | 0.74 s, 9.2× | 0.80 s, 6.5× |
| Both, METIS quality, SSE2 | 5.36 s, 12.2× | 4.15 s, 9.7× | 0.70 s, 9.7× | 0.64 s, 8.1× |
| Both, METIS quality, AVX2 | 3.81 s, 17× | 2.69 s, 15× | 0.54 s, 12.6× | 0.48 s, 10.9× |
| Reference: CHOLMOD supernodal + METIS + OpenBLAS | 2.11 s | 1.66 s | 0.46 s | 0.51 s |

- The new ordering on its own gains 1.8–2.9× at 10⁶ (work 1.7–2.7×) and 1.1–2× at 10⁵.
  Shipping the ordering first is cheap, but a simplicial kernel stays at 2–3·10⁹
  multiply-subtracts a second, so `lscm` at 10⁶ still takes 16–24 s.
- The supernodal factorization on its own gains 4–5.4× at 10⁶ and 2–2.7× at 10⁵. The gain
  comes from the kernel rate (§4.2): 10–11.5·10⁹/s against 2–3·10⁹/s. W12's estimate of 3–5× on
  one thread holds. The AVX2 build adds 1.2–1.5× with the same bits.
- The gains from the ordering and from the supernodal factorization roughly multiply,
  because the ordering cuts the work and the factorization raises the rate. Together they
  gain about 13× on the grid and 7–10× on the sphere with SSE2, and up to 17× with AVX2.
- **At 10⁵ (L), the ordering's cost counts:** the prototype ND takes 0.2–0.5 s against
  AMD's 0.04 s, so MF + AMD (0.04 + 0.36 s) beats MF + ND (0.3 + 0.22 s) for a
  one-shot LSCM. A litestl ND near AMD's speed (§8.7 step 1), or ND only above a size
  threshold, removes the gap.
- The prototype ordering still trails METIS in quality. On the grid, the prototype's work
  is within 5 % of the work with METIS. On the sphere, the prototype is 27–47 % worse,
  because a level structure from a pole meets long irregular separators there.
  Vertex-separator refinement (Fiduccia–Mattheyses style) is the
  usual fix and is in step 1.

## 6. Deterministic parallelism

- **How the prototype runs in parallel:** the elimination tree is cut into about 40
  subtrees of similar work. Each runs as a task on its own thread, one front at a time.
  The fronts above them ("top fronts", about 60 % of the work) run in postorder, and
  each large front (≥ 256 rows) splits its trailing update into chunks of 32 columns
  run in parallel. Every entry is written by one chunk, and its sum order is fixed.
- **Measured (§4.4):** at 10⁶, 4.1–5.7× at 16 threads (5.1 → 1.24 s on the grid's
  `lscm`, 6.2 → 1.09 s on its `arap`), 3.0–4.9× at 8. At 10⁵, 2–3×: the problem is
  too small. AVX2 gains less from threads (4.3 → 1.19 s): memory bandwidth starts to
  bind.
- **Bounds from the tree** (critical path of the elimination tree, fronts serial, with
  relaxed supernodes; MF's analysis):

  | Matrix | Largest front (ND / METIS) | Tree only, fronts serial | Fronts split, panels serial |
  |---|---|---|---|
  | grid 10⁵ lscm | 898 / 728 | 3.8× / 4.7× | 49× / 51× |
  | sphere 10⁵ lscm | 798 / 744 | 4.3× / 4.7× | 49× / 44× |
  | grid 10⁶ lscm | 2 830 / 2 500 | 4.1× / 4.3× | 161× / 161× |
  | sphere 10⁶ lscm | 2 622 / 2 414 | 3.9× / 4.5× | 131× / 139× |
  | grid 10⁶ tuttesym | 1 411 / 1 171 | 4.2× / 4.9× | 71× / 86× |

  - With subtree parallelism alone, the root's chain of large fronts caps the speedup at
    about 4×. Splitting the large fronts lifts the bound far above the core count, so
    on 16 cores the limit is memory bandwidth and the hybrid CPU's slower E-cores, not
    the tree.
- **Estimate for litestl** on this machine, with the prototype's scheme:
  - 8 threads: 3.5–4× at 10⁶, about 2.5× at 10⁵;
  - 16 threads: 4–5.5× at 10⁶. A tuned kernel would scale less (more bandwidth-bound);
  - LSCM at 10⁶: about 1–1.3 s of factorization at 16 threads, against CHOLMOD's best of
    1.6–1.8 s here, and identical bits at every thread count.
- The plan does not speed up the solve (§4.5), which stays serial. The solve takes 4 % as
  long as a factorization.

## 7. Other findings

### 7.1 The 2 × 2 pattern of the solver core

- `Problem(n, 2)` gives every vertex pair a full 2 × 2 block. ARAP's global matrix is
  L ⊗ I₂: all 3.5 M u–v couplings at 10⁶ are stored zeros (§2). Factored as is, it
  costs as much as LSCM (68 s with `Ldlt` + AMD), about 8× the scalar Laplacian
  (twice the columns, each twice as long).
- §8.3's ARAP basis assumed the scalar Laplacian (Eigen, 7.6–9.4 s at XL). UberTopo's
  ARAP does 8× that work.
- LSCM's interior u–v entries cancel too, exactly on the grid and to rounding on the
  sphere. Only the boundary's free-boundary term couples u and v.
- **Fixes, in order of reach** (owner decision, §10):
  - ARAP assembles a scalar `Problem(n, 1)` and solves for two right-hand sides: with
    ND on the sphere at 10⁶, the work falls from 5.9·10¹⁰ to about 7·10⁹ (§4.6, one
    copy), and MF's factorization from 5 s to about 0.9 s;
  - the supernodal analysis drops exact zeros from the pattern. It costs nothing, and
    gains on ARAP, and on LSCM only where the cancellation is exact;
  - LSCM assembles its interior u–v terms as structurally zero (they are zero in exact
    arithmetic). This changes LSCM's bits.

### 7.2 The pivot test rejects a healthy pivot on the SD Hessian at 10⁶

- **Symptom:** the grid's `sdhess` at 10⁶ factors with AMD and METIS orderings, but
  `Ldlt` and MF both report `Singular` at the same step under the ND ordering.
- The cause is that `Ldlt` measures `LdltOptions::pivot_rel` (2⁻⁴⁰) relative to max |a_ii|. At
  Tutte's start, the squashed triangles near the square's corners give a few hundred diagonal
  entries up to 1.8·10¹², against a median of 23. The threshold is then 1.64. The
  rejected pivot is 1.57 on a row whose a_kk is 8.95: a ratio of 0.18, nothing like
  singular. AMD's smallest pivot is 1.92, only 17 % above the threshold.
- **Effect:** at XL, whether Tutte+SD's first Newton step factors depends on the
  ordering. Today it works by a small margin. The 10⁵ grid's diagonal reaches 1.6·10¹⁰
  (threshold 0.015), so it doesn't show there.
- **Proposed fix** (changes `Ldlt`'s statuses, not its bits): test each pivot against
  its own column, |d_k| ≤ ε·|a_kk|, perhaps with the global test kept at a much
  smaller ε. The supernodal factorization should use the same rule as `Ldlt`.

### 7.3 Memory

- Grid `lscm` at 10⁶: `Ldlt`'s factor is 140 M entries (1.7 GB with indices). MF with
  ND stores 125 M values (1.0 GB, relaxed supernodes included) and only one row list
  per supernode. The peak of the
  update matrices was not measured; §8.2 sizes it in `analyze`.

## 8. Proposed design for litestl

A clean re-implementation of published algorithms: George's nested dissection (George
1973; George & Liu, *Computer Solution of Large Sparse Positive Definite Systems*, 1981),
vertex-separator refinement after Fiduccia–Mattheyses as adapted to separators by
Ashcraft & Liu (1998), Liu's multifrontal method (Liu, SIAM Review 34(1), 1992) with
Ashcraft & Grimes's relaxed supernodes (1989), Gilbert, Ng & Peyton's column counts
(1994), and Davis's book (2006). Nothing is taken from CHOLMOD's code or structure.

### 8.1 API

- **Ordering** (`solve/nd.h`):
  - `PatternError nd_order(const CsrView &a, util::Vector<int32_t> &perm, const NdOptions & = {}, NdInfo * = nullptr)`,
    beside `amd_order`, with the same contract: `perm[k]` is the row eliminated k-th,
    a pure function of the pattern.
  - `Ordering::NestedDissection` joins `Amd` and `Natural` in `LdltOptions`, so the
    simplicial `Ldlt` can use it before the supernodal factorization exists.
  - `NdOptions`: leaf size (128 compressed vertices) and minimum balance (0.4). They
    are part of the ordering's definition: changing a default changes the bits.
- **Factorization** (`solve/supernodal.h`): `SupernodalLdlt`, with `Ldlt`'s interface:
  - `analyze(a)`, `analyze(a, perm)`, `factorize(a, shift_rel)`, `compute`,
    `solve(b, x, nrhs)`, `inverse_norm1_estimate()`, `status()`, `info()`,
    `permutation()`, `nnz_l()`;
  - the same `Status` values and the same `LdltInfo`, including the first bad pivot;
  - `SupernodalOptions`: `pivot_rel`, `ordering` (default `NestedDissection`), `amd`,
    `nd`, `drop_zeros`, and `max_threads` (0 = the task pool's), which never changes a
    bit.
- **Behind `LinearSolver`:** `SupernodalSolver final : LinearSolver`, like
  `LdltSolver`. `SolveOptions::linear_solver` already takes a caller's solver. Whether
  `Solver`'s built-in default changes is the owner's call (§10).

### 8.2 Data structures (struct of arrays, `util::Vector`)

- **Symbolic, from `analyze`:**
  - `perm`, `iperm`; the elimination tree in postorder;
  - supernodes: `sn_first[ns+1]`, `sn_parent[ns]`, children as CSR (`sn_child_ptr`,
    `sn_child`), row structures (`sn_row_ptr` int64, `sn_rows` int32), and L's block
    offsets (`sn_l_ptr` int64);
  - the assembly map: for each supernode, the positions in `a.vals` and the front
    offsets they add to, precomputed so `factorize` never searches. `factorize` checks
    the pattern against `analyze`'s, as `Ldlt` does;
  - the extend-add maps: for each child, its update rows' positions in the parent's
    front (Σ (m − w) int32 in all);
  - the schedule: subtree tasks, top fronts, and the update storage's peak size.
- **Numeric:** `lx` (each supernode's m × w block, column-major, unit diagonal
  implicit), `d` (n), and one arena for the update matrices, sized in `analyze`.
- `analyze` computes **column counts** with Gilbert, Ng and Peyton's algorithm
  (O(nnz(A)·α)) instead of the prototype's row-subtree walk (O(nnz(L)), 0.3–0.4 s at 10⁶).

### 8.3 Kernels

- Dense partial LDLᵀ of each front: right-looking, in panels of a fixed width (64),
  with the trailing update as a lower-triangular C −= L·Wᵀ.
- Micro-kernel 8 × 4 (rows × columns). Each entry's update sums its products over the
  panel in index order, then is subtracted once. Edge tiles use the same order.
- SIMD across independent entries only. With `-ffp-contract=off` (already global) a
  vector lane computes exactly what the scalar code would, so SSE2, AVX2 and scalar
  builds give the same bits (measured: identical hashes). AVX2 may be chosen at run
  time. FMA is never used in Strict mode.
- Packing the panel and the tile of W, as BLAS does, is the main known gap to
  OpenBLAS's rate (§4.2) that doesn't touch the bits.

### 8.4 How determinism is kept (P1)

- The arithmetic of every entry of L and D is fixed by the pattern, the ordering and
  two constants (the panel width and the relaxation rules), never by the thread count,
  the tile shape or the vector width. The prototype's hashes confirm it for the thread
  count and the vector width; the panel width does change the bits.
- A front adds the original entries first, then its children's update matrices in
  increasing child order.
- Parallelism partitions outputs and never splits a sum:
  - independent subtrees run as tasks, each front computed by one thread;
  - inside a large front, the trailing update is split into fixed chunks of 32
    columns; each entry is written by one chunk.
- No atomics in the arithmetic. The task pool decides only when a front runs.
- **Statuses:** each front stops at its first bad pivot. The run keeps going until
  every front holding an earlier column has finished, then reports the bad pivot with
  the smallest elimination index. That is what a serial run reports, whatever the
  schedule. The contents of a failed factor are undefined (they differ by thread count
  in the prototype).
- Checked by hashing L and D at 1, 2 and 8 threads and against a golden, in every CI
  preset, as for `Ldlt`.

### 8.5 Relaxed mode

- Strict already vectorizes and runs in parallel without changing bits, so Relaxed has
  little left to win in the factorization.
- What Relaxed could add: FMA in the kernel, a panel width or relaxation chosen per
  machine, dynamic scheduling of the extend-add with atomic adds. CHOLMOD + OpenBLAS
  (FMA, packed, tuned) is 1.7–2.5× faster than the prototype on one thread, which bounds
  the whole gain; packing (§8.3) should close much of it in Strict.
- Recommendation: no Relaxed factorization in W9b. Revisit only if W19 measures Strict
  against an FMA variant and finds ≥ 1.3×.

### 8.6 Test strategy

- **Ordering:**
  - the result is a permutation and a pure function of the pattern: a golden hash on
    the grid and sphere matrices of `tests/solve_test_matrices.h`;
  - every separator separates (no edge between its two parts);
  - fill regression: nnz(L) and the work on fixed matrices within 2 % of recorded
    values, so a change that worsens the ordering fails;
  - edge cases: n = 0 and 1, disconnected graphs, a path, a star (a hub), dense rows,
    a pattern of 2 × 2 blocks (compression).
- **Factorization:** W9a's tests run on `SupernodalLdlt` unchanged:
  - backward error ≤ 2⁻⁴⁰ on random SPD, Laplacian and LSCM matrices;
  - agreement with Eigen's `SimplicialLDLT` (test-only oracle) within c·κ̂·ε;
  - `Singular`, `Indefinite`, `NotFinite` and `InvalidInput` on the same inputs as
    `Ldlt`, the first bad pivot in elimination order, at 1 and 8 threads;
  - the shift hook, several right-hand sides bit-identical to one at a time,
    `inverse_norm1_estimate`.
- **Symbolic:** with the same permutation, the supernodal nnz(L) without relaxation
  equals `Ldlt`'s; relaxed supernodes never drop an entry (a dense reconstruction on
  small matrices).
- **Determinism:** the factor's hash at 1, 2 and 8 threads, and against a golden in
  every CI preset; a test-only build of the scalar kernel gives the same hash.
- **Benchmark:** `bench_ldlt --xl` gains the supernodal rows (grid LSCM and Laplacian
  at 10⁵ and 10⁶). W19 measures Z1 at XL in UberTopo.

### 8.7 Steps and rough sizes

| Step | What | Size | Changes bits? |
|---|---|---|---|
| 1 | `nd_order`: compression, level-structure bisection (both ends and bisectors), vertex-separator refinement (FM), AMD on leaves; `Ordering::NestedDissection` for `Ldlt`; tests; `bench_ldlt --fill` gains ND. Targets: within 10 % of METIS's work on Z1's sphere, ≤ 1 s at 10⁶ and ≤ 0.1 s at 10⁵ | 700–1 000 lines, 3–4 days | no (opt-in) |
| 2 | Supernodal symbolic: postorder, Gilbert–Ng–Peyton column counts, fundamental and relaxed supernodes, structures, assembly and extend-add maps, schedule, optional exact-zero dropping | 500 lines, 2 days | no |
| 3 | Serial multifrontal numeric factorization, solves, statuses, shift, condition estimate; portable kernel; golden | 700 lines, 3 days | new golden |
| 4 | Deterministic parallelism: subtree tasks on litestl's pool, column-chunked trailing updates of big fronts, the update arena | 300 lines, 2 days | no (same bits) |
| 5 | Kernel tuning: packing, AVX2 dispatch, a supernodal solve, a scalar-kernel test build | 300 lines, 2 days | no (same bits) |
| 6 | UberTopo: pass `SupernodalSolver` (or make it `Solver`'s default), regenerate the UV goldens, W19's XL benchmarks | 1–2 days | UV goldens |
| (7) | If the owner agrees: the per-column pivot test (§7.2) in `Ldlt` and `SupernodalLdlt`; ARAP's scalar assembly (§7.1) | 1 day | ARAP goldens |

- Step 1 ships value alone: 2–3× on today's `Ldlt` at XL.
- Steps 2–3 carry the 4–5× kernel gain; step 4 the parallel one; step 5 the last
  1.2–1.4× on one thread.

## 9. Proposed XL targets for plan §8.3 (a proposal for the owner)

Single-threaded, reference machine, Strict, the portable (SSE2) kernel, as §8.3
requires. Each assumes steps 1–5 with the prototype's measured speed and an ND of METIS
quality and ≤ 1 s at 10⁶. Each target leaves 1.15–1.4× of headroom over the projection.

| Stage | Today at XL | Projected | Proposed XL target | Basis |
|---|---|---|---|---|
| LSCM (assembly, factor, solve) | 68–75 s | ordering 1 s + analysis 1 s + factor 4–5.5 s + rest 0.5 s ≈ 7–8 s | **10 s** (goal 6 s) | §4.2, MF nd and metis |
| ARAP, 20 iterations, without the initializer | about 75 s (factor 68 s; the plan assumed 12–15 s on the scalar Laplacian) | 2 s + factor 5–6 s + 20 solves × 0.25 s ≈ 13 s | **15 s**; **5 s** if ARAP assembles a scalar Laplacian (§7.1) | §4.2, §4.5, §4.6 |
| ABF++ (to convergence) | not measured | 5–8 Newton factorizations of LSCM's size × 5 s + the LSCM reconstruction ≈ 35–50 s | **60 s** | derived, as §8.3's L figure |
| Tutte+SD (to convergence) | 1 563 s (24 Newton iterations × 64 s) | 24 × (5.1 + 0.3) s + start and setup (about 15 s) ≈ 145 s | **180 s** (less with factorization reuse) | §4.2 and the built log's profile |

- The targets in the L column do not need to change. For LSCM at L, MF 0.22 s + ND 0.1 s +
  the rest comes to ≈ 0.4 s, inside 0.8 s and the 0.5 s goal. Tutte+SD at L (target 5 s, today
  20–28 s): 21 × 0.25 s + 1 s ≈ 6 s on the grid, 4 s on the sphere. It needs AVX2 or
  factorization reuse to meet 5 s on the grid.
- **Tutte+SD at XL needs §7.2's fix,** or its first Newton step may report `Singular`
  under an ND ordering.
- Multithreaded, the same stages would be about 4× faster (§6); §8.3 doesn't count it.

## 10. Open questions for the owner

1. Which solver should be the default? `Solver` could switch to `SupernodalSolver` for
   every size, or only above a threshold (say n ≥ 2·10⁴). A threshold keeps small systems'
   goldens; one solver for every size is simpler to test.
2. **ND or AMD by size:** ND only pays at L if it runs near AMD's speed. Keep AMD below
   a size threshold, or make ND the default and hold it to ≤ 0.1 s at 10⁵?
3. **The 2 × 2 pattern (§7.1):** scalar assembly for ARAP (changes ARAP's bits, about
   8× less work), and exact-zero dropping in the analysis (no bit change)? And LSCM's
   interior u–v terms assembled as structural zeros (changes LSCM's bits)?
4. **The pivot test (§7.2):** a per-column threshold in `Ldlt` and the new solver?
5. **The XL targets of §9,** and whether Z1's 10⁶ points stay in the long tests once
   the factorization is about 10× faster (Tutte+SD's long test would go from about two
   hours to about 15 minutes).
6. Should step 1 accept the ordering when its quality is "within 10 % of METIS on Z1's
   sphere"?
7. Do you agree that W9b does not need a relaxed mode (§8.5)?

## 11. Where the benchmark lives

- Not in the repo: SuiteSparse and OpenBLAS must not enter litestl's or UberTopo's
  build. The benchmark sources (the ND and MF prototypes, the litestl and CHOLMOD
  drivers), the campaign script and its logs were kept in the session's scratch
  directory and are not committed.
- To rerun: export the matrices with a temporary hook as in §2, then build the drivers
  against `build/clang-cl-rel`'s `solve.lib` and `util.lib`, and against sculptcore's
  deps for CHOLMOD (`docs/debugging.md` lists the libraries and the OpenMP setup).
