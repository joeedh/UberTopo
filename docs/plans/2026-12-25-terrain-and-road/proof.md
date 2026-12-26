# Plan 7: the proof and the tests

Part of [the plan](../2026-12-25-terrain-and-road.md). **Draft 2, after a pressure test, approved on 2026-12-26.** Built, with all proofs ([results and what differs](../2026-12-25-terrain-and-road-outcome/stage-7-proof.md)).

## The graphs

**`terrain_road.graph.txt`, the proof.** About 18 nodes:

| Part | Nodes |
|---|---|
| Ground | `terrain.grid` → `terrain.body` |
| Line | `curve.alignment` (four points, two bends) → `ground.follow` |
| Road | Four `road.lane`: a lane and a shoulder on each side |
| Join | `corridor.fit` → `corridor.place` → `proto.make.body` → `place.set` |

- **A user can change:** the points and radii, the height above the ground, lane widths, the steepness of cut and fill, the materials, and the heights of the ground.
- **The large tile:** 421 × 421 samples at 5 m, that is 2 km × 2 km without the margin of 10 samples on each side. These 177,241 samples are over the limit of 4,096 for the text (PD-015), so they are in a file `HASH.grid`, which the test writes itself from a formula. No large file goes into the repository.
- **The small tile, for the kept texts:** 61 × 61 samples (3,721, so they fit into the text) at 5 m, 200 m × 200 m without the margin, in blocks of 5 × 5, with one road and a table of heights for `curve.profile`.

**`road_side.graph.txt`, with G2 and G1.** The same tile with:
- a power line from G2 beside the road: `ground.height` instead of the group `hills`;
- posts along the shoulder: `curve.stations` on the road's own curve, then `place.offset` to the side;
- a building from G1, placed at the ground's height below its middle.

**What isn't solved there:** the building's floor is level and the ground isn't, so one side is buried or floats. A level pad under a building goes to plan 9. The graph keeps the poles and the building away from the road by its numbers. Queries for that are part of plan 8.

## What has to be shown

| # | Proof |
|---|---|
| P1 | The tile passes the **full** check without an issue, on the large and the small ground. It has one space, which is solid |
| P2 | The same text run without coredcc gives the same hash as in a document. So does the file with samples outside the text |
| P3 | Saved, loaded, renamed and renamed back: equal hash each time |
| P4 | **Ids.** See [below](#which-ids-may-change-p4) |
| P5 | **Random roads.** See [below](#random-roads-p5) |
| P6 | Every refusal in [ops.md](ops.md) has a test, among them a road that ends inside, one that runs along the edge, one that crosses itself, two roads, and a steep slope without ground |
| P7 | A second text with one changed number gives the same as a first run with it. No op runs whose inputs are the same |
| P8 | Pictures: the whole tile, a cut, a bank, the border of two blocks from close by, the road at the edge of the tile, and forgedcc's cut view through the road, with earth below it. In a document through `ubertopo.Generated`, with a click on a lane that gives its key |
| P9 | Times and memory against the [stop rule](../2026-12-25-terrain-and-road.md#7-times-memory-and-the-stop-rule) |
| P10 | **The outline.** Every tile that is built, in every test, has the four corners. The area of its upper faces, seen from above, is exactly the tile's. Every edge that only one upper face uses lies on the tile's edge, and together they are as long as its outline |

### Which ids may change (P4)

| Change | What may appear or disappear |
|---|---|
| Heights, steepness, widths, materials, the ground | Blocks that the slopes newly cover or leave |
| Whole road 1 m or 20 m to the side, first point further out | The same blocks |
| A bend moved, or another radius | The same blocks, and stations at the end of the sections on both sides of the bend, if a section's number of pieces changes |
| A bend added or removed | The same blocks, and all stations of the section that is divided or joined |
| Whole road shifted along itself | The same blocks, and stations of the first and the last section |

- **Everything else keeps its id,** also the sides and the bottom.
- **The first and the last section** can also change by one station if the slopes at the tile's edge get wider: in 2.7% of the random roads when a slope there got up to 3 m wider [sim].

### Random roads (P5)

On a tile of 600 m with the spacing and blocks of the large one. It finds the same faults, and the full check takes 3 to 8 s instead of 40 to 60 s, and about 30 s on ground with noise. All roads are 11 m wide and have radii from 100 to 1,000 m, unless the table says otherwise.

| Ground | Roads | Have to be built | In the prototype |
|---|---|---|---|
| Smooth, 5% | 60 | 95% | 200 of 200 |
| Smooth, 10% | 100 | 95% | 199 of 200 |
| Smooth, 20% | 60 | 90% | 196 of 200 |
| Smooth, 10%, near and through corners of the tile | 60 | No share, but P10 | 187 of 200, 203 of 250 |
| Smooth, 10%, along an edge, or both ends on one edge | 60 | No share, but P10 | 183 and 188 of 200 |
| Smooth, 10%, bends that touch | 40 | 90% | 195 of 200 |
| Smooth, 10%, hairpins with radii of 15 to 80 m | 40 | No share, but P10 | 203 of 450 |
| 10% with terraces of 4 m | 40 | 90% | 98 of 100 |
| 10% with banks 3 m high, one sample wide, every 97 m | 40 | 90% | 99 of 100 |
| 10% with noise of ±1 m at each sample | 40 | 90% | 99 of 100 |

- **Every road is either built,** and then passes P10, or refused with a reason from the list in ops.md.
- **The full check** runs on a fifth of them, about 100 tiles, and on all hairpins that are built. On ground with noise it runs on 3.
- **Time:** about 4 minutes to build all 540, and 10 to 12 minutes for the full checks, measured with the prototype on one thread. Two tests in the full tier, one for smooth ground and one for the rest.
- **One tile of 2 km** is built for the times, and gets the full check once.
- **No other terrain is tried:** real height data isn't in the repository, and all ground comes from formulas.

## The tests

- **Permanent tests are small:** the tile of 61 × 61 samples. The large tile, the random roads and the full checks get the label `long` and run in the full tier.
- **The old tests in `tests/gen/` stay.** They test the surfaces and the older slopes with corners between cut and fill, which saved files could hold.
- **Against another method:** the height of the slope's foot and of the road's edges is compared with a plain search in the samples. The foot has to be at least as far out as the formula says, everywhere.
- **Station names:** the simulation of [ops.md](ops.md#the-road) becomes a test on the real op: 300 random lines, each change once.

**Files that exist and have to change**

| File | What happens |
|---|---|
| `tests/data/proc/all_ops.txt` | Gets the new ops and types, in each stage that adds some |
| `g3.graph.txt`, `g3.values.txt`, `g3.large.values.txt` | Replaced by `terrain_road.*` in stage 7, when the guessed ops go |
| `test_proc_run` | Its test of samples in a file is the only one. It reads the large values of `terrain_road` instead |
| `test_dcc_proc_generators`, `test_dcc_proc_grids` | Use the real graph instead of `g3_recipe` |
| `docs/design/procedural-ir-text.md` | Its example names the new files |
| Kept texts | The graph with the small tile is added when the plan is finished |
