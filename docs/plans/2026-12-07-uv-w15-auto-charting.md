# W15: automatic charting

- **Date:** 2026-12-07
- **Part of:** [UV phase 3](2026-12-03-uv-phase3.md), W15, under §4's "Scope limits (owner,
  2026-12-06)". Implements [the UV plan](2026-12-02-uv-generation.md) §4.4 "Automatic
  charting" on top of W14's seam pipeline
  ([2026-12-07-uv-w14-cuts-feedback.md](2026-12-07-uv-w14-cuts-feedback.md)).
- **Status:** v2, revised after its fresh-context review ("Review" below); **built**
  2026-12-07 (built log, W15). C4: the cylinder and torus counts are recorded, as predicted.

## Owner direction that binds W15

- Scope limits (2026-12-06): one fix attempt per failing case, then record it; recording is
  the default; no tuning loops. Chart counts are reported, not tuned: the weights and
  thresholds below are fixed in this plan before C4 is run and are not changed to move a
  count.
- Per chart: "The fallback system should be per chart and shoudn't move valid charters to
  other methods just because one chart failed". Each automatic chart is a root of W14's
  pipeline and runs the chain on its own.
- W15's Done line: chart counts "reviewed with the owner on uvlab's renders". W15
  produces the counts and a uvlab view of them; the review is the owner's.
- W14's five pending decisions stay as built (feedback before step 4; C2 kind=1, T9 kind=1,
  T2 float and G6 entries). Where C4's results go through "feedback before step 4", the
  test counts them, so the owner can see whether decision 1 matters here.
- Tests stay quick: C4's meshes are small (54–450 faces).

## Scope

- Automatic charting (§4.4): farthest-point seeds, growth by priority (normal deviation
  from the proxy normal, compactness, new boundary length), a few Lloyd-style passes.
- The planar fast path: a chart that is exactly coplanar is laid out by projection onto its
  plane instead of the requested method.
- The modes `Seams`, `Auto`, `SeamsThenAuto`; the result goes through W14's pipeline
  (topology cuts, the chain, feedback).
- `test_uv_expect_auto`: C4's `kAutoChart` entries; small-mesh unit tests.
- uvlab: pseudo-methods `auto` and `unwrap` that run the pipeline, with the charts spread
  apart in the renders so the owner can count them.
