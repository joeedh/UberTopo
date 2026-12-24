# Procedural systems: master tasklist

> **Scope:** the procedural system is general. It isn't exclusive to the outdoor environment generators that are
> built first; they are only its first users. Nodes, the evaluator and the placement record shouldn't assume
> outdoor environments.

Tracks the work on UberTopo's procedural systems: the generators and what they need. Each item gets its own
plan, pressure-tested before implementation (`CLAUDE.md`). Update the status here when a plan or its work moves.

Background: [procedural-core.md](../design/procedural-core.md), DEC-025 and DEC-027 in
[decisions.md](../decisions.md). New decisions are recorded in
[procedural-decisions.md](../procedural-decisions.md).

Statuses: **proposed** (the owner hasn't approved it), **to plan**, **draft** (written, not pressure-tested or approved), **planned**, **in progress**, **done**.

Decided so far: the minimum set of generators, buildings first (PD-003), and the order of what follows (PD-006,
PD-007). Stages and generators G1 to G5 are those of [procedural-generators.md](../design/procedural-generators.md).

## Plans to write

Plan 2 is done. Plan 3 is a draft that has been pressure-tested and waits for the owner. The others aren't written yet. Each row is one plan; its file name gets the date it is written. "Spike" in a
row is what the [bridge spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans) showed that the plan has
to cover.

| # | Plan | Covers | Needs | Status |
|---|---|---|---|---|
| 1 | [Road builder extraction](2026-12-20-road-builder-extraction.md) (not written yet) | Move the road and daylight builders from `curves/` to `gen/road/`; rename `road3` to `corridor3` if saved files and content hashes allow it | — | to plan |
| 2 | [Bridge spike](2026-12-23-bridge-spike.md) | From a `GraphDef` to IR text to a result, then the same text run without coredcc (DEC-027). [Outcome](2026-12-23-bridge-spike-outcome.md) | — | done |
| 3 | [Evaluator core](2026-12-23-evaluator-core.md) | `proc/`: the IR and its text form, op table, checks, ids relative to a group, cache, and the stage 0 nodes. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): lists of records, large snapshots, `switch`, a limit for the cache | 2 | draft 3, pressure-tested twice, not approved |
| 4 | Placement record | One structure for instances, assemblies and joints; prototypes; named connectors; ids inside an instance. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): the same pairs as at a group's border; a frame type | — | to plan |
| 5 | Simple building (G1) | `ops/` and the stage 1 nodes, choosing the `Lattice` quantum (PD-008), storey regions (PD-004). Its operators can start before 3. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): renaming bodies with attribute columns, operators that take their ids, the cost of validation | 3, 4 | to plan |
| 6 | Barriers and power lines (G2) | Stage 2: stations, sweep, revolve, mirror, arrays, prototypes, connectors, `place.mate` with the fastened type (PD-009), wires. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): a path's direction, pairs of neighbouring stations | 5 | to plan |
| 7 | Terrain tile with a road (G3) | Stage 3: promote the test-only road and terrain generators from `tests/gen/`, and generalise the corridor. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): terrain samples beyond 350 × 350 | 1, 6 | to plan |
| 8 | Vegetation stand (G4) | Stage 4: scatter, noise, distance queries, and queries that report the region they read (OI-PC-7) | 7 | to plan |
| 9 | Small fenced site (G5) | Stage 5: the moving types of `place.mate`, with limits, profile inset, `group.map`, nested groups and seeds | 8 | to plan |
| 10 | Straight skeleton | Roofs on any footprint, full inset, parcels | after 9 (PD-006) | to plan |
| 11 | Water | Lakes and rivers; shorelines need surface intersection queries (P4d) | after 10 (PD-007) | to plan |

## Later, not approved yet

| Task | Note |
|---|---|
| Show generated output in the editor | Render geometry from UberTopo (B3) and instances in forgedcc's renderer, which has none. Wanted before G1 can be looked at in forgedcc |
| Mate solver for closed loops | Loops are an error until then |
| Skeletal animation | The skeletal system in coredcc, the deformation code in UberTopo (PD-001); design later |
| Script language | In-house (DEC-025); G1 will show how soon it is needed |
| Cycles on | Decided in principle (DEC-025). Feedback edges with cycles off exist since the bridge spike. Iterating needs a policy and a rule for ids (OI-PC-8); G1 to G3 don't need it |
| Graph runs in the background | Cancelling, and sharing results between threads. No host needs it yet. To solve: a fixed input for each run, while the bridge goes on translating; settled column versions before a body is shared (an atomic count alone isn't enough); dropping the outputs of an op that was cancelled half way. See [plan 3, "Threads"](2026-12-23-evaluator-core/runner.md#threads) |

## Open questions for the owner

Plan 3 has five, in [its section "For the owner"](2026-12-23-evaluator-core.md#for-the-owner).
