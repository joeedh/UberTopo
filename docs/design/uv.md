# UV generation, as built

- **Status:** as built at the end of phase 3 (W19, 2026-12-08). DEC-026.
- This page gives a short map of the UV system as the code implements it. The reasons,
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
| `uv/keep_islands.h` | `islands_of()` and `keep_islands()`: keep the islands of each layout apart after an edit that replaces faces |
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
     bound (angle and area p95 ≤ 0.5). Two planar charts never merge across a fold. A chart
     lies flat if it is coplanar, or its largest triangle distortion is at most `kChartFlat` = 0.02
     (log2 of the normalized Angle or Area, about 1.4%). Two flat charts merge only if their union
     is flat too; a coplanar union always passes. So a pitched-roof house unwraps without stretch.
     Owner decision (2026-12-21), narrowing W15b's decision 3: a planar chart no longer joins a curved
     one that lies flat, such as a cylinder's side, if the union is stretched; it may still join one
     that is stretched itself, such as a piece of a torus. Pyramid roofs stay slightly stretched (1.15:1).
     `MergeOptions::keep_flat` (default on) turns the rule off.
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

## Layouts, commands and undo

- **A layout** is the columns `uv.<name>.coord/seam/pin/chart/page` (`page` only when packing). A complex has no default layout.
- **One undo step.** `uv::unwrap(Editor&, ...)` commits one transaction per barrier and one for the values. `UnwrapReport::txns` lists them, and `EditCommand` takes them back as one step.
- **Column edits** go through `Editor::edit_columns`: a list of add, remove and rename edits, checked as a whole before anything is written, as one barrier with one snapshot. A first unwrap takes two transactions. The triangles, grid and BVH read no UV column, so they are kept across these edits.
- To rename a column, the editor calls litestl's `AttrGroup::rename`. It keeps the column's pages and mixing policy; a copy would double the layout's memory.
- **Faces with no place** get no UV (`UnwrapOptions::clear_unplaced`), so excluded faces and unplaced charts can't overlap placed ones.
- **Commands** (`dcc/complex_unwrap.h`, `dcc/complex_layouts.h`): `ubertopo.complex.unwrap`, `listLayouts` (no undo), `renameLayout`, `deleteLayout`. Delete and rename run `core.attribute.setActive` as a sub-command, so one undo takes back the layout and the active name.
- **Active set:** an unwrap that finds the block's active UV set empty makes its layout active (`madeActive`). A name already set stays, even one that names no layout. The name is skipped, and the unwrap still succeeds, when the host has no coredcc scene types or the block's names are unread.
- **NUL in a name:** coredcc stops the program on one, so `listLayouts` leaves such layouts out and counts them in `unnameable`. A rename of a layout doesn't rename a shader node that names it; forgedcc keeps that name as text.
- **Undo cost:** each barrier snapshot counts as a whole copy of the complex in coredcc's 256 MB history, though most pages are shared. Over about 50 MB, a first unwrap can drop older undo steps; over about 250 MB, one delete or rename can. A record of only the changed columns would avoid that. It is not built.
- **Time:** the unwrap command runs on the calling thread and can't be cancelled.

## Keeping islands apart after an edit

- **Purpose:** an edit that replaces faces, such as a chamfer, can leave a new edge between two islands without a seam. The next unwrap by seams would then lay out both islands as one. `uv::keep_islands()` (`uv/keep_islands.h`) marks such edges. It reads and writes no UVs.
- **Use:** call `islands_of()` before the edit with the faces around it (`faces_around()` finds them). After the edit, call `keep_islands()` with the new faces, the old face that each one follows, and the vertices at the new edges. `ubertopo.complex.chamfer` does this for every layout. The function doesn't know about chamfers, so generators can use it too.
- An edge becomes a seam when the two faces of the edge belong to different islands. A new face belongs to the island of the face it follows.
- Some new faces are cut off from the island of the face they follow and would form a separate island. Such faces instead join the neighbouring island across their longest shared edge, and that edge stops being a seam.
- **What counts as an island** is the same as in `build_chart_set()`, except for faces that can't be triangulated: `islands_of()` gives them an island, because finding them takes much longer.
- **Undo:** all layouts are changed in one transaction, which nests in an open one. There is none if nothing has to change. No column is ever added; a layout without a seam column has no seams to lose.
- **Limits:** the edit itself must keep old faces connected. If it cuts an island in two, no mark can join the parts again. An unwrap can still make more charts than there are islands, as it cuts those that can't be laid flat.
- **Results, times and tests:** [stage-4-islands.md](../plans/2026-12-30-chamfers/stage-4-islands.md).