- Not in W15: chart merging (xatlas's merge pass is not in §4.4), packing (W16), the
  `unwrap` API and its write path (W17). In `Auto` mode, writing the added seams over a
  layout that already has seams leaves those seams in place; clearing them is W17's.

## Files

- `uv/chart/chart_set.h`, `.cc`: `ChartOptions::ignore_layout_seams` (Seams mode: the
  layout's seam column isn't read; added seams and forced seams still apply). Default
  false: every existing caller is unchanged.
- `uv/chart/auto.h`, `.cc` (new): `AutoChartOptions`, `AutoChartReport`, `auto_chart`,
  `chart_is_coplanar`.
- `uv/param/defaults.h`: the charting defaults (below).
- `uv/param/chain.h`, `.cc`: `PlaneMethod` (step 1 for a coplanar chart) and
  `ChainOptions::planar` (one byte per chart; empty: none, W13/W14 unchanged).
- `uv/seam_pipeline.h`, `.cc`: `SeamOptions::initial_seams`, `ignore_layout_seams`,
  `planar_fast_path` (all off by default: W14 unchanged); `SeamResult::auto_edges`;
  `ChartingMode`, `AutoOptions`, `unwrap_auto`.
- `tests/support/uv_seam_report.h` (new): the `RunReport` of a `SeamResult`, moved out of
  `test_uv_expect_unwrap.cc` so the auto test and uvlab share it.
- `tests/test_uv_auto.cc` (unit tests), `tests/test_uv_expect_auto.cc` (C4), CMake.
- `tests/uvlab/`: `PipelineMethod` (`auto`, `unwrap`), `RunInput::precomputed`,
  `display_uv`, the report and family for grading.
- Every file stays under 40 KB (`chain.cc` 23 KB grows by about 3 KB; `lab.cc` 28 KB by
  about 2 KB, with the pipeline run in a new `uvlab/pipeline.cc`).

## API (sketch)

```cpp
// chart/auto.h
struct AutoChartOptions {
  double max_angle = defaults::kAutoMaxAngle;      // radians
  double w_compact = defaults::kAutoCompactWeight;
  double w_boundary = defaults::kAutoBoundaryWeight;
  double max_cost = defaults::kAutoMaxCost;
  int lloyd_passes = defaults::kAutoLloydPasses;
};
struct AutoChartReport {
  uint32_t base = 0;        // charts of the base set
  uint32_t charts = 0;      // automatic charts
  uint32_t seeds_first = 0; // charts before the Lloyd passes
  uint32_t passes = 0;      // Lloyd passes run (stops early when no seed moves)
  uint32_t edges = 0;       // auto seams
  double worst_join_dot = 1; // the smallest n.N_c any face had when it joined (>= cos max_angle)
  util::Vector<uint32_t> chart_of_face; // per face row; NONE outside the scope
};
/** Partitions each chart of @p base into automatic charts; marks every chart edge of
 * @p base between two of them in @p seams (one byte per edge row, resized). */
void auto_chart(const topo::ComplexBase &k, const LayoutView &view, const ChartSet &base,
                const AutoChartOptions &, util::Vector<uint8_t> &seams, AutoChartReport &);
/** Every UV vertex of chart @p c lies exactly on one plane (C's orient3d). */
template <C> bool chart_is_coplanar(const topo::Complex<C> &, const ChartSet &, uint32_t c);

// seam_pipeline.h
struct SeamOptions { ...;
  std::span<const uint8_t> initial_seams; // added seams before round 0 (auto charting's)
  bool ignore_layout_seams = false;       // Auto mode
  bool planar_fast_path = false;          // coplanar, unpinned charts take PlaneMethod at step 1
};
// SeamResult: Vector<uint32_t> auto_edges (added_seams() includes them);
//             Vector<uint32_t> piece_of_face (per face row: the piece that laid it out)
// SeamReport: uint32_t charted (round 0's charts after its cut passes: "after charting and cuts")
enum class ChartingMode : uint8_t { Seams, Auto, SeamsThenAuto };
struct AutoOptions { ChartingMode mode = ChartingMode::Auto; AutoChartOptions charting; SeamOptions seam; };
template <C> ChartBuildCode unwrap_auto(const Complex<C>&, std::string_view layout, const TessCache<C>&,
                                        const AutoOptions&, SeamResult&, AutoChartReport*,
                                        std::span<const uint32_t> faces = {});
```

## The modes

- `Seams`: `unwrap_seams` as W14 built it (no charting, no planar fast path).
- `Auto`: the layout's seams are ignored; the base set is the connected components of the
  scope (forced seams and non-manifold edges still split); every base chart is charted.
- `SeamsThenAuto`: the base set is the layout's seam charts; each is charted further, so
  every marked seam is kept.
- `Auto` and `SeamsThenAuto` then run `unwrap_seams` with `initial_seams` = the auto
  seams, `planar_fast_path` on, and `ignore_layout_seams` for `Auto`.

## The algorithm (`auto_chart`)

- **Base set:** built as round 0 is (Seams, `exclude_near_degenerate`, plus
  `ignore_layout_seams` in `Auto`). Charting runs per base chart; nothing crosses one.
- **Per face:** vector area n·A (sum of its judge triangles' cross products / 2, on
  `uv_pos`), scalar area A (sum of |cross| / 2), unit normal n (none if the vector area is
  zero), perimeter P_f (its coedges' 3-D lengths), and its dual edges: each chart edge of
  the base set (`is_chart_edge`), with its length and the face across it. Rank: the face's
  persistent ID (§4.4).
- **Chart state:** proxy normal N_c = normalize(sum of member vector areas), area A_c,
  boundary length P_c.
- **Cost of adding f to c**, with l = the length of f's edges shared with c:
  - normal: (1 − n·N_c) / (1 − cos max_angle) (1 at the angle limit; 0 for a face without
    a normal);
  - compactness: w_compact · (1 − 4π A′ / P′²), A′ = A_c + A_f, P′ = P_c + P_f − 2l
    (0 if P′ ≤ 0);
  - new boundary: w_boundary · (P_f − 2l) / P_f (negative when f fills a notch).
  - f may join c only if n·N_c ≥ cos max_angle (or f has no normal) and cost ≤ max_cost.
  - A chart whose summed vector area is zero has no proxy: the normal test and term are
    skipped until a face with a normal joins. A seed joins its chart without a cost check.
  - `l` and the perimeters count base chart edges only: a slit or forced seam inside a
    base chart is boundary.
  - `max_angle` must lie in (0, π/2]; outside it the default is used.
- **Growth:** one heap over (cost, face rank, chart id). Popping (cost, f, c): skip if f
  is assigned; recompute the cost against c's current state; if it rose, push it again
  with the new cost (if still admissible); else assign f to c, update c, push f's
  unassigned neighbours with their cost for c. A face rejected now can return when
  another neighbour joins c.
- **Farthest-point seeds:** per base chart, the first seed is the face farthest (dual
  Dijkstra, centroid distances) from the face of lowest rank. Grow until the heap is empty;
  then, while faces are unassigned, the next seed is the unassigned face farthest from
  every seed so far (an incremental multi-source distance), grown alone. Ties by rank.
- **Lloyd passes (`lloyd_passes`, 2):** each chart's new seed is its face farthest from the
  chart's boundary (dual Dijkstra from its faces that touch another chart or the base
  boundary; ties by rank; a chart with no boundary face keeps its seed). All charts regrow
  at once from the new seeds (proxies restart from the seeds' normals), then leftover faces
  get farthest-point seeds as above. Stop early if the seed set equals the previous
  pass's. The last pass's partition is kept. The boundary Dijkstra runs over the chart's
  own faces only.
- **What the rule guarantees:** every face was within `max_angle` of its chart's proxy
  when it joined (`worst_join_dot`, tested). The proxy moves as later faces join, so a
  face can end up farther from the final proxy; feedback catches a chart that is then
  over the bound.
- **Output:** chart ids by their seed's rank; an auto seam is a base chart edge whose two
  faces are in different charts.
- **Defaults (fixed here, not tuned):**
  - `kChartMaxAngle` = 75°: a face joins only within 75° of its chart's proxy. A spherical cap of 75° half-angle has a conformal area ratio of
    1 / cos⁴(37.5°) ≈ 2.5 (|log2| 1.3) at its rim, inside the area bound (2.5) once
    normalized; and 75° < 90°, so faces across a box's edges never join (C4's Exact
    entry on the cube and the massing model).
  - `kChartMaxCost` = 1. With the weights below the effective cone is narrower than the
    angle limit: a quad joining a square chart by one edge pays about 0.25 (boundary) +
    0.11 (compactness), leaving 0.64 for the normal term, about 58° (about 62° for
    triangles, 64° on a round chart); only faces filling a notch (l ≥ P_f / 2) reach 75°.
  - `kChartCompactWeight` = 0.5, `kChartBoundaryWeight` = 0.5: each at most half the
    cost budget, so neither can stop growth on its own on a planar region (a planar base
    chart is always one chart: its cost is < 1). After Lloyd's simultaneous regrowth a
    curved neighbour within the cone could take faces of a planar region; the box-like
    C4 meshes are safe because their edges are 90°.
  - `kChartLloydPasses` = 2 ("a few").
- **Predicted C4 outcomes (stated before running, so the one fix attempt isn't spent
  on them):** one proxy normal per chart can't hold a whole cylinder side (360° at
  about 58–75° a chart is at least 3 side charts, plus 2 caps), so C4 p1's `Charts ≤ 4`
  is expected to be recorded: meeting it needs cone proxies (D-charts) or a merge pass,
  a method change, not a tuning. The sphere and torus (≤ 8) are borderline (a 58° cap
  covers about 1/4.3 of a sphere). Any fix to them would be tuning, so they are recorded
  if they fail.
