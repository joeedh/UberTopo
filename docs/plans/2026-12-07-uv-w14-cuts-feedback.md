# W14: cuts, feedback and the seam pipeline

- **Date:** 2026-12-07
- **Part of:** [UV phase 3](2026-12-03-uv-phase3.md), W14, under §4's "Scope limits (owner,
  2026-12-06)". Implements [the UV plan](2026-12-02-uv-generation.md) §4.4 (cuts, feedback),
  §4.6's feedback order and D7, on top of W13's chain
  ([2026-12-07-uv-w13-fallback.md](2026-12-07-uv-w13-fallback.md)).
- **Status:** v2, revised after its fresh-context review ("Review" below); **built**
  2026-12-07 (built log, W14). One addition while building: a chart that steps 2–3
  reject only for the bound or an overlap also goes to feedback before step 4 (built log).

## Owner direction that binds W14

- Scope limits (2026-12-06): one fix attempt per failing case, then record it; recording is
  the default; no tuning loops (thresholds, defaults and methods aren't moved to make one
  case pass).
- Per chart: "The fallback system should be per chart and shoudn't move valid charters to
  other methods just because one chart failed". Cuts and feedback touch only the chart
  that needs them; an accepted chart keeps its method and layout.
- W13 decisions (2026-12-07): route `wants_feedback` charts to feedback (§4.6); decide G6's
  `Fallback(1)` once feedback exists (record and recommend, don't tune); the `Fallback`
  and report-only `Refuse` entries of `kUnwrap` are W14's.
- T4's bow-tie verdict is left to W14's cuts and feedback, without relaxing the touch
  test.
- Tests stay quick: small meshes; anything slow is labelled `long`.

## Scope

- Topology cuts (§4.4), per chart that isn't a disk or a disk with holes:
  - closed: one shortest path between two far-apart vertices;
  - handles: a tree–cotree cut graph, pruned of dangling branches;
  - non-orientable: cut every orientation-conflict edge of the chart's BFS (the tree
    edges stay, so the chart stays connected and becomes orientable);
  - the topology check runs again on every piece; up to `kMaxCutPasses` (4) passes, then a
    chart still not a disk takes step 4 directly, as in W13.
