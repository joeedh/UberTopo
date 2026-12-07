# W13: the fallback chain and the report

- **Date:** 2026-12-07
- **Part of:** [UV phase 3](2026-12-03-uv-phase3.md), W13, as narrowed by the owner on
  2026-12-06 (§4's "Scope limits" and W13's "Narrowed" block). Implements
  [the UV plan](2026-12-02-uv-generation.md) §4.6 ("Fallback") and §4.8 (the per-chart
  report), at the narrowed scope.
- **Status:** v2, revised after its fresh-context review ("Review" below); **built**
  2026-12-07 (built log, W13).

## Owner direction (2026-12-06, verbatim)

- "we might be aiming for too high of a robustness level"
- "w13 could be particularly tricky in terms of getting stuck in llm optimziation loops."
- "for w13 do its tests on small meshes so tests are quick. The fallback system should be
  per chart and shoudn't move valid charters to other methods just because one chart
  failed"

## Scope

- The chain, per chart:
  1. the requested method (default ABF++, plan §15 item 11);
  2. LSCM;
  3. Tutte+SD;
  4. one face per chart: a planar face by its isometric frame, a non-planar face by
     Tutte+SD;
  5. "one triangle per chart", built as each face alone in T(f)'s own projection (see
     "Step 5" below).
- A chart accepted at some step keeps that layout. Later steps run only on the charts
  still pending; the chain copies only pending charts' results, so a method that writes
  other charts can't change an accepted one.
- `parameterize(...)`, the stage entry point (§4.8).
- The report: per chart its class, status, attempts (step, method, status, acceptance
  code, refusal codes, reason) and the step it ended on. Strategy trails, iterations and
  energies stay in an optional debug output (each step's `MethodOutput`).
- Not in W13: feedback and cuts (W14), packing (W16), `unwrap` and its options (W17), the
  table's `Fallback` and `Unwrap` entries (all are `kUnwrap`, W14).

## Files

- `uv/param/chain.h`, `.cc`: `ChainOptions`, `ChainDebug`, `ParamResult`, `run_chain`,
  `parameterize`, and the step-4 method `FaceMethod` and step-5 layout.
- `uv/report.h`, `.cc`: `ChainStep`, `ChainAttempt`, `ChainChartReport`, `ParamReport`,
  names, and `format_report` (one line per chart, for tests and debugging).
- `uv/chart/chart_set.h`, `.cc`: a third `ChartMode`, `Faces`: no edge joins two faces,
  so each face in scope is its own chart. Three lines in `classify_edges`.
- `uv/param/method.h`: `MethodInput::solve`, an optional per-chart mask (empty: every
  chart). `run_single_stage` (`accept.cc`) refuses a masked-out chart as "not in scope"
  without solving it. Empty by default, so every existing caller is unchanged.
- `tests/test_uv_fallback.cc` (+ `CMakeLists.txt`), and `test_uv_fallback_sweep` (the
  same binary with `--sweep`, label `long`) that records the step each case point ends
  on.

## API (sketch)

```cpp
enum class ChainStep : uint8_t { None, Requested, Lscm, TutteSd, Faces, Projection };

struct ChainAttempt {
  ChainStep step; const char *method; MethodStatus status; AcceptCode accept;
  uint32_t codes;            // ParamCode bits the stage set
  const char *reason;        // null when accepted
  uint32_t pieces, pieces_ok; // steps 4-5: the chart's faces, and how many were accepted
};
struct ChainChartReport {
  ChartClass cls; MethodStatus status; ChainStep step; // the step it ended on
  uint8_t attempts; std::array<ChainAttempt, 5> attempt;
  uint8_t wants_feedback;    // a step 1-3 rejection was OverBound or Overlaps only (§4.6)
  uint32_t pinned_faces_projected; // faces with pins laid out by a projection (pins ignored)
};
struct ParamReport {
  Vector<ChainChartReport> chart;
  std::array<uint32_t, 6> ended_at; // charts per final step (0: none)
  uint32_t failed;                  // charts not accepted even at step 5 (still finite)
};

struct ChainOptions {
  const Method *requested = nullptr; // null: ABF++
  const Method *lscm = nullptr, *tutte_sd = nullptr, *faces = nullptr; // null: built-in; tests stub them
  AcceptOptions stub_accept; // only for methods that return no ChartReport (test stubs); the real
                             // stages run their own acceptance, bound on
  ChainDebug *debug = nullptr;
};
struct ParamResult {
  ChartSet charts, faces;   // the seam charts; the one-face charts of those that reached step 4
  MethodFlips flips;
  Vector<float2> uv, face_uv; // per UV vertex of each set
  Vector<float2> corner_uv;   // the final layout, per corner of `charts`
  ParamReport report;
};
template <C> void run_chain(const Complex<C>&, std::string_view layout, const TessCache<C>&, ChartSet &&cs,
                            const ChainOptions&, ParamResult&);
template <C> ChartBuildCode parameterize(const Complex<C>&, std::string_view layout, const TessCache<C>&,
                                         const ChainOptions&, ParamResult&, std::span<const uint32_t> faces = {});
```

## How the chain runs

- Build the seam chart set as a phase-3 stage does (`build_method_chart_set`: Seams,
  AllNearDegenerate excluded, the flip pass).
- Pending = every chart. Charts that aren't disks or disks with holes skip steps 1–3
  (§4.6: they "take step 4 directly"; the single stages would refuse them NotDisk).
- Steps 1–3: run the step's method (`run_method`) with `MethodInput::solve` = pending.
  For each pending chart: accepted iff its outcome is Ok. A method that returns no
  `ChartReport` (a test stub) is judged by `accept_charts` with
  `ChainOptions::stub_accept`, as if solved and converged. Record the attempt; accepted
  charts leave pending.
  - A method at steps 1–3 must read the seam chart set (`traits()`: `charts == Seams`
    and `param`); otherwise its step is skipped and every pending chart gets a Refused
    attempt saying so. The step-4 method must have `charts == Faces` and `param`.
  - Overlap truncation is per run, not per chart (`accept.cc`: one `overlap_truncated`
    for the whole set), so one chart's truncated overlap test would reject every other
    chart of the step as Overlaps. The chain re-checks each chart rejected Overlaps with
    `find_chart_overlaps` on that chart alone; if that finds no overlap and isn't
    truncated, it re-runs the step's method with that chart alone in the mask and takes
    that verdict. `accept.cc` is unchanged, so existing results are too.
  - Expected effect, recorded and not tuned: the real stages apply the distortion bound
    themselves, so until W14's feedback a chart rejected OverBound at step 1 will mostly
    be OverBound at steps 2–3 too, and end at step 4 as single faces. The sweep labels
    these.
  - A step whose method is the same object as an earlier step's is skipped (requested =
    LSCM skips step 2).
  - Feedback order (§4.6): a chart rejected only for OverBound or Overlaps should go to
    feedback, not to steps 2–3. Feedback is W14's, so W13 marks `wants_feedback` (from
    step 1's verdict only) and
    continues to steps 2–3. W14 changes this one branch. (Going straight to step 4 would
    cut every such chart into faces until W14 lands.)