- **Determinism:** sequential; every tie by persistent-ID rank. Sums run in the order
  faces join, which the heap fixes. The builder fills rows in ID order, so on a freshly
  built complex rank and row agree; a test can't make them differ without an editing path
  that reuses rows, so rank-by-ID holds by construction and isn't separately tested.
- **Cost:** O(F log F) per growth; each added seed's incremental Dijkstra only visits
  faces it brings closer. C4's meshes chart in well under a millisecond.

## The planar fast path

- `chart_is_coplanar`: a = the chart's first UV vertex, b = the one farthest from a,
  c = the one maximizing |(b − a) × (c − a)| (double); if that is at most 2⁻³⁰ |b − a|²
  the chart is treated as not coplanar (conservative); else every UV vertex's source
  position passes C's exact `orient3d(a, b, c, v) == 0`.
- In the pipeline (`planar_fast_path`), each round computes it per chart of the round's
  set (pieces of a split can become coplanar) and passes `ChainOptions::planar`. A chart
  with any pinned UV vertex is left out (the projection ignores pins).
- `PlaneMethod` (Seams, param): `layout_plane` (W13's projection onto the plane of the
  area vector, isometric on a planar chart), acceptance with the bound on. At step 1 the
  chain runs it on the coplanar charts and the requested method on the rest, and merges
  the two into one `MethodOutput` sized for every chart (uv, chart outcomes, reports):
  `attempt_of`, `wants_feedback` and `opt.debug->step[0]` (which the pipeline reads to
  split a chart) all read the merged output. The `any` count covers both groups; if the
  requested method doesn't read the seam set, only its group is refused and the coplanar
  group still runs the plane method. A coplanar chart the plane method rejects goes on
  as any step-1 rejection does. If `requested` is the LSCM object, step 2 is skipped as
  a duplicate for every chart, including such a chart (noted; the default requests
  ABF++).

