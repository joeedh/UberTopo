# Procedural systems: master tasklist

> **Scope:** the procedural system is general. It isn't exclusive to the outdoor environment generators that are
> built first; they are only its first users. Nodes, the evaluator and the placement record shouldn't assume
> outdoor environments.

Tracks the work on UberTopo's procedural systems: the generators and what they need. Each item gets its own
plan, pressure-tested before implementation (`CLAUDE.md`). Update the status here when a plan or its work moves.

Background: [procedural-core.md](../design/procedural-core.md), DEC-025 and DEC-027 in
[decisions.md](../decisions.md). New decisions are recorded in
[procedural-decisions.md](../procedural-decisions.md).

Statuses: **proposed** (the owner hasn't approved it), **to plan**, **draft** (written, not approved; the row says whether it is pressure-tested), **planned**, **in progress**, **done**.

Decided so far: the minimum set of generators, buildings first (PD-003), and the order of what follows (PD-006,
PD-007). Stages and generators G1 to G5 are those of [procedural-generators.md](../design/procedural-generators.md).

## Plans to write

Plans 2 to 8 are built and merged, and row 1 with them. Plan 9 is built and not merged yet. The others aren't written yet. Each row is one plan; its file name gets the date it is written. "Spike" in a
row is what the [bridge spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans) showed that the plan has
to cover. What plan 3 found for plans 4 to 9 is [below the table](#from-plan-3), and so is what plans [4](#from-plan-4), [5](#from-plan-5), [6](#from-plan-6), [7](#from-plan-7), [8](#from-plan-8) and [9](#from-plan-9) found.

| # | Plan | Covers | Needs | Status |
|---|---|---|---|---|
| 1 | Road builder extraction | Move the road builder from `curves/` to `gen/road/`. Renaming `road3` to `corridor3` isn't recommended: it would change every content hash and make saved files unreadable | — | done in stage 5 of [plan 7](2026-12-25-terrain-and-road.md), merged. No plan of its own |
| 2 | [Bridge spike](2026-12-23-bridge-spike.md) | From a `GraphDef` to IR text to a result, then the same text run without coredcc (DEC-027). [Outcome](2026-12-23-bridge-spike-outcome.md) | — | done |
| 3 | [Evaluator core](2026-12-23-evaluator-core.md) | `proc/`: the IR and its text form, op table, checks, ids relative to a group, cache, and the stage 0 nodes. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): lists of records, large snapshots, `switch`, a limit for the cache. [Outcome](2026-12-23-evaluator-core-outcome.md) | 2 | done: merged 2026-12-24, [UberTopo#10](https://github.com/joeedh/UberTopo/pull/10) |
| 4 | [Placement record](2026-12-24-placement-record.md) | One structure for instances, assemblies and joints; prototypes; named connectors; ids inside an instance. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): the same pairs as at a group's border; a frame type. [Outcome](2026-12-24-placement-record-outcome.md) | 3 | done: merged 2026-12-24, [UberTopo#13](https://github.com/joeedh/UberTopo/pull/13) |
| 5 | [Simple building (G1)](2026-12-24-simple-building.md) | `ops/` and the stage 1 nodes, choosing the `Lattice` quantum (PD-008), storey regions (PD-004). Its operators can start before 3. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): renaming bodies with attribute columns, operators that take their ids, the cost of validation. [Outcome](2026-12-24-simple-building-outcome.md) | 3, 4 | done: merged 2026-12-24, [UberTopo#15](https://github.com/joeedh/UberTopo/pull/15) |
| 6 | [Barriers and power lines (G2)](2026-12-24-barriers-and-power-lines.md) | Stage 2: stations, sweep, revolve, mirror, prototypes, connectors, `place.mate` with the fastened type (PD-009), wires. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): a path's direction, pairs of neighbouring stations | 5 | built and merged on 2026-12-25 ([UberTopo#18](https://github.com/joeedh/UberTopo/pull/18)). [Outcome](2026-12-24-barriers-and-power-lines-outcome.md) |
| 7 | [Terrain tile with a road (G3)](2026-12-25-terrain-and-road.md) | Stage 3: promote the test-only road and terrain generators from `tests/gen/`, and generalise the corridor. [Spike](2026-12-23-bridge-spike-outcome.md#what-goes-to-the-next-plans): terrain samples beyond 350 × 350 | 6 | done on 2026-12-26, all seven stages ([outcome](2026-12-25-terrain-and-road-outcome.md)), and merged ([UberTopo#28](https://github.com/joeedh/UberTopo/pull/28), [forgedcc#126](https://github.com/joeedh/forgedcc/pull/126)). [Bumpy ground is slow](2026-12-25-terrain-and-road-outcome.md#times-and-sizes), which the owner accepted (PD-038) |
| 8 | [Vegetation stand (G4)](2026-12-27-vegetation-stand.md) | Stage 4: scatter, noise, distance queries, the stand as numbers, a size for each instance (PD-019). Queries don't report the region they read (OI-PC-7, closed by PD-041) | 7 | built on 2026-12-28, all ten stages and two extra ones ([outcome](2026-12-27-vegetation-stand-outcome.md), [guide](../design/procedural-vegetation.md)), and merged the same day ([UberTopo#43](https://github.com/joeedh/UberTopo/pull/43), [forgedcc#144](https://github.com/joeedh/forgedcc/pull/144)) |
| 9 | [Small fenced site (G5)](2026-12-28-small-site.md) | Stage 5: moving mates with limits, a group that runs for each row (`group.map`), nested groups and seeds, assemblies that are copied as one part (PD-018), level ground under buildings. Profile inset, arrays, `merge` and buildings with other outlines from a table were put off ([question 3](2026-12-28-small-site.md#for-the-owner)) | 8 | built on 2026-12-28, all seven stages and the extra stage 5b ([outcome](2026-12-28-small-site-outcome.md), [guide](../design/procedural-sites.md)), on the branch `procedural/small-site`. Not merged yet |
| 10 | [Other outlines](2026-12-30-other-outlines.md) | Straight skeleton: pitched roofs on any outline, `profile.inset`, buildings with their own outlines from a table. Later: parcels, which need streets first, and choosing gables by hand, which needs a new input of `roof.pitched` and is possible since [migrations](../design/procedural-migrations.md) exist | after 9 (PD-006) | built ([stage 3](2026-12-30-other-outlines/stage-3-table.md), and stage 4 in forgedcc) (PD-055) |
| 11 | [Water](2026-12-30-water.md) | Lakes and rivers as a second grid of heights, which needs no surface intersection queries (P4d) | after 10 (PD-007) | built (PD-056): stages [1](2026-12-30-water/stage-1-lakes.md), [2](2026-12-30-water/stage-2-body.md), [3](2026-12-30-water/stage-3-rivers.md), [4](2026-12-30-water/stage-4-example.md) and [4b](2026-12-30-water/stage-4b-channel.md) here, their tests not run on the owner's machine, and stage 5 in forgedcc. A kept document is missing ([guide](../design/procedural-water.md)) |
| 12 | [Bridges and culverts](2026-12-31-bridges.md) | A road stops at one bank and goes on at the other, with a deck and piers between. Culverts are real tunnels through a dam | after 11 (the owner, 2026-12-31) | **approved** (PD-058). [Stage 1](2026-12-31-bridges/stage-1-gaps.md), gaps in a road, [stage 2](2026-12-31-bridges/stage-2-crossings.md), which finds them at rivers, [stage 3](2026-12-31-bridges/stage-3-deck.md), the deck, piers and railings, and [stage 4](2026-12-31-bridges/stage-4-culvert.md), culverts and an example, are built, and their tests aren't run yet. A kept document is missing. Stage 5, in forgedcc, is open ([bridges](../design/procedural-bridges.md), [culverts](../design/procedural-culverts.md)) |

### From plan 3

What the [evaluator core](2026-12-23-evaluator-core-outcome.md) left for each plan, or found that it needs.

- **Every plan with a node that makes rows (5, 6, 8, 9):** the node gives each row a *draw key*, which decides the row's random choices. It must not depend on how deep
  the group is nested. An id does, so it can't be the key.
- **Every plan that adds a node:** say whether it gives the same bits on every machine (`Exact`). If a node gets a strict and a fast version, the tier has to go into the cache's key.
  An input or output can be an enum since 2026-12-24 (PD-011), such as the side of a road or the corner rule of a wall.
- **4, placement record** (built):
  - `resolve` for a connector's name turned out not to be needed, because the ops find connectors by name. The type for frames is built.
  - The same group at different depths shares no results: a facade at three depths costs three times as much. Prototypes should be made at one depth, or outside the groups.
- **5, simple building** (done, see [its outcome](2026-12-24-simple-building-outcome.md)):
  - The body has to keep a draw key for each face. Until it does, windows can be chosen for the rows of `series.each`, as in the facade.
  - `layout.grid` works as a group of 26 nodes. If that is unwieldy, make it an op and keep the group as its reference in a test.
  - An empty body for `switch`, attributes on a body, and a split for columns of vectors. `logic` and `select` if a graph needs them.
  - Sizes for the cache are untested for bodies with extra attribute columns.
  - The promise to read old graph texts starts after this plan (PD-017). It has [started](../design/procedural-ir-text.md#old-texts).
- **6, barriers and power lines:**
  - Draw keys for stations and connectors. Rows that take theirs from a document's ids are tested here for the first time.
  - `place.connectors` has to give a `ref` to the matching connector of the next pole, or the join for the wires is refused. Plan 4 built that.
  - Sizes for the cache are untested for bodies with curves.
- **7, terrain:**
  - Grids are built, up to 4,096 × 4,096 samples. A change reads all samples several times, about 100 ms for 2,000 × 2,000.
  - The three lanes of a road stay nodes, because a list can't hold lists (PD-014).
  - `prism_arrays` uses sine and cosine, so a node that calls it isn't exact.
- **8, vegetation:**
  - Keeping track of ids cost far more than the work itself: 84 to 250 ms for each op with 100,000 rows. Both [remedies](2026-12-23-evaluator-core-outcome/stage-8-proof.md#where-a-run-with-100000-rows-spends-its-time) are built now ([outcome](2026-12-27-vegetation-stand-outcome/stage-1-ids.md)).
  - A change of one row runs the ops on all rows again.
  - `aggregate` and `random.value`. A collection has at most 2^26 rows.
- **9, small site:**
  - `merge` has to decide what happens to draw keys: rows from two `series` can have the same.
  - `group.map` needs a rule for ids, since an element's id takes the place of a group's node. `seed.derive` is missing too. Both are built in [stage 1 of plan 9](2026-12-28-small-site-outcome/stage-1-rows.md): no id leaves a row's run, so no rule was needed, and `row.seed` gives the seeds.

### From plan 4

What the [placement record](2026-12-24-placement-record-outcome.md) left for each plan, or found that it needs. How to use what it built: [procedural-placements.md](../design/procedural-placements.md).

- **Every plan that places many parts (5 to 9):**
  - A changed prototype makes every op run again that gets the instances' table, also those that read another column of it. With 1,000 poles in each of two lines, making one kind of pole taller took nearly as long as a first run.
  - Make prototypes in one place and pass them into the groups. A group at another depth makes them again.
- **5, simple building:**
  - **No op makes a column with one text in every row,** for example one material for all instances. G2 uses `random.pick` with a single choice instead. An op for that is small, and materials are the first use.
  - `logic` for columns of bools is also needed to switch mirroring off for single rows.
- **6, barriers and power lines:**
  - **The real `body.realize`** (PD-025, [built in stage 4](2026-12-24-barriers-and-power-lines-outcome/stage-4-joining.md)), which copies instances into a body. On a grid it rounds the shift with [floor(s + ½)](2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid).
    - **Parts that touch** have to be joined by a Boolean, or refused: two faces in one place make the body invalid. So does an overlap of one step.
    - **Turned instances** have faces that aren't exactly flat. The builder can allow them, and [all 4,000 buildings that were tried](2026-12-24-simple-building.md#3-what-was-tried-for-this-plan) were valid.
    - Each part brings its own occupancy, so the `spaces` of a shape need a column for it.
  - **Heights of the ground have to be made from the line's own stations,** because a column fits rows only by their ids. If a group makes the stations itself, no height from outside fits them. So the group for the line gets the stations as an input.
  - `curve.stations` has to give the columns `frame`, `number`, `next` and `is_last`, which G2 reads.
  - [Wires between poles with different connectors](2026-12-24-placement-record/ops.md#wires-between-poles-with-different-connectors) use `column.has_ref`.
- **7, terrain:** `ground.height` has to give its column for the stations that it gets, with their ids.
- **8, vegetation:**
  - Instances get a size of their own (PD-019), in the column `scale`. The ops have it since [stage 3](2026-12-27-vegetation-stand-outcome/stage-3-size.md). Drawing, picking and joining have it since [stage 4](2026-12-27-vegetation-stand-outcome/stage-4-size-shown.md).
  - More than about 1,000 different prototypes in one table slow down every run, also an unchanged one. The [way out](2026-12-24-placement-record/prototypes.md#the-cache-counts-parts) isn't built.
  - `random.value` should be able to give evenly spread directions, for [a random turn for each tree](2026-12-24-placement-record/ops.md#a-random-turn-for-each-tree).
- **9, small site:** a finished assembly becomes one part that is copied as a whole (PD-018). [What it has to settle](2026-12-24-placement-record/prototypes.md#assemblies-as-parts-plan-9). Built in [stage 4 of plan 9](2026-12-28-small-site-outcome/stage-4-copies.md): `assembly.place`, with a pose for each copy.

### From plan 5

What the [simple building](2026-12-24-simple-building-outcome.md#for-later-plans) left for each plan, or found that it needs. How to use what it built: [procedural-buildings.md](../design/procedural-buildings.md).

- **Every plan that adds or changes an op (6 to 11):**
  - An op can get another version, input or parameter. [procedural-migrations.md](../design/procedural-migrations.md) says how, so that saved documents still load (PD-054). Its results may change (PD-052).
  - When a plan is finished, it adds a kept text and a kept document with its new ops.
- **6, barriers and power lines:** before a Boolean of two bodies that both have classes and materials, the numbers of these names have to be made equal. `body.realize` does that.
- **8, vegetation:** about half of a first run of G1 is spent outside the ops, on ids, hashes and the cache.
- **9, small site:** `group.map` over a table of footprints makes several buildings in one run (PD-023).
- **No plan yet:** `measure` with volume, normals and bounds, edges and regions as rows, and a split for columns of vectors.

### From plan 6

What [barriers and power lines](2026-12-24-barriers-and-power-lines-outcome.md#for-later-plans) left for each plan, or found that it needs. How to use what it built: [procedural-barriers.md](../design/procedural-barriers.md).

- **Every plan that adds an op (7 to 11):**
  - The ops of plan 6 are in the kept texts now, so their inputs can't change yet, for example `curve.stations`, `sweep` and `body.realize`.
  - An op works on its whole table, so one moved pole among 1,000 costs as much as a first run.
- **7, terrain:**
  - Arcs come into the type `curve` as a new kind of run. `sweep` needs points along them.
  - The last guessed ops, those for G3, went with plan 7.
- **8, vegetation:** `revolve` makes trunks.
- **9, small site:** `array.linear` and `array.radial`, which G2 didn't need. The type `assembly` holds several tables.
- **No plan yet:** one vector out of a table, a column with the same number in every row, sweeps that twist as little as possible.

### From plan 7

What the [terrain tile with a road](2026-12-25-terrain-and-road-outcome.md#for-later-plans) left for each plan. How to use what it built: [procedural-terrain.md](../design/procedural-terrain.md).

- **Every plan that adds an op (8 to 11):** the ops of plan 7 are in the kept texts now, so their inputs can't change yet.
- **8, vegetation:** `ground.height` gives the ground for any table of places, but doesn't know the road. `corridor.clearance` gives the distance to it since [stage 7](2026-12-27-vegetation-stand-outcome/stage-7-queries.md).
- **9, small site:** a level place under a building. Curved ground can't be cut, so the heights have to change before `terrain.body`. Built in [stage 2 of plan 9](2026-12-28-small-site-outcome/stage-2-ground.md): `terrain.level`, `terrain.level_along` and `ground.drape`.
- **No plan yet:** where a curve enters and leaves a tile, the length of a curve, one number out of a column of vectors, tiles that fit together.
- **Crash barriers in bends:** built as [`curve.chords`](2026-12-30-sweep-arcs.md) (PD-053).

### From plan 8

What the [vegetation stand](2026-12-27-vegetation-stand-outcome.md#for-later-plans) left for each plan. How to use what it built: [procedural-vegetation.md](../design/procedural-vegetation.md).

- **Every plan that adds an op (9 to 11):**
  - The ops of plan 8 are in the kept texts now, so their inputs can't change yet.
  - A kept text needs enough rows. With 11 plants two faults in the ops went unnoticed, and with 100 plants they were found.
- **9, small site:**
  - `query.distance` keeps plants clear of areas, lines and placed parts, and `corridor.clearance` of a road with its slopes.
  - Plants that make room for each other have to be in one table. Two groups with plants don't know of each other.
- **11, water:** a shore can be an area for `query.inside` and `query.distance`.
- **No plan yet:** coarser forms for distance, grass as numbers, a cut that goes through more than 20,480 copies, faces that a moved road leaves alone and that are kept.

### From plan 9

What the [small site](2026-12-28-small-site-outcome.md#what-is-open) left. How to use what it built: [procedural-sites.md](../design/procedural-sites.md).

**Open points without a plan.** Which of them comes first is the [owner's decision](#open-questions-for-the-owner).

| Point | Why it matters | What it takes |
|---|---|---|
| An error hides only what depends on it | One wrong number empties all blocks of the site, also the ground and the trees | **Built**, also in forgedcc, which warns about an error in an output that no object shows ([plan](2026-12-28-failed-outputs.md), PD-044). It replaces the idea to keep the last good output |
| Report parts that stand in each other | A building on the fence or a lamp in the drive is only seen in a picture. The tests of stage 5 find it, and no op does | **Approved** ([plan](2026-12-29-parts-in-each-other.md), PD-046): a command, `ubertopo.generated.overlaps`. It is **built** ([stages 1 and 2](2026-12-29-parts-in-each-other/stages-1-2.md), [stage 3](2026-12-29-parts-in-each-other/stage-3-command.md)). Also in forgedcc ([stage 4](2026-12-29-parts-in-each-other/stage-4-forgedcc.md)) |
| An op that gives a table back out of an assembly | `assembly.place` gives an assembly, and `wire.span` needs a table. So there are no wires between copied masts with poses | **Approved** ([plan](2026-12-29-wires-between-copies.md), PD-047): `assembly.table` and `attr.join_equal`. The ops are **built** ([stage 1](2026-12-29-wires-between-copies/stage-1-ops.md), [guide](../design/procedural-assembly-copies.md#wires-between-copies)). [Stage 2](2026-12-29-wires-between-copies/stage-2-forgedcc.md), forgedcc, is built too |
| The key of the row for a clicked part, in `GeneratedFace` | A script couldn't get from a clicked lamp or camera to its row in the table | **Built** ([plan](2026-12-29-clicked-rows.md), PD-045): `rowKey` and `copyRowKey` of a face, and `rowsOf` in [forgedcc](2026-12-29-clicked-rows/stage-3-forgedcc.md). Asked for by [stage 6](2026-12-28-small-site-outcome/stage-6-forgedcc.md#gaps) |
| Join the drive and the road | They were separate bodies, with a strip of grass of 0.5 to 0.7 m between them | **Built** ([plan](2026-12-30-drive-joins-road.md), PD-051): a wider lane and a closing piece. A real junction comes after water in the [generators' plan](../design/procedural-generators.md#left-out-and-why) |
| Skip whole unchanged rows of a table | A run looks at every row: 18 ms for 100 buildings and 64 ms for 300, also if nothing changed. It only matters above about 100 buildings | A cache for the outputs of a whole row in `proc/run/` |

- **Every plan that adds an op (10 and 11):**
  - The ops of plan 9 are in the kept texts now, so their inputs can't change yet.
  - The 13 older ops that were in no kept text are in one now ([which](2026-12-28-small-site-outcome/stage-7-end.md#older-ops-that-no-kept-text-has)). `shape.twist` and `shape.bend` are too, so none of them can get other inputs yet.
- **10, straight skeleton:** moving an outline inwards (`profile.inset`), and buildings with other outlines from a table. Both are built.
- **When a generator needs them:** arrays (parts in a row, a grid or a ring).
- **`merge`:** a line with two kinds of mast needs it, so it has a [plan](2026-12-29-merge-tables.md), approved (PD-048). **Both stages are built:** the op ([stage 1](2026-12-29-merge-tables/stage-1-op.md), [guide](../design/procedural-assembly-copies.md#putting-two-tables-together)) and forgedcc ([stage 2](2026-12-29-merge-tables/stage-2-forgedcc.md)).
- **One object for a whole power line:** [plan](2026-12-29-one-line-object.md), approved (PD-050). **Both stages are built:** the op `assembly.merge` ([stage 1](2026-12-29-one-line-object/stage-1-op.md)) and forgedcc ([stage 2](2026-12-29-one-line-object/stage-2-forgedcc.md)).
- **The drive joins the road:** [plan](2026-12-30-drive-joins-road.md), draft 2 after a [pressure test](2026-12-30-drive-joins-road/pressure-test.md). Approved (PD-051). All four stages are built: the three ops with their [guide](../design/procedural-drive-joins-road.md), the example `small_site`, and forgedcc's test and pictures.

## Later, not approved yet

| Task | Note |
|---|---|
| Show generated output | [Plan](2026-12-24-generated-output.md) for a block that shows what a graph makes, asked for by forge-planner on 2026-12-24 (milestone K1). **Approved** on 2026-12-24 (PD-031 to PD-034) ([outcome](2026-12-24-generated-output-outcome.md)). **Stages 1 to 4 of 5 are done and merged** (UberTopo#21 and #24, forgedcc#101 and #108). [What had to be settled](#showing-generated-output). Stage 5: the wires are built as copies of thin tubes ([plan](2026-12-26-wires-as-copies.md), [outcome](2026-12-26-wires-as-copies/outcome.md)), merged (UberTopo#29, forgedcc#130). Repeated bodies as copies are approved (PD-040) and being built ([plan](2026-12-26-bodies-as-copies.md)). Its stage 2 is built: wires are kept between runs, and a moved pole costs the graph 164 ms instead of 462 ([outcome](2026-12-26-bodies-as-copies/wires-kept-outcome.md)). Its stage 3 is built, off by default: repeated bodies as copies ([outcome](2026-12-26-bodies-as-copies/list-outcome.md)). It is merged (UberTopo#33). forgedcc switches it on in stage 4, which was [tested with a prototype](2026-12-26-bodies-as-copies/forgedcc-test.md) and is built |
| Bend and twist shapes | [Plan](2026-12-29-graph-bending.md): `shape.twist` and `shape.bend`, for twisted towers, balusters and curved buildings with windows. **Approved** on 2026-12-29 (PD-049), five stages, twist first. [Stage 1](2026-12-29-graph-bending/stage-1-cutting.md), the cutting without an op, and [stage 2](2026-12-29-graph-bending/stage-2-twist.md), `shape.twist`, and [stage 3](2026-12-29-graph-bending/stage-3-bend.md), `shape.bend` with the kept text of both, are built. Stage 4 is forgedcc's part. [Stage 5](2026-12-29-graph-bending/stage-5-places.md), `place.twist` and `place.bend` for placed parts, is built. A small op that lets `sweep` follow arcs, also for crash barriers in bends, has [a plan of its own](2026-12-30-sweep-arcs.md), approved on 2026-12-30 (PD-053). `curve.chords` is [built](2026-12-30-sweep-arcs.md#outcome) |
| Parts on twisted walls | [Plan](2026-12-31-parts-on-twisted-walls.md), **approved** and built on 2026-12-31 (UberTopo#103, forgedcc#186): placed parts can stand beside a twisted wall or inside it. The plan changes only the guide: cut windows, balconies at floors, flush panels on blank walls |
| Migrations of old graphs | [Plan](2026-12-30-graph-migrations.md): old graphs load after an op got other inputs, parameters or another name (PD-052). **Approved** on 2026-12-30 (PD-054), three stages. Stage 1 is built and merged (coredcc#33). Stage 2, UberTopo's part, is built ([outcome](2026-12-30-graph-migrations.md#outcome-of-stage-2)), so an op can change now: [how](../design/procedural-migrations.md). Stage 3 is forgedcc's, and comes with the first op that changes |
| Mate solver for closed loops | Loops are an error until then |
| Skeletal animation | The skeletal system in coredcc, the deformation code in UberTopo (PD-001); design later |
| Script language | In-house (DEC-025); G1 will show how soon it is needed |
| Cycles on | Decided in principle (DEC-025). Feedback edges with cycles off exist since the bridge spike. Iterating needs a policy and a rule for ids (OI-PC-8); G1 to G3 don't need it |
| Graph runs in the background | Cancelling, and sharing results between threads. No host needs it yet. To solve: a fixed input for each run, while the bridge goes on translating; settled column versions before a body is shared (an atomic count alone isn't enough); dropping the outputs of an op that was cancelled half way. See [plan 3, "Threads"](2026-12-23-evaluator-core/runner.md#threads) |

### Showing generated output

From forge-planner, 2026-12-24. No plan has this yet.

- **A prototype's key stands for its mesh for all time.** [Plan 4](2026-12-24-placement-record/prototypes.md) uses the hash of the content. If anything outside that hash changes the mesh, such as a setting for tessellation, it has to be part of the key. Nobody has checked this.
- **From a face number of a prototype's mesh back to a face:** coredcc's `faceRef` does that only for a complex block. Here a face is named by the instance's id and the id inside the prototype.
- **forgedcc's renderer has no two-sided materials.** It draws the front of a face only, so a sheet such as a fence can't be seen from behind (seen in the pictures of plan 6, stage 2). For a yard whose path runs counter-clockwise, the front is on the inside.
- **A wire has no faces** (plan 6). It is one edge with a curve, a radius and a material, so the block gives hosts a thin tube for it, as a copy ([plan](2026-12-26-wires-as-copies.md)). Wires of equal shape share a tube, so on flat ground one is enough for many wires.
- **A result is several tables,** such as poles, arms, insulators and wires (PD-027). A face without a material gets that of the instance's column `material`.
- **Nothing puts these instances into a document yet.** The proofs of plan 6 write JSON, and a script makes the pictures.
- **coredcc still lacks** several materials in one mesh (forge-planner will propose it), attributes for each instance, a size apart from the matrix, and assemblies copied as one part.

## Open questions for the owner

**Which of plan 9's other [open points](#from-plan-9) comes next?** The first in the table is being built.

Plan 9's three questions were answered on 2026-12-28, and it is approved (PD-042). Plan 7's three were answered on 2026-12-26 (PD-035, PD-036 and PD-038), and it is approved (PD-037).

Plan 6's three were answered on 2026-12-24 (PD-027 to PD-029), and it is approved (PD-030). Plan 4's four were answered on 2026-12-24 (PD-018 to PD-021, [record](2026-12-24-placement-record.md#for-the-owner)), and it is approved (PD-022). Plan 3's five were answered on 2026-12-23 (PD-013 to PD-017).