## Packing and the write

- **Coverage:** a chart's mask is conservative: a pixel is covered if its square, grown by the margin, meets a triangle (strict inequalities, so touching is not covering). Masks are stored as row runs.
- **Padding:** each placed chart's mask is dilated by p on its page, and a candidate's undilated mask is tested against that, so at least p empty texels separate charts. The `float2` rounding of a packed UV is inside the placement margin, so `measure_pack` (on the stored UVs) never sees a chart larger than placement did.
- **Placement (Shape):** five orientations (0°, 90°, 180°, 270°, and the minimum-area rectangle's angle, taken from hull edge directions with no trig). Charts go in order of UV area, then boundary length, then smallest persistent ID, each at the candidate with the lowest (page, top row, x, orientation). Pages are 1-bit bitmaps, reused across Fit trials. Skyline mode is the fast alternative: bounding boxes on a bottom-left skyline.
- **Density:** texture density d is texels per world unit. Fixed uses d as given (a page limit lowers it). Fit, the default, takes the largest d at which every chart fits in `max_pages` pages per group: start from an area bound, halve until a trial fits (at most 16 halvings), then 8 bisection trials in log₂ d. One d covers every group, so texel density is uniform across texture sets. Pinned charts keep their scale and are left out of the area bound.
- **Statuses:** `Placed`, `PinnedPlaced`, `PinnedKept`; `Shrunk` (larger than an empty page, placed alone at the largest scale that fits); `ZeroArea` (zero UV or 3-D area, or a non-finite UV; UVs kept as given); `Overflow` (past a page limit or the page cap; UVs kept as given, recorded as a limit).
- **Pages:** UDIM page p is tile (p mod 10, ⌊p/10⌋), number 1001 + p counted from `first_page`. Each group takes its own disjoint page range, so no two groups share a tile. Shape packing caps pages per group (UDIM: 999 − `first_page`; plain: 4096). Lightmap: plain pages, padding 2, half-texel inset.
- **Write** (`uv/api.h`): each corner gets its packed UV. Chart ids are offset past every id held by a face outside the scope. `uv.L.page` holds the page, or NONE when the chart is not placed. The page column defaults to 0, so a face never written reads page 0. A chart with a non-finite UV is dropped whole and counted (expected 0).
- **Seams in the write:** Seams and SeamsThenAuto keep the layout's seams and set the added ones. Auto clears the seams the unwrap replaces (edges whose coedges all lie on the final chart set), then sets the added ones. A partial unwrap sets its scope boundary as seams, so a rebuild from the layout gives the same charts.
- **Editor path:** one undo step for the values (`set_attr_bulk` once per column, in one transaction), plus one barrier per column it had to add (seam, chart, page): at most four steps. It refuses up front when the complex is frozen or a column is missing inside an open transaction.
- **`Editor::set_attr_bulk`** (`OpKind::SetAttrBulk`): one journal op, dynamic columns only, no validation (an attribute-only write cannot change validity). Rows are captured for undo and rollback but not marked in the index, grid or `EditTess`. Marking them would make the next flush re-triangulate every face, because `TessCache::build` drops the row keys. Undo's restore still marks the rows it restores.
- **Caches:** the editor path reads `ed.tess()`, so only rows marked since the last flush are re-triangulated. The bulk path reads the caller's cache if it is current for the complex, else builds a private one. Neither path writes the caller's cache, and UV columns do not stamp it, so it stays current.

## Determinism and robustness

- **UV generation always runs in Strict mode.** It accepts `Determinism::Relaxed` and treats it the
  same as Strict (W17 decision 5).
- **Thread counts:** byte-identical layouts at 1, 2 and all of the pool's threads (12 on
  the measuring machine) on every default-sweep run (W18).
- **Compilers:** clang-cl and MSVC give the same 647 layout hashes; the per-platform hash
  files under `tests/data/uv/determinism/` report and never gate (W18).
- **Probes** (§5.3): power-of-two scales and representable translations are
  bit-identical; axis maps and loop-head rotations agree within rounding except where
  ties break differently (feedback splits, T(f) of cocircular or non-planar faces),
  which the owner accepted as tie effects (W18, W18b). Probes measure; they don't gate.
- **What a thread count controls:** chunked loops take their bands from `task::ScopedBandCount`, but the supernodal factorization uses the pool's workers, not the band count. Inside a pool worker both run serially. The determinism test therefore runs the whole unwrap as one pool task at one band (every loop serial), at two bands, and at the pool's full width, so both ends of the solver are compared (W18).
- **The owner's scope (2026-12-06):** one fix attempt per failing case, then it is
  recorded; no tuning loops; the fallback is per chart.

