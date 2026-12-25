# Procedural plan 6, barriers and power lines: outcome

- **Status:** all 5 stages are built, and merged on 2026-12-25 ([UberTopo#18](https://github.com/joeedh/UberTopo/pull/18)).
- The plan is [2026-12-24-barriers-and-power-lines.md](2026-12-24-barriers-and-power-lines.md). [ops.md](2026-12-24-barriers-and-power-lines/ops.md) describes the ops as they are built.
- [procedural-barriers.md](../design/procedural-barriers.md) says how to make fences, walls and power lines with them.

## What is built

A graph turns a path and a few numbers into a fence with posts, a noise wall, or a power line with hanging wires. The result is one table of placed parts for each kind. Where one solid body is needed, `body.realize` joins the parts. All of it runs from its text without coredcc.

| Stage | What | File |
|---|---|---|
| 1 | The type `curve`, `curve.polyline`, `curve.stations` | [stage-1-paths.md](2026-12-24-barriers-and-power-lines-outcome/stage-1-paths.md) |
| 2 | The type `section`, `section.make`, `sweep`, `revolve`, `shape.mirror`, `body.set_columns` | [stage-2-shapes.md](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md) |
| 3 | Wires in the type `body`, `wire.span`, the shortcut in `build_regions` | [stage-3-wires.md](2026-12-24-barriers-and-power-lines-outcome/stage-3-wires.md) |
| 4 | The type `assembly`, `assembly.add`, `body.realize` | [stage-4-joining.md](2026-12-24-barriers-and-power-lines-outcome/stage-4-joining.md) |
| 5 | The proof graphs, the measurements, three more texts that later versions must read | [stage-5-proof.md](2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md) |

Each file says what was built, how it differs from the plan, what was tested and measured, and what later stages have to know.

## What differs from the plan

Only the larger points. The files of the stages have all of them.

- **A path can't be an input of a run,** because only literals can. Its list of points can change without a change of the graph ([stage 1](2026-12-24-barriers-and-power-lines-outcome/stage-1-paths.md#what-differs-from-the-plan)).
- **A path that passes over itself needs two sweeps,** also at different heights ([stage 2](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md#sweep)).
- **`shape.mirror` writes a column `half`,** so that a graph can tell the halves apart ([stage 2](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md#shapemirror)).
- **A different wire takes 0.17 ms and about 33 KB.** On flat ground nearly all wires share one body, but on uneven ground they take most of the time ([stage 3](2026-12-24-barriers-and-power-lines-outcome/stage-3-wires.md#what-was-tested)).
- **`body.realize` checks groups of parts, not the whole result.** The check of the whole took most of the time for many copies ([stage 4](2026-12-24-barriers-and-power-lines-outcome/stage-4-joining.md#validity)).
- **Fences and walls leave their groups as instances,** not as bodies ([stage 5](2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md#what-differs-from-the-plan)).

## The proofs

| # | Proof | Result |
|---|---|---|
| P1 | Document, text and a run without coredcc give the same bytes | Held for all three graphs |
| P2 | Another corner at the end leaves all earlier ids | Held |
| P3 | Moving a corner of the fence changes only the two runs beside it | Held for two places of the corner |
| P4 | Each wire ends on its two connectors, within one step | Held: at most 0.059 mm off, and a step is 0.122 mm |
| P5 | On flat ground equal spans share one wire | Held. At corners the outer and inner wires aren't equal |
| P6 | The joined pole is one valid body, with the class and material of each face | Held, 319 faces in 7 solids |
| P7 | The fence keeps its porosity | Held, also through `body.realize` |
| P8 | A group at two depths draws the same random choices | Held for 3 seeds |
| P9 | Fence, posts and wall in one body are valid | Held for 5 variants |

**All 13 claims** of the plan were [looked at again](2026-12-24-barriers-and-power-lines.md#8-claims-this-plan-depends-on). Two had broken in the pressure test, before anything was built. No other one broke.

## Times

| | Result | Limit |
|---|---|---|
| First run, 1,000 poles on flat ground | 156 ms | 300 ms |
| Joining one pole | 76 ms | 150 ms |
| First run, 1,000 poles on uneven ground | 509 ms | – |
| First run, 100 poles, flat and uneven | 19 and 33 ms | – |
| Unchanged run, 1,000 poles, flat and uneven | 0.3 and 0.9 ms | – |
| One of 1,000 poles moved, flat and uneven | 160 and 484 ms | – |
| 1,000 joined poles with their wires, flat, first run | 156 ms | – |

[Stage 5](2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md#times) says how this was measured, and has the memory.

## What isn't tested

- **The proof graphs with other compilers and the sanitizers.** That is left to CI. The hashes in the tests would show a difference.
- **How a line looks in forgedcc.** The pictures were made from points that a test writes.
- **A union that fails inside `body.realize`.** No test found one.
- **Wires that touch the ground or each other.** No op looks for that.

## For later plans

**All plans that change an op or add one**
- **The ops of this plan are in the [kept texts](../design/procedural-ir-text.md#old-texts) now,** so they can't change. [What we might regret](2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md#what-we-might-regret) lists what new ops could do better.
- **One changed row makes an op run on its whole table.** For wires on uneven ground that takes the longest. Copying a finished wire and changing only its numbers would halve that, by estimate ([stage 3](2026-12-24-barriers-and-power-lines-outcome/stage-3-wires.md#for-the-later-stages)).
- **Most of a first run on flat ground isn't spent in the ops:** about 120 of 156 ms.

**Plan 7, terrain and roads**
- It replaces the [last guessed ops](2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md#the-guessed-g2-is-gone). `curve.stations`, `body.finish` and `section.make` can't get the inputs that these guesses have. A road needs ops with other names.
- An arc in a path needs a number in `RunKind`, its columns, its length and direction, and points along it for `sweep` ([stage 1](2026-12-24-barriers-and-power-lines-outcome/stage-1-paths.md#for-the-later-stages), [stage 2](2026-12-24-barriers-and-power-lines-outcome/stage-2-shapes.md#for-the-later-stages)).
- `ground.height` has to give heights for the stations that it gets. The group `hills` of the proof graphs stands for it.

**Plan 8, vegetation**
- `revolve` makes trunks. Instances still have no size of their own (PD-019).

**Plan 9, small site**
- It has `array.linear` and `array.radial`, and `merge` for tables.
- `assembly` can be used to copy several tables as one part (PD-018, PD-029).

**No plan has these yet**
- One vector out of a table, for the connectors of a joined body.
- Sweeps that twist as little as possible, for pipes and handrails, and steep paths.
- Lattice towers, wind, wires that are switched off.
- [Showing the result](procedural-tasklist.md#showing-generated-output) in a document.
