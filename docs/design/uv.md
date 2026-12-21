# UV generation, as built

- **Status:** as built at the end of phase 3 (W19, 2026-12-08). DEC-026.
- **What this is:** a short map of the UV system as it exists in the code. The reasons,
  the measurements and the owner's decisions are in the plans; this page links them
  rather than repeating them.
- **Plans:** [UV generation](../plans/2026-12-02-uv-generation.md) (architecture, P1–P7,
  §8.3 targets, open issues), [phase 3](../plans/2026-12-03-uv-phase3.md) (W8b–W20), and
  the per-item plans under `docs/plans/2026-12-0*-uv-*.md`.
- **What each item built:** the built logs of
  [phases 1 and 2](../plans/2026-12-02-uv-generation-built.md) and
  [phase 3](../plans/2026-12-03-uv-phase3-built.md).
- **Research:** [uv-unwrapping.md](../research/uv-unwrapping.md),
  [uv-xl-factorization.md](../research/uv-xl-factorization.md).

## Where the code is

- `source/ubertopo/uv/`, library `ubertopo_uv`; everything is a template on the
  coordinate type `C` (double, float, Lattice). Positions become world `double` once per
  chart; solvers, metrics and packing run in `double`; UVs are stored as `float2` (P2).
- `topo/tess_cache.h`: `TessCache`, the per-face triangulation T(f) every stage reads
  (owned by the editor, shared with the BVH and the grid; OI-UV-5).
- litestl `solve/`: the sparse LDLᵀ (simplicial `Ldlt`, the oracle; `SupernodalLdlt`, the
  default), AMD and nested-dissection orderings, the nonlinear solver (Newton, L-BFGS,
  gradient descent, local/global), line search; `attr/schema.h`'s `AttrFamily` (P7).

