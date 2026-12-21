# UV charts that lie flat aren't merged into a stretched one

Status: **implemented** (2026-12-21), from v2, revised after a fresh-context review and approved by the owner, with the
change to W15b's decision 3. See "As built".

- **Asked for by:** forgedcc, whose house (a pitched-roof prism of 7 faces) had a visibly bent grid on one flat wall, with
  the default options.
- **Cause:** the merge pass (`uv/chart/merge.cc`, W15b). Charting makes 5 charts without stretch. The merge pass joins
  them, because it accepts any union whose distortion is within about 1.4:1 (`kChartMergeAngleP95`,
  `kChartMergeAreaP95`).
- **Why boxes escape:** two coplanar charts merge only into a coplanar one. In the house, a wall and a roof slope already
  share a chart, which isn't coplanar, so that rule doesn't protect it.

## The rule

**If two charts each lie flat without stretch, they merge only if their union does too.** All else stays: the order, the
other checks, the 1.4:1 bound, and the rule for coplanar charts.

- **"Without stretch":** the chart is coplanar; or its solve is Ok, its acceptance is Ok, and the largest `Angle` and
  `Area` value (normalized log2) over its triangles is at most `kChartFlat` = 0.02, about 1.4%.
  - The maximum, not the p95, which can miss a small face.
  - Near-degenerate triangles are left out: they have almost no weight in the solve.
  - A chart with no measured triangle isn't flat.
- **A coplanar union always passes.** A thin sliver in a plane can read 0.024 from float2 storage alone.
- **When it is asked:** only after a union has passed every existing check, and only if the union is stretched.

## Where a chart's answer comes from

- **A merged chart:** from its union's measurement, which has just been made.
- **The starting charts:** on the first question, all that aren't coplanar or excluded are solved in one go, on the chart
  set the pass already builds at its start (one flip pass, one `run_chain_step`). The answers are kept.
- **Budget:** that solve is charged R plus its faces, checked beforehand. If the budget can't pay, the pass stops with
  `out_of_work`, and the stretched union isn't accepted.
- **Report:** a new `MergeReport::rejected_stretch`.
- **Off switch:** `MergeOptions::keep_flat` (default true), for tests and comparison. C++ callers can reach it through
  `UnwrapOptions::charting`; the unwrap command doesn't offer it.

## It narrows an earlier decision

- W15b's decision 3 (owner, 2026-12-07): "A planar chart may merge into a curved one; two planar charts never merge across
  a fold."
- Under the rule, a planar chart no longer joins a curved one that lies flat, such as a cylinder's side, if the union is
  stretched. It may still join one that is stretched itself, such as a piece of a torus.
- Exempting planar charts isn't possible: the house's bent walls are such merges.

## Measured with a prototype

The worst stretch is over all triangles, after normalizing each chart. "Either" is a stricter version: no merge that
stretches if either chart was flat.

| Shape | Now | The rule | "Either" |
|---|---|---|---|
| house | 3 charts, 1.30:1 | 4, 1.00:1 | 4, 1.00:1 |
| long house | 4, 1.38:1 | 4, 1.00:1 | 4, 1.00:1 |
| house, rotated, in triangles | 2, 1.36:1 | 4, 1.00:1 | 4, 1.00:1 |
| long house, rotated, in triangles | 3, 1.40:1 | 4, 1.00:1 | 4, 1.00:1 |
| lean-to | 6, 1.00:1 | same | same |
| gambrel barn, hip roof | 4, 1.00:1 | same | same |
| steep pyramid roof on a box | 3, 1.35:1 | 3, 1.00:1 | 3, 1.00:1 |
| pyramid roof on a box | 4, 1.15:1 | 4, 1.15:1 | 6, 1.15:1 |
| low pyramid roof, 12 × 6 | 4, 1.11:1 | 4, 1.11:1 | 6, 1.09:1 |
| prism of 6 sides | 4, 1.39:1 | 4, 1.00:1 | 4, 1.00:1 |
| prism of 8 sides | 3, 1.34:1 | 4, 1.00:1 | 4, 1.00:1 |
| prism of 12 sides | 4, 1.00:1 | same | same |
| prism of 24 sides | 2, 1.30:1 | 4, 1.00:1 | 4, 1.00:1 |
| cones of 4, 6 and 12 sides | 5, 3, 3, all 1.00:1 | same | same |
| sphere, 48 triangles | 2, 1.31:1 | 3, 1.34:1 | 5, 1.20:1 |
| sphere, 528 triangles | 4, 1.41:1 | same | same |
| rough terrain, 1,152 triangles | 1, 1.52:1 | same | same |

