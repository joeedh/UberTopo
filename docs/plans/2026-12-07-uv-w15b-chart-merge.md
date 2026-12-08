# W15b: chart merging

- **Date:** 2026-12-07
- **Part of:** [UV phase 3](2026-12-03-uv-phase3.md), W15 (follow-up), under §4's "Scope
  limits (owner, 2026-12-06)". Builds on W15's automatic charting
  ([2026-12-07-uv-w15-auto-charting.md](2026-12-07-uv-w15-auto-charting.md)) and W14's
  seam pipeline.
- **Status:** v1, draft for its fresh-context review.

## The owner's decision (2026-12-07), verbatim

Asked whether to raise C4's cylinder and torus limits or build a merge pass, and whether to
leave the tiny torus charts: "For 1, 2 Lets do chart merging now. Recommendations for 3
are fine."

- 1 and 2: build a merge pass, so C4's cylinder (≤ 4) and torus (≤ 8) get near their
  limits by merging, not by tuning growth weights; the tiny charts are absorbed by it.
- 3 (recommendation kept): `Charts` for `kAutoChart` counts charts after charting and
  cuts, before feedback; `kUnwrap` counts final pieces.

## Owner rules that bind W15b

- Scope limits (2026-12-06): one fix attempt per failing case, then record it; no tuning
  loops. The merge rule and its budgets are fixed here before C4 is run. If the cylinder
  ends at 5, it is recorded, not tuned.
- Per chart: "The fallback system should be per chart and shoudn't move valid charters to
  other methods just because one chart failed". A rejected merge leaves both charts as they
  were; an accepted one changes only the two charts merged.
- C4: if the cylinder and torus meet ≤ 4 and ≤ 8 the entries stay; if not, the measured
  counts are recorded with recommended limits. No other table entry changes.