| Directory | What it holds |
|---|---|
| `uv/layout.h` | Layouts: the `uv.<name>.coord/seam/pin/chart/page` family, escaped names, no default layout (P7) |
| `uv/chart/` | `chart_set` (the chart mesh, §4.4a), `cut` (topology cuts), `feedback` (splits), `auto` (automatic charting), `merge` (W15b), `graph.h` |
| `uv/param/` | Frames, triangle classes, the stages (LSCM, Tutte, ABF++, ARAP, Tutte+SD), the flip guard, pins, acceptance, the fallback chain, `linear` (the stages' solver), `defaults.h` |
| `uv/pack/` | Coverage raster, bitmap placement and skyline, Texture/UDIM/plain/Lightmap modes, the packing report |
| `uv/metrics/` | Per-triangle and per-chart metrics, overlap tests, probe measures |
| `uv/debug/` | Rasterizer, colour maps, PNG views (uvlab's) |
| `uv/seam_pipeline.h`, `uv/api.h` | The pipeline (cuts, chain, feedback, automatic charting) and `unwrap()` |

## The pipeline

- **Entry point:** `uv::unwrap(Complex&, opts, report)` (bulk) or
  `uv::unwrap(Editor&, ...)` (one undo step for the values, plus one barrier for
  the columns it adds). Both apply one `UnwrapPlan` from `plan_unwrap` and write the same bytes.
- **Stages, in order:**
  1. **Charts.** `ChartingMode::Seams` (default: the layout's seam charts),
     `Auto` (the layout's seams ignored) or `SeamsThenAuto`. Automatic charting grows
     charts from farthest-point seeds within 75° of a proxy normal, with two Lloyd
     passes, then merges neighbours whose union stays a disk and within a stricter
     bound (angle and area p95 ≤ 0.5). Two planar charts never merge across a fold. Two charts
     that each lie flat without stretch (no triangle distorted over 1.4%) merge only if the
     union does too, so a pitched-roof house unwraps without stretch
     (`docs/plans/2026-12-21-uv-merge-unstretched.md`).
  2. **Cuts.** A chart that isn't a disk (closed, handles, non-orientable) gets cut:
     a shortest path between far-apart vertices, a pruned tree–cotree cut graph, or the
     orientation-conflict edges. Up to 4 passes.
  3. **The flip pass.** Delaunay flips inside planar faces change only the solver's
     operator (P3); everything that judges a result runs on T(f).
  4. **The fallback chain, per chart** (W13): step 1 the requested method (ABF++ by
     default; the planar fast path for coplanar, unpinned charts in the Auto and
     SeamsThenAuto modes), step 2 LSCM, step 3 Tutte+SD, step 4 one chart per face
     (Tutte+SD on non-planar faces), step 5 a projection of each face along T(f)'s axis.
     Later steps see only pending charts; an accepted chart is never re-solved or moved.
  5. **Acceptance** of each chart, in order: finite, converged, no flipped (non
     near-degenerate) triangle, non-zero area, no self-crossing or touch, then the
     distortion bound (angle p95 ≤ 2.0, area p95 ≤ 2.5). Steps 4–5 check validity only.
  6. **Feedback** (W14): a chart rejected only for the bound or a self-overlap is split
     in two (seeds in the worst area, two-source region growing) and its pieces go
     through the next round, for up to min(⌈log₂ faces⌉, 12) rounds; otherwise step 4.
  7. **Packing** (W16): conservative coverage masks with padding, bottom-left bitmap
     placement in five orientations (or a skyline), Fit or Fixed density, UDIM tiles,
     plain pages or a lightmap; `PackMode::None` leaves charts where the solver put
     them.
  8. **The write** (W17): UVs per corner, chart ids (offset past ids outside the scope),
     `uv.L.page`, and seams by the seam rule (added seams set; Auto mode clears the
     layout's seams on charted faces; a partial unwrap seams its scope boundary).
- **Guarantees** (`api.h`): never throws (an exception gives `Internal`), never writes a
  non-finite UV, never writes the client's `TessCache`, deterministic (below).
  Rebuilding the chart set from the written layout gives the result's charts, except
  in Auto mode with `write_added_seams` off.

## The stages

| Stage | What it solves | Notes |
|---|---|---|
| LSCM | Conformal energy, one linear solve | Two anchors at their 3-D distance; pins as constraints; optionally rotated to principal axes (off by default) |
| Tutte | Mean-value or uniform weights, boundary on a circle | Bijective start; solved by GMRES with a factored preconditioner |
| ABF++ | Angles by Newton on the reduced system, then an LSCM-like reconstruction | Up to 3 regularization retries; weights clamped at 2⁻⁶ rad |
| ARAP | Local/global from LSCM's start (Tutte's if LSCM's isn't valid), then a guarded Newton stage if local/global flips a triangle or doesn't converge | The local/global matrix is factored as the scalar Laplacian (W9b) |
| Tutte+SD | Symmetric Dirichlet by Newton under the flip guard, from LSCM's layout (else Tutte's) | Retried from Tutte's start if the LSCM start doesn't converge |

- **Triangle classes** (`classes.h`): near-degenerate (2A ≤ 2⁻²⁰ L₁²), thin (needle or
  cap: sin of the smallest angle ≤ 2⁻⁶, weight 2⁻⁴), good. Recipes give near-degenerate
  triangles stand-in terms only.
- **The flip guard** caps each Newton step so no guarded triangle flips (`max_step`).
- **Budgets count iterations and evaluations, never time** (P1; `defaults.h`).
- **Linear solver** (`param/linear.h`): every factorization goes through
  `UvLinearSolver`: supernodal LDLᵀ, ordering `Auto` (AMD below 4·10⁶ upper entries, nested
  dissection above; 1.5·10⁶ for the Newton stages), the scalar mode for ARAP. Same bits at
  any thread count.

## Determinism and robustness

- **Strict is the only mode.** `Determinism::Relaxed` is accepted and behaves as
  Strict (W17 decision 5).
- **Thread counts:** byte-identical layouts at 1, 2 and all of the pool's threads (12 on
  the measuring machine) on every default-sweep run (W18).
- **Compilers:** clang-cl and MSVC give the same 647 layout hashes; the per-platform hash
  files under `tests/data/uv/determinism/` report and never gate (W18).
- **Probes** (§5.3): power-of-two scales and representable translations are
  bit-identical; axis maps and loop-head rotations agree within rounding except where
  ties break differently (feedback splits, T(f) of cocircular or non-planar faces),
  which the owner accepted as tie effects (W18, W18b). Probes measure; they don't gate.
- **The owner's scope (2026-12-06):** one fix attempt per failing case, then it is
  recorded; no tuning loops; the fallback is per chart.

## What is measured, and where

- **The expectation table** (`tests/gen/uv_cases/expect*.cc`, §8.3): 219 entries over
  62 generated cases, per method family; checked by the `test_uv_expect_*` tests (short
  sweep, and `*_long` under the ctest label `long`).
- **Benchmarks** (manual targets, not ctests):
  - `bench_uv`: §8.3's wall-time table: per stage on Z1 (M, L, XL), charting from seams
    and automatic charting on Z1 and Z2, and the whole `unwrap()` and `pack()` on Z1, Z2,
    K1 and the largest point of each group; single-threaded and threaded (W19).
  - `bench_uv_xl`: one stage on Z1 at any size, with the solver, ordering and kernel
    selectable (W9b step 6).
- **uvlab** (`ut_uvlab`, [docs/uvlab.md](../uvlab.md)): renders and metrics for the
  generated cases, Blender's unwraps and the local .blend meshes, as a static HTML
  report; `--timing` adds wall times by phase.
- **The .blend meshes** (OI-UV-1): private and local only. `test_blend_mesh` and uvlab
  read them from `UBERTOPO_BLEND_DIR` and skip without it. Nothing derived from them is
  committed.
- **The mutation script** (`tools/uv/mutate.mjs`): a bounded, hand-written mutant list
  over `uv/`, run against the short UV tests (W19).

## Limits the owner accepted

- Per-side charts for two-sided faces are later (P6, OI-UV-7).
- Groups in packing take disjoint page ranges; `keep_pinned_in_place` holds in the first
  group only; overflow under a page limit uses Fit's smallest trial (W16).
- Shape packing keeps at most 2 GiB of page bitmaps: over 999 pages at 4096 texels, 64 at 16384. Charts past that
  are Overflow (plan 2026-12-20-uv-commands; not yet seen by the owner).
- Slow packing of long thin strips (D5, G5: 25–100 s a `pack()` in W17; W19 measured
  121 s for G5 and 252 s for D5 on a slow day) is a follow-up only if a consumer needs it
  (W17 decision 6).
- A partial unwrap packs only its own charts and seams its scope boundary (W17).
- Tie effects under exact probes (feedback splits, T(f) of cocircular faces) are
  accepted (W18, W18b).
- The wall-time targets and where they are missed: the built log, W19.