- **What stays bent:** a pyramid roof can't be laid flat together with its walls. Charting itself puts two walls and two
  roof slopes in one chart, stretched up to 1.15:1, before any merge. "Either" doesn't change that. It only keeps the floor
  and one more wall out (from 1.06:1 to none), for 2 more charts, so it isn't taken.
- **C4's table:** all 60 entries pass. The capped cylinder in double and Lattice goes from 2 charts to 4, which is its
  limit; nothing else changes. "Either" adds 2 charts to each torus.
- **The threshold hardly matters:** 0.001 to 0.1 give the same chart counts on the 15 shapes it was tried on.
- **Time:** the prototype, which solves both parts for each question, took 1.3 s where the pass takes 0.8 s, on a sphere
  of about 10,000 triangles. Solving the starting charts once should add about one whole-mesh solve. Not measured yet.

## What changes for users

- Default unwraps of pitched-roof houses and prisms get more seams and no stretch. Pyramid roofs stay slightly stretched.
- A complex unwrapped again after this may get another layout. Stored layouts don't change by themselves.

## Tests

- **`test_uv_auto`:**
  - the house and the 8- and 24-sided prisms have no stretch; with `keep_flat` off the house is stretched again;
  - the house rotated by an arbitrary angle, in triangles, in all three coordinate types;
  - a small bent face under 5% of its chart's area (kills "p95 for the maximum");
  - flat joined to curved, then another flat neighbour (kills "the answer isn't renewed after a merge");
  - a coplanar union with a sliver still merges; a near-degenerate triangle doesn't make a flat chart count as stretched;
  - a budget too small for the starting charts' solve stops the pass and accepts nothing stretched;
  - 1 and N threads give the same bytes, as do two runs.
- **`test_uv_expect_auto`** prints the new counter; its table must still pass.
- **Full tier:** `test_uv_api_long` and `test_uv_expect_unwrap_long`.
- **`bench_uv --charting`:** at most one more whole-mesh solve on Z1's sphere at M.
- **Mutants** go in `tools/uv/mutate.mjs`: the rule off, p95 for the maximum, the answer not renewed, a failed solve read
  as flat. M17 and M18 match lines of `merge.cc` exactly and must still apply.
- **Recorded hashes:** the C4 `auto` lines in `tests/data/uv/determinism/` are recorded again if they change.

## As built

- **As planned, except:** the first question solves only the starting charts that haven't merged yet. A merged one has
  its answer from its union.
- **`test_uv_auto` has:** the house (also turned, in triangles, in all three coordinate types), the prisms, a bend in a
  small area (two strips along a crease with one vertex moved), a staircase of three strips (a merged chart answers from
  its own solve), a sliver in each of the house's walls, and every budget in steps of 100.
- **Time:** merging takes about 25% longer where the question comes up: 1.03 s in place of 0.82 on a sphere of 10,000
  triangles, 11.1 s in place of 8.8 on one of 100,000 (one run each).
- **Recorded hashes:** C4's capped cylinder changed in double and Lattice, as measured before. No other C4 hash did.
- **Threads** are covered by `test_uv_determinism`'s automatic cases, not by `test_uv_auto`.
- **Mutants M31–M35** in `tools/uv/mutate.mjs`, and M17 and M18, are all killed by `test_uv_auto`.
- **Three safeguards have no test that notices when they are gone:** a starting chart whose solve was rejected isn't flat;
  near-degenerate triangles are left out; a coplanar union always counts as flat. The slivers tried came out without
  measurable distortion.

## Docs

`uv/chart/merge.h`, `uv/param/defaults.h`, `docs/design/uv.md` (it states today's rule), and `docs/debugging-uv.md` (the
symptom, "a grid bends on a flat wall").

## Review of v1 (fresh context, 2026-12-21)

Taken:

- v1 used the corner angles' sum to skip solves. With a sound tolerance it skips nothing on a sphere. Replaced by the one
  solve of the starting charts.
- A coplanar union could be rejected for a sliver. It now always passes.
- The conflict with decision 3 wasn't stated. It is now, for the owner.
- Solves were charged only their faces, and could overrun the budget.
- "Buildings get no stretch" was too strong. Pyramid roofs were measured, and the claim corrected.
- Near-degenerate triangles and failed solves could give a wrong answer.
- Two mutants had no test that kills them, and two of the full-tier tests named couldn't notice the change.
- The table left out shapes, and the Lattice cylinder's change.