## How it feeds W14's pipeline

- `unwrap_seams` with `initial_seams`: the added-seam bytes are filled from it and the
  root set `s0` is built with them (and with `ignore_layout_seams`), so `s0`'s charts are
  the automatic charts and each is a root: its round limit, cuts, feedback and pieces are
  its own, per chart as in W14. The edges are listed in `auto_edges`.
- `ignore_layout_seams` reaches every chart-set build (rounds and the final set) and the
  `LayoutView` that cuts and splits read (its seam column dropped).
- `Charts` is defined as "charts after charting and cuts" (expect.h). For `kAutoChart` the
  RunReport's `charts` is `SeamReport::charted`, round 0's chart count after its cut
  passes; the final count (with feedback splits and step-4 faces) is printed beside it.
  `kUnwrap`'s test keeps W14's final count (unchanged; its `Charts` entries are on cases
  without feedback splits).
- The C4 angle p95 entry is a layout aggregate and acceptance already holds every chart
  accepted at steps 1–3 to the bound, so it mostly restates acceptance; the test also
  prints the worst chart's p95.

## Tests

- `test_uv_auto` (small meshes, well under a second):
  - a 3×3×3 voxel cube: 6 charts, each coplanar, each accepted at step 1 by `plane`,
    `Exact`;
  - a planar grid with a marked seam: `SeamsThenAuto` keeps it (no chart crosses it);
    `Auto` ignores it (one chart); `Seams` equals `unwrap_seams` bit for bit;
  - a cylinder: `worst_join_dot` ≥ cos `max_angle` (the growth rule at join time), every
    face is in exactly one chart, and each chart is edge-connected;
  - determinism: two runs give byte-identical partitions and UVs;
  - the pipeline's guarantees on every test: UVs finite, `inconsistent` = 0,
    `uncovered` = 0.