- Tests stay quick (C4's meshes are 46–512 faces); anything slow goes under `long`.

## Scope

- A merge pass after `auto_chart` in `unwrap_auto` (Auto and SeamsThenAuto), before the
  pipeline's cuts, chain and feedback.
- An option to turn it off; on by default in `unwrap_auto`.
- Its report (attempts, merges, rejections by reason, budget use) in `AutoChartReport`.
- Unit tests in `test_uv_auto`; C4 rerun in `test_uv_expect_auto`, with the merge counts
  printed; the built log's W15b section.
- Not in W15b: cone proxies, changes to W15's growth or its defaults, merging in Seams
  mode, merging after feedback.

## Design decisions

### What a valid merge is

A candidate merge of charts a and b (neighbours in the same base chart) is accepted only if
the merged chart would be accepted at step 1 of the chain exactly as the pipeline will run
it:

- **Build:** the chart set over the union's faces only (scope = a ∪ b), built as round 0
  builds it (Seams, `exclude_near_degenerate`, `ignore_layout_seams` in Auto, the current
  auto seams as `added_seams` with the a–b edges cleared). It must be one chart.
- **Topology:** its class must be `Disk` or `DiskWithHoles`: what the pipeline solves
  without a cut. A union that is closed, has a handle or isn't orientable is rejected
  without a solve, so the pipeline's cut passes never undo a merge.
- **Planar charts:** two charts that are each exactly coplanar (`chart_is_coplanar`) merge
  only if the union is coplanar too. This keeps a box's sides apart (a fold between two
  planar charts is developable, so the solve alone would merge a cube into a cross and
  break C4's cube entries `Charts ≤ 6` and `Exact`). A coplanar chart may merge with a
  curved one (the tiny torus charts are single planar faces and must be absorbable; a
  cylinder cap may join a side chart). The check needs no solve.
- **Distortion:** the method step 1 would use is run on the union, with its own
  acceptance and the default bound (`AcceptOptions`, `kBoundAngleP95`, `kBoundAreaP95`):
  `PlaneMethod` if the union is coplanar and unpinned (the planar fast path), else
  `ChainOptions::requested` (null: the registry's ABF++). Before solving, the flip pass
  runs on the candidate set as the pipeline runs it (`TessOverlay::flip`,
  `apply_overlay`). Accepted iff the chart's outcome is Ok and its verdict
  `AcceptCode::Ok` (finite, converged, no flip, area, no self-overlap, within the bound).
  A method with no `ChartReport` (a test stub) is judged by `ChainOptions::stub_accept`,
  as the chain does.
- No cheaper developability proxy first: the real solve is the only test (correctness
  over speed); the budgets below bound the cost.
- If the requested method doesn't read the seam chart set, the pass does nothing and says
  so in its report.

### Merge order

- **Smallest chart first:** a heap of live charts keyed by (face count, chart id). Face
  count, not area, so the key is an exact integer and tiny charts come first.
- Popping chart a: its neighbours are tried in order of shared boundary length (3-D,
  summed over the shared edges, from the base set's positions) descending, then by
  neighbour id. The first accepted merge is applied; the merged chart takes the smaller
  id, gets a new version and is pushed again. If none is accepted, a is settled (not
  pushed again), though a later neighbour can still absorb it.
- A pair that was rejected is not retried until one of the two charts changes (each side
  of the pair keeps the two charts' versions at rejection).
- Chart ids are W15's (numbered by seed rank, which is by persistent ID), so every tie is
  by persistent ID. Sequential and deterministic.
- Merges never cross a base chart (adjacency is over the base set's chart edges), so
  SeamsThenAuto keeps every marked seam.
- After the pass the surviving charts are renumbered in order of id; `chart_of_face`,
  `charts` and `edges` in `AutoChartReport` describe the merged partition, and the seam
  bytes of every merged boundary are cleared.

### Cost bound

- Attempts (candidate builds) ≤ `kChartMergeAttemptsPerChart` (8) × the charts before
  merging.
- Faces solved (summed over candidate solves) ≤ `kChartMergeFaceBudget` (64) × the faces
  in scope.
- When either runs out the pass stops; the charts as merged so far are kept; the report
  says which budget ran out. Each attempt costs one chart-set build over the union (some of
  its per-row arrays are sized by the complex's capacity: O(F) per attempt, noted for
  large meshes) and at most one solve of the union.
- Both numbers are budgets, fixed here before C4 is run; whether they bind is reported.

### Where it runs, and why feedback can't undo a merge in a loop

- In `unwrap_auto`, between `auto_chart` and `unwrap_seams`: the merged partition's seams
  are `initial_seams`, so every merged chart is a root, and `SeamReport::charted` (round
  0's charts after cuts, `kAutoChart`'s `Charts`) counts the merged charts.
- The pass runs once and never again: the pipeline doesn't call it, so feedback can't
  trigger a re-merge and nothing can oscillate.
- A merged chart was accepted at step 1 under the pipeline's own build, flip pass, method
  and acceptance, so the pipeline normally accepts it at step 1 and never sends it to
  feedback. If it did differ (a solve not bit-identical between the one-chart build and
  the full build), the chart is handled per chart as any other: feedback splits it, and
  the split is final. The C4 test reports pieces that took feedback or ended past step 1
  so such a case is visible.

### Tiny charts

- Not a separate rule: they come first in the order (face count), and each is absorbed by
  its longest-boundary neighbour whose union passes. A tiny chart no neighbour can take
  stays and is counted in the report (`left_small`: charts of at most 2 faces after the
  pass).

### Options and defaults

- `MergeOptions { bool enabled = true; int attempts_per_chart; int face_budget; }` in
  `AutoOptions::merge`; on by default in `unwrap_auto`. `enabled = false` gives W15's
  result bit for bit (tested).
- Seams mode doesn't chart, so it doesn't merge.

### Planar fast-path charts

- They take part, under the planar rule above: two coplanar charts merge only into a
  coplanar union (solved by `PlaneMethod`, so it keeps the fast path and `Exact`); a
  coplanar chart can merge with a curved one (solved by the requested method).

## Files

- `uv/chart/merge.h`, `.cc` (new): `merge_charts<C>`.
- `uv/chart/auto.h`: `MergeOptions`, `MergeReport`; `AutoChartReport::merge`.
- `uv/param/defaults.h`: `kChartMergeAttemptsPerChart`, `kChartMergeFaceBudget`.
- `uv/param/chain.h`, `.cc`: `run_chain_step` (the chain's per-step run with stub
  acceptance and the overlap re-run, made public so the merge test judges a chart as
  step 1 does).
- `uv/seam_pipeline.h`, `.cc`: `AutoOptions::merge`; `unwrap_auto` calls the pass.
- Tests: `test_uv_auto.cc` (unit tests), `test_uv_expect_auto.cc` (merge counts printed,
  known failures updated to what is measured).
- uvlab's `auto` method uses `unwrap_auto`'s defaults, so its renders show merged charts
  with no change.
- Every file stays under 40 KB (`seam_pipeline.cc` 17 KB grows by a few lines).

## API (sketch)

```cpp
// chart/auto.h
struct MergeOptions {
  bool enabled = true;
  int attempts_per_chart = defaults::kChartMergeAttemptsPerChart; // 8
  int face_budget = defaults::kChartMergeFaceBudget;               // 64 x scope faces
};
struct MergeReport {
  uint32_t before = 0, after = 0;  // charts
  uint32_t attempts = 0, merges = 0;
  uint32_t rejected_class = 0, rejected_fold = 0, rejected_accept = 0;
  uint64_t faces_solved = 0;
  uint8_t out_of_attempts = 0, out_of_faces = 0, skipped = 0; // skipped: the method can't run
  uint32_t left_small = 0;         // charts of <= 2 faces after the pass
};
// AutoChartReport: MergeReport merge;

// chart/merge.h
template <C>
void merge_charts(const topo::Complex<C> &k, std::string_view layout, const topo::TessCache<C> &cache,
                  const LayoutView &view, const ChartOptions &base_options, const ChartSet &base,
                  std::span<const uint32_t> faces, const ChainOptions &chain, const MergeOptions &opt,
                  util::Vector<uint8_t> &seams, AutoChartReport &rep);
```

## Tests

- `test_uv_auto`:
  - cube: merging on, still 6 charts, every one planar and `Exact`; `rejected_fold` > 0
    (the planar rule is what stops it);
  - capped cylinder (small): fewer charts with merging than without; every merged chart is
    accepted at step 1 in the pipeline (no splits, no piece past step 1); every face in
    exactly one edge-connected chart;
  - `enabled = false` equals W15's result bit for bit (partition and UVs);
  - budget: `attempts_per_chart = 0` makes no attempt and leaves the partition unchanged;
  - determinism: two runs byte-identical;
  - SeamsThenAuto with a marked seam: no merge crosses it;
  - the pipeline's guarantees on each: UVs finite, `inconsistent` = 0, `uncovered` = 0.
- `test_uv_expect_auto`: C4 in double, float and Lattice; prints charts before and after
  merging, attempts, merges, rejections, faces solved, budget use, and pieces past step 1.
  Known failures are updated to what is measured (removed where an entry now passes).

## What gets recorded (built log, W15b)

- C4 counts before → after per mesh and type; each C4 entry's outcome.
- Merges attempted and accepted; rejections by reason; faces solved; time.
- Anything for the owner, with a recommendation.
- Existing results: Seams mode and every W13/W14 path are unchanged (the pass runs only
  in `unwrap_auto`'s Auto and SeamsThenAuto modes), so the long UV tests can't change; the
  short tests and the pipeline tests are rerun.

## Risks

- The default bound is loose (angle p95 2.0, area p95 2.5 in log2), so on a sphere the
  pass can merge to charts with much more distortion than W15's: within the bound, but
  visibly stretched. That is the owner's bound; if it reads badly on uvlab's renders, a
  stricter merge bound is a decision for the owner, not a tuning here.
- A cylinder's side can merge into a full tube (an annulus, `DiskWithHoles`) if ABF++
  lays it out within the bound; that is valid by the pipeline's own rules.