## What is measured, and where

- **The expectation table** (`tests/gen/uv_cases/expect*.cc`, §8.3): 219 entries over
  62 generated cases, per method family; checked by the `test_uv_expect_*` tests (short
  sweep, and `*_long` under the ctest label `long`).
- You run the following **benchmarks** by hand, because ctest does not include them:
  - `bench_uv`: §8.3's wall-time table: per stage on Z1 (M, L, XL), charting from seams
    and automatic charting on Z1 and Z2, and the whole `unwrap()` and `pack()` on Z1, Z2,
    K1 and the largest point of each group; single-threaded and threaded (W19).
  - `bench_uv_xl`: one stage on Z1 at any size, with the solver, ordering and kernel
    selectable (W9b step 6).
- **uvlab** (`ut_uvlab`, [docs/uvlab.md](../uvlab.md)): renders and metrics for the
  generated cases, Blender's unwraps and the local .blend meshes, as a static HTML
  report; `--timing` adds wall times by phase.
- **The .blend meshes** (OI-UV-1): private and local only. `test_blend_mesh` and uvlab
  read them from `UBERTOPO_BLEND_DIR` and skip without it. New content derived from them is not
  committed. Earlier entries that name models or give per-model figures were kept by the owner's decision (DEC-026).
- **The mutation script** (`tools/uv/mutate.mjs`): a bounded, hand-written mutant list
  over `uv/`, run against the short UV tests (W19).

## Why it is built this way

- **Solver seam, not a litestl change.** `UvLinearSolver` is a `solve::LinearSolver`, the extension point `SolveOptions::linear_solver` provides, so the scalar mode and the preconditioner need no litestl change. `Ldlt` stays as the test oracle.
- **ARAP's scalar mode.** It factors the scalar Laplacian L in place of L ⊗ I₂ and solves u and v as two right-hand sides. It is taken only when every v entry of the reduced matrix equals its u entry and every u–v coupling is exactly zero, checked at each factorization; otherwise the full matrix is factored. Not built: a scalar `Problem(n, 1)` (ARAP's rows and local steps are 2-D) and a scalar mode in litestl's `LocalGlobal`. The default sweep never fell back (144 scalar factorizations).
- **Ordering threshold.** On the stages' matrices, nested dissection's factor is 13–25 % smaller than AMD's and factors 1.4–2.4× faster, but its ordering costs 1.3–3.3× more. A stage that factors once (LSCM, Tutte, ARAP's local/global) breaks even near 5·10⁶ upper entries on the grid at one thread, so 4·10⁶ stays. A stage that factors about four or more times per analysis (Tutte+SD, the Newton stages) gains from nested dissection from about 1.5·10⁶, hence `defaults::kAutoNdMinNnzNewton`.
- **`drop_zeros` rejected for LSCM.** It speeds the grid (8.3 s to 5.7 s) and slows the sphere (7.7 s to 13.2 s); see [debugging-uv.md](../debugging-uv.md).
- **XL figures** (Z1 at 10⁶ triangles, one thread, `Sse2`, 2026-12-06): LSCM 8.3 s grid and 7.7 s sphere; ARAP local/global 6.1 s; ABF++ on the sphere 29.1 s; Tutte+SD on the sphere from LSCM 44.2 s. The reference machine ran 2.2–2.4× slower on 2026-12-08, so compare ratios, not seconds, across days (W19 log).
- **Feedback before step 4.** A chart that steps 2–3 reject only for the bound or an overlap is split before step 4 (owner, 2026-12-07). Without this, D2 (r = 0.01) ended at step 4 in 608–832 pieces and T2 in float in 128; with it, D2 has 2 pieces and T2 float 8.
- **Step 5 projects along T(f)'s axis, not one triangle per chart.** UVs are stored per corner and the triangles of a face share corners, so a face cannot be split into triangle charts. Projecting along T(f)'s own axis keeps each of its triangles valid in exact arithmetic.
- **Pins are ignored by the projections** (steps 4–5 and the planar fast path). Pinned charts are kept out of the fast path. Tutte+SD at step 4 keeps its pins.
- **Automatic charting's defaults are fixed, not tuned.** A face joins within 75° of its chart's proxy normal, the cost budget is 1, the compactness and boundary weights are 0.5 each, and there are two Lloyd passes. The effective cone is about 58–64° for a face joined by one edge, and one proxy normal per chart cannot cover a cylinder's side with fewer than three charts. The merge pass is the fix, not a change to the growth weights.
- **Merging** keeps a union only if the pipeline's own step-1 method, with its flip pass and acceptance, accepts it and its normalized angle and area p95 are both ≤ 0.5. The split bound stays at 2.0 and 2.5. Two planar charts merge only into a planar union. Budgets: 8 candidate builds per chart, and work ≤ max(64 × rows, 2²⁶) units; neither binds on C4. Merges stay inside one base chart, so `SeamsThenAuto` keeps its marked seams, and the pass runs once, so feedback cannot re-merge.
- **Determinism.** Every tie breaks by persistent-ID rank. On symmetric meshes the chart counts differ between double and float or Lattice because the ties do ([debugging-uv.md](../debugging-uv.md)).