- Step 4: build the Faces chart set over the pending charts' faces (`build_chart_set`,
  mode Faces, same exclusion, no flip pass, the caller's `TessCache`) and run the step-4
  method on it. Each face is laid out front up (sign +1, as `build_chart_set` orients a
  one-face chart), even where its seam chart had reversed it; the final `corner_uv`
  mixes both conventions, which is fine because each chart's orientation is its own.
  Per face:
  - planar (`face_proj_axis < 0`): project the face's UV vertices onto the plane of its
    area vector (the sum of its judge triangles' cross products), oriented so the judge
    triangles wind positively, then `place_unpinned`. Isometric for a planar face;
  - non-planar: `tutte_sd_chart`.
  - Acceptance with the bound off (validity only: finite, no flips, non-zero area, no
    self-overlap). A seam chart's step-4 attempt is accepted iff all its faces are.
- Step 5, on the faces rejected at step 4: the face's UV vertices projected along T(f)'s
  own axis, read from the complex as `FaceTess` chooses it (`face_proj_axis`, else
  `planar_tess_axis` on the face's points), mirrored if needed to wind positively, then
  `place_unpinned`. Acceptance as step 4. T(f)'s guarantee holds in C's exact
  coordinates; `uv_pos` is already rounded (Lattice to double, centred) and the result
  is stored as float2, so a very thin triangle can still be rejected. Such a face keeps
  its finite UVs and its chart ends Failed with the reason.
  - For a planar face, step 4's projection is an affine image of step 5's, so step 5
    rarely rescues a planar face step 4 rejected. It matters for non-planar faces whose
    Tutte+SD layout was rejected.
  - Last resort: a UV that isn't finite after placement (an area ratio that overflows)
    sets the face's UVs to (0, 0), finite and Failed. The helper is tested directly.
- A seam chart's final step is the highest step any of its faces needed (5 if any face
  went to step 5); its step-4 and step-5 attempts record pieces and pieces accepted.
- The final layout: `corner_uv[i]` from the seam layout for charts accepted at 1–3, else
  from the face layout (each face's corners are in the same TessCache order in both
  sets, so slot-to-slot).

## Step 5: why not literally one triangle per chart

- UVs are stored per corner (coedge), one per face corner. A face of several triangles
  can't be split into triangle charts in that storage: its triangles share corners.
- T(f) is a valid triangulation in its own axis projection (face_tess.h's contract: no
  degenerate triangle, all wind with the front). Projecting the face along that axis
  therefore keeps every triangle valid in exact arithmetic: the property "one triangle
  per chart" was meant to give. On a triangle face it is also what step 4 does with a
  different plane.
- This is a deviation from §4.6's wording, recorded in the built log and listed for the
  owner.

## Pins at steps 4 and 5

- The projection ignores pins (a one-face chart's pins are seldom meaningful after the
  chart they belonged to failed). Tutte+SD at step 4 keeps them as it does. The report
  counts, per chart, the faces with pins that were laid out by a projection
  (`pinned_faces_projected`, replacing `pins_dropped`). Listed for the owner.

## Tests (`test_uv_fallback`, small meshes only, seconds)

- Meshes: a few faces each, built with the test mesh helpers (two separate quad strips =
  two seam charts; a non-planar quad pair; a closed cube = a `Closed` chart; one face with
  a hole).
- Stubs (`Method` subclasses in the test):
  - `FailAll`: every chart Failed;
  - `FailCharts(mask)`: fails the given charts, solves the others by delegating to LSCM;
  - `NanOk`: writes NaN with status Ok (run_method turns it into Failed);
  - `FlipOk`: a valid layout mirrored, status Ok, no report (the chain's acceptance
    rejects it Flipped);
  - `WriteAll`: writes garbage to every chart, Failed for pending ones (shows the chain
    doesn't read non-pending charts);
  - a Faces-mode `FailAll` for step 4.
- Each step forced once:
  - step 1: real LSCM requested, all accepted at 1;
  - step 2: requested `FailAll`, real LSCM;
  - step 3: requested and LSCM `FailAll` (and `NanOk`, `FlipOk` variants), real Tutte+SD;
  - step 4: steps 1–3 `FailAll`, real step 4 (planar and non-planar faces, and the cube
    going directly);
  - step 5: steps 1–4 `FailAll`.
- Per chart: two charts, chart A accepted at step 1, chart B forced down to 3 and to 5.
  Chart A's UVs are bit-identical to a run where B also succeeds and to a run whose scope
  is A's faces alone, and A has one attempt. `WriteAll` at step 2 leaves A unchanged.
  (A `NanOk` chart is Failed before acceptance, so its attempt reads NotSolved.)
- Report: attempts, reasons and codes per chart; `ended_at` counts; `format_report`
  prints.
- Every run: no non-finite `corner_uv`.
- The last-resort helper turns non-finite UVs into (0, 0).
- Not in W13: the table's `Fallback` entries and the refusal codes that need the report
  are all `kUnwrap` entries, so they move to W14 with the pipeline.

## What is recorded

- `test_uv_fallback --sweep` (ctest `test_uv_fallback_sweep`, label `long`), on every
  default-sweep case point under 10⁴ polygons, in the three coordinate types:
  - step 5 alone (steps 1–4 `FailAll`): every corner UV finite; the faces step 5's
    acceptance rejects are counted and printed;
  - the default chain (ABF++ requested): the charts' final steps per point.
  The totals per step and the points that end at 4 or 5 go to the built log. Not
  optimized; the sweep is run once for the record.
- Existing UV results: unchanged by construction (the mask is empty for every existing
  caller; `Faces` is a new mode no existing caller uses; `accept.cc`'s acceptance is
  untouched). The existing long UV tests aren't rerun; the short UV tests are.

## Review

Fresh-context review, 2026-12-07 (read-only agent given this file, the phase-3 W13
section, §4.6, §4.8 and the code). Findings and what changed:

- **Must-fix:**
  - Overlap truncation is per run, so one chart's truncated test rejects every chart of
    the step: the chain re-checks Overlaps rejections per chart and re-runs a leaked one
    alone (How the chain runs). Test added.
  - Steps 1–3 must read the seam chart set; baselines read Islands: methods whose traits
    don't match are refused; "a baseline" dropped.
  - `run_chain` had no `TessCache` for step 4's chart set: it takes one.
- **Should-fix:**
  - Step 5 searched for an axis: it reads T(f)'s own axis; the rounding caveat widened;
    step 5's limited value on planar faces stated.
  - Non-finite guarantee not closed (area ratio overflow): (0, 0) last resort, tested.
  - `ChainOptions::accept` only affects stubs: renamed `stub_accept`; the OverBound
    effect until W14 stated.
  - Faces flip orientation in the Faces set: the convention stated (front up); corner
    mapping is through `slot_of_face` and `face_corner_off` in each set.
  - Charts split between steps 4 and 5: final step is the highest; `pins_dropped`
    replaced by a per-face count of projected pinned faces.
  - Step 5 on every case conflicted with "small meshes, quick": moved to the `long`
    sweep test.
- **Nit:**
  - `== Islands ? … : "seams"` in uvlab: only the chain uses Faces, so uvlab never sees
    it; the Faces check goes first in `classify_edges`.
  - Isolation test also against a run on A's faces alone: added.
  - `wants_feedback` from step 1 only; `NanOk` attempts read NotSolved: adopted.
  - The report's refusal-code tests: moved to W14 with the `kUnwrap` entries, stated.
