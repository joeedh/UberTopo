# Debugging: UV charts and packing

Part of [the UV debugging guide](../debugging-uv.md): charting, seams, cuts, overlap tests, the fallback chain, determinism under relabelling, packing.

## A grid texture bends on a flat wall

- **Symptom:** a house of 7 flat faces, unwrapped with the default options, had a visibly bent
  grid on one wall. Every chart was accepted, with a distortion of up to 1.36:1.
- **Cause:** the merge pass accepted any union within 1.4:1. Automatic charting had made 5
  charts without stretch, and merging joined them into bent ones. The rule for coplanar charts
  didn't help, because a wall and a roof slope already shared a chart.
- **Fix / technique:** `MergeOptions::keep_flat`. To see whether merging bends a chart, compare
  the unwrap with `keep_flat` off, or with merging off, and look at the largest `Angle` and
  `Area` values. The p95 misses a bend in a small area.
- **Fixed (2026-12-21):** the flat-chart rule in `uv/chart/merge.cc`; see [design/uv.md](../design/uv.md), the pipeline's first stage.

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
  chart order, so the inner loop stopped at the first segment of another chart: about
  8 s per coordinate type. Filling the shared grid still took 7 s of that, since each segment
  spans much of a grid that is sized for all of them. Since 2026-12-30 each chart has a
  grid of its own when `between_charts` is off, and the unwrap takes 0.2 s. To find a hang like this, put timing prints between a
  run's stages (build, chart set, solve, acceptance, evaluation). Look for a step whose time grows
  with the number of charts (rather than with the number of triangles), because that step causes the hang.

## A chart flips between accepted and rejected when the solve changes by rounding

- **Symptom:** after a change that moves a layout only by rounding (another
  elimination order, 1.5·10⁻¹⁵ of the layout's size), T4 kind=0 is rejected as "the
  chart overlaps itself" by LSCM and ARAP, where it was accepted before.
- **Cause:** the case sits on acceptance's boundary by construction. The case T4 kind=0 has the shape of a bow-tie pinched at
  a vertex. At the pinch, the exact layout puts two UV vertices at the same point. In float they land about 10⁻¹⁵ apart, and acceptance's exact
  touch test (`uv/metrics/overlap.h`) fires when one lies on a boundary segment through
  the other. Which side of the segment it lands on is decided by the last bits of the
  solve.
- **Fix / technique:** list pairs of UV vertices closer than about 10⁻⁴ and print
  their float bits (`%a`) under both solves. Two vertices meant to coincide, sitting a
  few 10⁻¹⁵ apart, mean the verdict is rounding, not a regression. Such cases can't be
  oracle cases for a test that asserts the same acceptance. W14's cuts are what should
  resolve T4.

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

- **Symptom:** `test_uv_expect_unwrap --all` takes about a minute, and the case K1 n=100 accounts for 52 s of that time.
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
- **Technique:** an axis map introduces no rounding, but the map can change T(f) of cocircular faces.
  A different chart outcome on such faces therefore comes from a tie in the tessellation.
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

## A merge pass joins a cube's flat sides into a cross

- **Symptom (predicted in the W15b plan review, then ruled out by the rule):** with merging on, the six planar sides of a cube would merge into a cross, and C4's cube entries (`Charts <= 6`, `Exact`) would fail.
- **Cause:** two flat charts that meet at a fold form a developable surface. Acceptance therefore passes a solve of the union within the bound, although the union is not flat.
- **Fix / technique:** two coplanar charts merge only into a coplanar union, which `chart_is_coplanar` decides with no solve. Counted as `MergeReport::rejected_fold`. A coplanar chart may still merge into a curved one.

## A pin on a flat chart has no effect in Auto mode

- **Symptom:** a chart with a pinned UV vertex lies wherever the planar projection puts it, not where the pin asks.
- **Cause:** the planar fast path (`PlaneMethod`) and the projections of steps 4 and 5 ignore pins. Acceptance measures the chart normalized, so it does not notice.
- **Fix / technique:** the pipeline leaves a chart with any pinned UV vertex out of the fast path (`ChainOptions::planar` stays 0 for it). Tutte+SD at step 4 still keeps pins; the report counts the pinned faces projected by a projection.