## The test suite

- **Tiers:** short tests (no label) run in the push tier. `_long` tests (label `long`) run in the full tier and in release CI. The sanitized presets (`test-sanitized`) exclude `long`, so no UV long test runs under ASan, UBSan, TSan or MSVC ASan.
- **Family tests** (`test_uv_expect_<family>`): the short run skips K1 at n = 100 (10⁴ charts of two triangles), which was 88–93 % of each family's short time. That point runs in the `_long` twin. Without it a short family test takes 6–8 s, against 58–108 s with it (2026-12-08). The cost is about 2.5 ms per chart; see [debugging-uv.md](../debugging-uv.md).
- **`test_uv_api`:** its short run packs only G2, C6 and P8 (`kShortPacked`), since packing was about 90 % of its time. `--all` and `--case` pack as before.
- **`test_uv_expect_pack_long`** runs K1 n = 100 only (`--long`). `--all` runs every point.
- **Manual, not ctests:**
  - `test_uv_expect_unwrap_long`: `test_uv_api_long` checks the same `kUnwrap` entries on every default case, through both write paths. `--all`, `--reports` and `--under` remain for manual runs.
  - `test_uv_probes_long`: it measures only, so it cannot fail on a difference, and `test_uv_api_long` already runs the same cases for crashes. Run `test_uv_probes --all` by hand.
- **Kept as a ctest:** `test_uv_determinism_long` (the longest UV test; it measures only) runs in the release jobs only.
- **Kept in full:** every phase-3 support file is in use. The W19 mutant-killing checks are small additions inside existing tests and cost nothing measurable.
- **Times** (2026-12-08, a slow day, about 2.5–3× a normal one): the short suite (`ctest -j2 -LE long`) went from 476 s to 91 s of wall time, with 115 of 115 passing. The phase-3 UV tests' short time went from 822 s to 95 s.

## Limits the owner accepted

- Per-side charts for two-sided faces are later (P6, OI-UV-7).
- Packing groups take disjoint page ranges. DCC tools restart each group at 1001 instead; that variant is not built (W16 review, finding 1).
- Groups in packing take disjoint page ranges; `keep_pinned_in_place` holds in the first
  group only; overflow under a page limit uses Fit's smallest trial (W16).
- Shape packing keeps at most 2 GiB of page bitmaps: over 999 pages at 4096 texels, 64 at 16384. Charts past that
  are Overflow (not yet put to the owner).
- Slow packing of long thin strips (D5, G5: 25–100 s a `pack()` in W17; W19 measured
  121 s for G5 and 252 s for D5 on a slow day) is a follow-up only if a consumer needs it
  (W17 decision 6).
- A partial unwrap packs only its own charts and seams its scope boundary (W17).
- A partial unwrap's scope boundary splits a hand-seamed chart for good, and a remainder keeps its chart id even when it becomes disconnected. An option to widen the scope to whole touched charts is open (W17 review).
- UDIM mode writes the tile index to `uv.L.page`, though the design says page is for non-UDIM modes. Kept, since it is the number pack reports (W17 review).

- Tie effects under exact probes (feedback splits, T(f) of cocircular faces) are
  accepted (W18, W18b).
- The wall-time targets and where they are missed: the built log, W19.
- A stage's charts run in pool chunks of 16. A very large chart among more than 16 charts factors on one thread (not built; see debugging-uv.md).
- ARAP's local/global is 6.1 s at 10⁶ on one thread, against the 5 s scalar target (accepted at the 15 s target).
- Tree–cotree cuts are pruned but not shortened; the Orient cut is an edge set, not one path; a face with holes is one dual node and can add extra cuts.
- A cylinder cap that merges into a side loses the planar fast path (ABF++, not exact). No C4 entry asks for `Exact` there.