- Feedback (D7, §4.4), per chart rejected at step 1 only for the bound or a self-overlap
  (W13's `wants_feedback`): split in two by region growing from two far-apart seeds in its
  worst area; the pieces run the chain again. At most min(⌈log₂ faces⌉,
  `kMaxFeedbackRounds`) rounds per original chart; a piece still failing after its last
  round goes straight to step 4 (§4.6: "A piece still failing after the last round takes
  step 4").
- The default distortion bound: already in `defaults.h` (2.0 / 2.5) and on in the real
  stages' acceptance (W10b–W12); W14 adds nothing to it, only routes its rejections.
- `unwrap_seams`, the seam pipeline (cuts, chain, feedback), and `write_added_seams`.
  The `unwrap` API, its options and `UnwrapReport` stay W17's.
- `test_uv_expect_unwrap`: the table's `kUnwrap` entries on the default sweep.
- Not in W14: automatic charting (W15), packing (W16), `unwrap` and the editor write
  path (W17).

## Files

- `uv/chart/chart_set.h`, `.cc`: `ChartOptions::added_seams`, a per-edge-row byte span
  (empty: none). In Seams mode an edge with a non-zero entry is a seam. Empty by default,
  so every existing caller is unchanged.
- `uv/chart/cut.h`, `.cc`: `plan_cut(k, cs, c, edges)` — the edges to cut chart `c`
  along, by class; `CutKind` (None, Path, CutGraph, Orient).
- `uv/chart/feedback.h`, `.cc`: `plan_split(k, cs, c, uv, metrics, hits, edges)` — the
  seeds and the region growing; `SplitReport` (seeds, worst-set size, why it couldn't
  split).
- `uv/param/chain.h`, `.cc`: `ChainOptions::feedback` (per chart: 1 = feedback may take
  it, 0 = its rounds are spent; empty = W13's behaviour); `ChainChartReport::to_feedback`.
  `ChainAttempt::within_budget`.
- `uv/seam_pipeline.h`, `.cc`: `SeamOptions`, `SeamResult`, `SeamReport`,
  `unwrap_seams`, `write_added_seams`.
- `uv/report.h`: the per-piece and per-root records (below).
- Tests: `test_uv_cuts` (small meshes: each cut kind, split, `added_seams`,
  `write_added_seams`, the pipeline's per-chart guarantee), `test_uv_expect_unwrap` (the
  table), CMake.
- Each new file stays well under 40 KB; `chain.cc` (22 KB) grows by a few lines.

## API (sketch)

```cpp
// chart_set.h
struct ChartOptions { ...; std::span<const uint8_t> added_seams; /* per edge row; Seams mode */ };

// cut.h
enum class CutKind : uint8_t { None, Path, CutGraph, Orient };
template <C> CutKind plan_cut(const topo::Complex<C>&, const ChartSet&, uint32_t c, Vector<uint32_t> &edges);

// feedback.h
struct SplitReport { uint32_t seed[2]; uint32_t worst; const char *fail; };
bool plan_split(const topo::ComplexBase&, const ChartSet&, uint32_t c, std::span<const float2> uv,
                const MetricsReport&, AcceptCode why, Vector<uint32_t> &edges, SplitReport&);

// chain.h
struct ChainOptions { ...; std::span<const uint8_t> feedback; };
// ChainChartReport: uint8_t to_feedback; ChainAttempt: uint8_t within_budget

// seam_pipeline.h
struct SeamOptions { ChainOptions chain; bool cuts = true, feedback = true;
                     int max_rounds = defaults::kMaxFeedbackRounds; };
struct SeamRoot {            // one per seam chart of the input (round 0, before cuts)
  ChartClass cls; uint32_t faces, cuts, splits, pieces; uint8_t rounds, limit;
  ChainStep step;            // the highest step any piece ended on
  MethodStatus status;       // Ok iff every piece is
};
struct SeamPiece { uint32_t root; uint8_t round; ChainChartReport chain; }; // a finished chart
struct SeamReport { Vector<SeamRoot> root; Vector<SeamPiece> piece; std::array<uint32_t,6> ended_at;
                    uint32_t failed, zeroed, cuts, splits, exhausted, split_failed, inconsistent; };
struct SeamResult {
  ChartSet charts;                    // final: the scope with every added seam
  Vector<float2> uv;                  // per UV vertex of `charts`; all finite
  Vector<uint32_t> cut_edges, split_edges, face_edges; // added seams, ascending edge rows
  MethodFlips flips;                  // round 0's flip pass
  SeamReport report;
};
template <C> ChartBuildCode unwrap_seams(const Complex<C>&, std::string_view layout, const TessCache<C>&,
                                         const SeamOptions&, SeamResult&, std::span<const uint32_t> faces = {});
/** Sets the layout's seam bit on every edge in @p edges (an outside write, P5). */
bool write_added_seams(topo::ComplexBase&, std::string_view layout, std::span<const uint32_t> edges);
```

## How the pipeline runs

- **Round 0 set:** the seam chart set over the scope (Seams, AllNearDegenerate excluded),
  as `parameterize` builds it. Each chart is a root; `root_of_face` and each root's round
  limit min(⌈log₂ faces⌉, `max_rounds`) come from it. Exclusions and forced seams are
  read from it.
- **Each round r** works on the pending faces only (round 0: all):
  1. Cut passes: build the chart set over the pending faces with `added_seams`; for each
     chart that isn't a disk or a disk with holes, `plan_cut` adds edges; rebuild; stop
     when no chart adds an edge or after `kMaxCutPasses`. Cuts count per root.
  2. The flip pass on the set, as `parameterize` runs it.
  3. `run_chain` with `feedback[c]` = 1 iff r < the root's limit and the chart has more
     than one face. A step-1 rejection for OverBound or Overlaps alone then stops the
     chart there (`to_feedback`); with `feedback[c]` = 0 it skips steps 2–3 and takes
     step 4. Every other chart runs W13's chain unchanged.
  4. Charts that finished: their corner UVs go into a per-coedge store; their report goes
     to `piece`. Their faces leave the pending set and are never solved again.
  5. Charts sent to feedback: `measure` once over their step-1 UVs (Normalized, overlaps
     within charts; ChainDebug's step-1 output), then `plan_split` per chart. The split
     edges join `added_seams`; the faces stay pending. A chart `plan_split` can't split
     (a single face, or region growing gives one region) has its faces marked so the
     next round gives it `feedback` = 0 (`split_failed`).
  6. Stop when nothing is pending. Rounds are bounded: every root's limit ≤ 12.
- **Step 4's faces:** a piece that ended at step 4 or 5 is laid out face by face; its
  internal edges join `face_edges`, so the final set has those faces as charts.
- **The final set:** built over the whole scope with every added seam (cut, split, face
  edges). Each corner's UV comes from the per-coedge store; a UV vertex whose corners
  disagree is counted (`inconsistent`, expected 0, tested) and takes its first corner's
  UV. Every UV is finite (W13's guarantee carries over: each piece's corner UVs are).
- **Per chart:** a round's chart set holds only pending faces, so a finished chart is
  never rebuilt, re-solved or moved. A finished chart's layout depends only on its own
  faces (W13's tests: bit-identical to a run on its faces alone).

## Cuts (`plan_cut`)

- The chart's graph: its UV vertices, and its chart edges (a mesh edge whose two
  coedges are in the chart and share UV vertices at both ends; read from the chart
  set's corners). Lengths: 3-D, from `uv_pos`.
- **Closed:** Dijkstra from the UV vertex with the smallest persistent ID; a = the
  farthest; Dijkstra from a; b = the farthest; cut the path a→b. Ties by persistent ID.
- **Handles (tree–cotree, Eppstein):** T = the shortest-path tree from that root over the
  chart edges and the boundary edges; C = a BFS spanning tree of the dual graph (faces
  plus one node per boundary loop, so a chart with boundary is treated as capped), over
  edges not in T; the cut graph is T plus the edges in neither, pruned of degree-1
  vertices. Its chart edges are cut (boundary edges are already open).
- **Non-orientable:** the chart set's face signs; an edge whose two coedges' directions
  disagree with the signs is a conflict; cut them all.
- After a cut the chart is rebuilt and checked again (a non-orientable chart may become
  one with handles, then a disk).

## Feedback (`plan_split`)

- **Worst area W:**
  - OverBound: faces with a triangle whose normalized angle distortion is over
    `angle_p95` or whose |area| is over `area_p95` (the bound's own thresholds); if
    none, the face of the worst triangle by max(angle/2.0, |area|/2.5);
  - Overlaps: the faces of the chart's overlapping boundary segments (`find_overlaps`
    hits within the chart).
- **Seeds:** w = W's worst face (OverBound) or its first face (Overlaps); A = W's face
  farthest from w; B = W's face farthest from A. If A = B, B = the chart's face farthest
  from A. Distances: Dijkstra on the face graph across chart edges, weight the distance
  between face centroids (3-D). Ties by face row.
- **Region growing:** two-source Dijkstra from A and B on the same graph; each face takes
  the nearer seed (ties to A). The chart edges between the two regions are the split.
  Each region is connected (it grows along its own predecessors).
- Why this rule: the split's boundary is the bisector of A and B, so it passes through W
  between them: through a spike's apex (D4), across the gap of a touching C (G2) or slit
  (T9), between a sphere's two distorted caps (D2, Z1, T1), down a cylinder's length
  (C2). Not tuned per case.

## Chain changes (`chain.cc`)

- `ChainOptions::feedback` non-empty: after step 1, a chart with `wants_feedback` and
  `feedback[c]` = 1 leaves pending with `to_feedback` = 1, its step-1 attempt recorded
  and no layout in `corner_uv` (set to (0, 0), not counted as zeroed); `ended_at[None]`
  counts it. With `feedback[c]` = 0 it skips steps 2–3 (masked out) and goes to step 4.
- Empty `feedback` (every existing caller, `test_uv_fallback`, its sweep): unchanged.

## Tests

- `test_uv_cuts` (small meshes, under a second):
  - `added_seams`: a quad grid with one row of edges added equals the same grid with those
    seams marked (`same_as`); empty span = W3a's set.
  - Closed: a cube (6 quads) → one Path cut, the rebuilt chart is a disk.
  - Handles: a small quad torus (e.g. 6×4) → CutGraph, the rebuilt chart is a disk (or a
    disk with holes); a torus with one boundary (a face removed) likewise.
  - Non-orientable: a Möbius strip of 8 quads → Orient, then a disk.
  - Feedback: a stub requested method that returns an OverBound-only rejection for a
    chart of more than one face, then accepts the pieces: the pipeline splits it, pieces
    are accepted at step 1, `splits` ≥ 1, no face at step 4.
  - Exhausted rounds: a stub that always rejects OverBound → pieces end at step 4 after
    the limit; every UV finite.
  - Per chart: two charts, one accepted at step 1 and one sent to feedback: the accepted
    one's UVs are bit-identical to a run without the other.
  - The final set's UVs are consistent (`inconsistent` = 0) and finite in every test.
  - `write_added_seams`: after writing the result's added seams, the Seams chart set
    without `added_seams` equals the result's final set (`same_as`).
- `test_uv_expect_unwrap`: every default-sweep case point, three coordinate types; the
  `kUnwrap` entries and the floor, evaluated on the final set with a `RunReport`:
  refusals (the final set's, plus PinsCoincide/PinsUnmet from each piece's accepted
  attempt's codes), `charts` (final charts), `pieces` (the most pieces of any root),
  `cuts` (cuts + splits), `fallback_step` (the highest step any piece ended on),
  NonDelaunay and Cloned (round 0's flip pass), `within_budget` (every attempt).
  Failing entries are listed as known failures with their cause after one fix attempt
  (W10b's mechanism, `uv_family_test.h`). If the default sweep takes more than ~30 s it
  moves to `long` and the short test runs a few small cases.

## What gets recorded (built log, W14)

- Each `kUnwrap` entry's outcome: pass, or recorded with its cause.
- Where charts end now: per final piece, the step (compare W13's 3,997 / 9 / 10 / 93 / 0),
  plus roots cut, splits, rounds used, exhausted pieces.
- G6 against `Fallback(1)`: the outcome and a recommendation for the owner.
- Existing results: W13's chain is unchanged when `feedback` is empty and `added_seams`
  is empty, so the existing family tests and `test_uv_fallback` can't change; the short
  tests are rerun, the long ones aren't (stated in the log).

## Review

Fresh-context review, 2026-12-07 (agent given this file, phase-3 W13/W14, §4.4, §4.6,
§4.8, §8.3 and the code). It confirmed the per-chart guarantee (a round's chart finishes
whole or goes to feedback whole; signs come from the smallest face ID, so finished
pieces rebuild identically), termination, and the conflict-edge cut. Findings and what
changed:

- **Must-fix:**
  - Overlap hits from one `measure()` over the round set are capped per grid chunk across
    charts, so one chart's split could depend on another's: hits are now found per chart
    (`find_overlaps` on a UV array where only that chart's UVs are set, `between_charts`
    off). A segment maps to the one judge triangle that uses its UV pair, then its face.
    Empty or truncated W: seeds are the chart's farthest face pair.
  - `pieces` for step-4/5 pieces: a root's pieces are its final charts, so each face of a
    piece laid out face by face counts as one piece.
  - No runner for `test_uv_expect_unwrap`: the test has its own loop (generate, build,
    `TessCache`, pipeline, evaluate on the final set with `case_out`, `face_of` and
    `out = nullptr`), reusing `KnownFailure` / `known_matches`.
- **Should-fix:**
  - A one-edge closed cut changes nothing (a one-edge slit's sides share their UV
    vertices): chart edges are defined by seams (the layout's, `added_seams`, forced),
    not by shared corners; a path of one edge is extended by one more edge from b; a
    pass counts as progress only if it adds a new edge. Tetrahedron test added.
  - The final set is built like round 0 (the caller's scope, Seams,
    `exclude_near_degenerate`), so the evaluator reads exclusions and forced seams from it.
  - Region growing can leave a pinch (A/B/A/B fans at a vertex): one pass after growing
    moves each region's smaller fans at a pinched vertex to the other region; a pinch
    that survives is left to the next round (recorded if it matters).
  - Ties by face persistent ID (§4.4), not row; in `plan_cut`, UV vertex ties by
    (persistent ID, UV vertex index).
  - `SeamOptions::feedback = false` passes an empty span (W13's behaviour), not zeros;
    the pipeline sets `chain.feedback` itself.
  - `to_feedback` is a third state in `chain.cc`: out of steps 2–5, its corners (0, 0)
    without counting `zeroed`, not counted in `failed`.
  - Tree–cotree: pruning repeats until no degree-1 vertex is left. Deviations recorded:
    no shortening of the cut graph beyond pruning; faces with holes as one dual node can
    add extra cuts (harmless); the Orient cut is an edge set, not one path.
  - `Fallback(step)` on a split root: the highest step any of its pieces ended on, so a
    root whose pieces all pass at step 1 counts as 1. Stated for the owner with G6.
  - Tests added: an Overlaps split on a real grid with a slit; `cuts` and `feedback` off
    give `parameterize`'s layout bit for bit; a chart accepted in round 0 is unchanged
    when a sibling chart is cut; the tetrahedron. A thread-count test is left out (no
    thread control in the test harness; the code is sequential apart from the existing
    deterministic stages).
- **Nit:**
  - A chart `plan_split` can't split spends one more round before step 4: noted, kept
    (rare: single-region growth only).
  - The feedback stub accepts charts of at most k faces.
  - `cuts` is a total and `pieces` a maximum over roots; for multi-chart cases `Cut`
    reads the worst root.
  - OverBound's W compares each triangle with the chart-level thresholds; it can be
    large and scattered, which only moves the seeds apart.
  - Step-1 UVs come from `ChainDebug` (moved, not copied).
  - `write_added_seams` writes every added seam (cut, split and face edges) and creates
    the seam column if missing.
