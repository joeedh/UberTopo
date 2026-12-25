# Procedural plan 6, barriers and power lines: outcome

- **Status:** stages 1 to 4 of 5 are built, on the branch `procedural/barriers-and-power-lines`.
- The plan is [2026-12-24-barriers-and-power-lines.md](2026-12-24-barriers-and-power-lines.md). [ops.md](2026-12-24-barriers-and-power-lines/ops.md) describes the ops, and is corrected where a built op differs.

| Stage | What | File |
|---|---|---|
| 1 | The type `curve`, `curve.polyline`, `curve.stations` | [stage-1-paths.md](2026-12-24-barriers-and-power-lines-outcome/stage-1-paths.md) |
| 2 | The type `section`, `section.make`, `sweep`, `revolve`, `shape.mirror`, `body.set_columns` | [stage-2-shapes.md](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md) |
| 3 | Wires in the type `body`, `wire.span`, the shortcut in `build_regions` | [stage-3-wires.md](2026-12-24-barriers-and-power-lines-outcome/stage-3-wires.md) |
| 4 | The type `assembly`, `assembly.add`, `body.realize` | [stage-4-joining.md](2026-12-24-barriers-and-power-lines-outcome/stage-4-joining.md) |

Each file says what was built, how it differs from the plan, what was tested and measured, and what later stages have to know.

## What differs from the plan

Only the larger points. The files of the stages have all of them.

- **A path can't be an input of a run,** because only literals can. Its list of points can change without a change of the graph ([stage 1](2026-12-24-barriers-and-power-lines-outcome/stage-1-paths.md#what-differs-from-the-plan)).
- **A path that passes over itself needs two sweeps,** also at different heights ([stage 2](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md#sweep)).
- **`shape.mirror` writes a column `half`,** so that a graph can tell the halves apart ([stage 2](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md#shapemirror)).
- **A different wire takes 0.17 ms and about 33 KB.** On flat ground nearly all wires share one body, but on uneven ground 1,000 poles with three wires each take about 170 ms ([stage 3](2026-12-24-barriers-and-power-lines-outcome/stage-3-wires.md#what-was-tested)).
- **`body.realize` checks groups of parts, not the whole result.** The check of the whole took most of the time for many copies ([stage 4](2026-12-24-barriers-and-power-lines-outcome/stage-4-joining.md#validity)).