- `test_uv_expect_auto`: C4's six points in double, float and Lattice; `unwrap_auto`
  (Auto, ABF++ requested); the `kAutoChart` entries and the floor, evaluated on the final
  set with the shared `RunReport`. Failing entries after one fix attempt become known
  failures with their cause (W14's mechanism). It prints, per point: base charts, auto
  charts, final charts, coplanar charts, pieces per step, splits, and pieces that went
  through feedback before step 4 (decision 1).

## uvlab

- Pseudo-methods `auto` (Auto) and `unwrap` (Seams): uvlab's own objects, found by the
  option parser after `uv::find_method` and the Blender methods, and listed by `--list`;
  `method_family` maps them to `kAutoChart` and `kUnwrap`. `process()` runs the pipeline
  for them, then `run_one` with `in.cs` = the pipeline's final set, `in.ref` empty,
  `RunInput::precomputed` = a `MethodOutput` built for that set (its UVs; each final
  chart's status from the piece that laid out its faces, `SeamResult::piece_of_face`),
  and `RunInput::report` = the shared `RunReport` (used instead of `report_from_output`).
  Everything after `run_method` in `run_one` reads that output unchanged.
- For the renders only (`RunInput::display_uv`), the charts are spread in rows by their
  bounding boxes, so each chart is visible in its colour and the count can be read off;
  metrics and grading use the unspread UVs.
- The owner's review: `ut_uvlab --cases=C4 --methods=auto,abf --coords=double` and open
  `index.html`.

## What gets recorded (built log, W15)

- Each C4 `kAutoChart` entry per point: pass or recorded, with its cause.
- Chart counts per mesh: base, automatic, final (after cuts and feedback), and coplanar.
- Pieces that went through feedback before step 4 (W14's decision 1).
- Existing results: every new option defaults off, so W13/W14 and the single stages are
  unchanged by construction; the short tests are rerun; the long UV tests aren't (the
  log says why).

## Review

Fresh-context review, 2026-12-07 (agent given this file, phase-3 W13–W15, §4.4, §4.6,
W14's plan and built log, and the code). It confirmed: growth terminates and gives
edge-connected charts; `ignore_layout_seams` reaches every seam reader once the
pipeline's `LayoutView` drops its seam column (chart builds need the new flag); the exact
coplanarity test is sound in double, float and Lattice; `kMaxAttempts` is safe if the
plane method replaces the step-1 attempt; `added_seams()` and `ChainDebug` have no other
readers that break. Findings and what changed:

- **Must-fix:**
  - The reversed-order tie test can't fail: the builder fills rows in ID order whatever
    the emission order. Dropped; the plan says rank-by-ID holds by construction. A
    determinism test (two runs byte-identical) stays.
  - Roots must be the automatic charts: `s0` is now built with `initial_seams` (and
    `ignore_layout_seams`), so each automatic chart has its own round limit and report.
  - The two-run step 1 must give one merged, full-size `MethodOutput` for `attempt_of`,
    `wants_feedback` and `ChainDebug::step[0]`; the refused-method branch and the `any`
    count are spelled out.
- **Should-fix:**
  - The growth rule bounds a face's normal against the proxy when it joins, not the final
    proxy: the test checks `worst_join_dot`, and the text says so.
  - The defaults' rationale was numerically wrong (the effective cone is about 58–64°, not
    75°): corrected; the constants are unchanged.
  - C4's structural outcome is predicted up front: the cylinder's `Charts ≤ 4` is expected
    to be recorded (one planar proxy per chart; cone proxies or merging would be a method
    change); the sphere and torus are borderline.
  - `Charts` means "after charting and cuts": `kAutoChart` now reads round 0's chart
    count after its cut passes (`SeamReport::charted`); the final count is printed beside
    it. `kUnwrap` keeps W14's final count.
  - The planar fast path ignores pins: pinned charts are left out of it.
  - A chart without a proxy normal is defined; a seed joins without a cost check.
  - uvlab's precomputed path is spelled out (final set, empty `ref`, per-chart status via
    `piece_of_face`, the given report, parsing, `--list`, `method_family`).
  - With `requested` = LSCM, a coplanar chart the plane method rejects never gets LSCM
    (duplicate skip): noted, not changed (the default requests ABF++).
- **Nit:** Lloyd's early stop is "the same seed set"; the boundary Dijkstra is restricted
  to the chart; `max_angle` is validated; `l` and perimeters count base chart edges only;
  the angle-p95 entry mostly restates acceptance (the worst chart's p95 is printed); a
  planar region is one chart only before Lloyd's regrowth (safe for 90° edges). All
  taken.
