# Plan 7: the proof and the tests

Part of [the plan](../2026-12-25-terrain-and-road.md), draft 1.

## The graphs

**`terrain_road.graph.txt`, the proof.** About 20 nodes:

| Part | Nodes |
|---|---|
| Ground | `terrain.grid` → `terrain.body` |
| Line | `curve.alignment` (four points, two bends) → `curve.stations` every 200 m → `ground.height` → `math` → `curve.profile` |
| Road | Four `road.lane`: a lane and a shoulder on each side |
| Join | `corridor.fit` → `corridor.place` → `proto.make.body` → `place.set` |

- **A user can change:** the points and radii, the height above the ground, lane widths, the steepness of cut and fill, the materials, and the heights of the ground.
- **The large tile:** 421 × 421 samples at 5 m, that is 2 km × 2 km without the margin of 10 samples on each side. These 177,241 samples are over the limit of 4,096 for the text (PD-015), so they are in a file `HASH.grid`, which the test writes itself from a formula. No large file goes into the repository.
- **The small tile, for the kept texts:** 61 × 61 samples (3,721, so they fit into the text) at 5 m, 200 m × 200 m without the margin, in blocks of 5 × 5, with one road.

**`road_side.graph.txt`, with G2 and G1.** The same tile with:
- a power line from G2 beside the road: `ground.height` instead of the group `hills`;
- posts along the shoulder: `curve.stations` on the road's own curve, then `place.offset` to the side;
- a building from G1, placed at the ground's height below its middle.

**What isn't solved there:** the building's floor is level and the ground isn't, so one side is buried or floats. A level pad under a building goes to plan 9. The graph keeps the poles and the building away from the road by its numbers. Queries for that are part of plan 8.

## What has to be shown

| # | Proof |
|---|---|
| P1 | The tile passes the **full** check without an issue, on the large and the small ground |
| P2 | The same text run without coredcc gives the same hash as in a document. So does the file with samples outside the text |
| P3 | Saved, loaded, renamed and renamed back: equal hash each time |
| P4 | **Ids.** Road 1 m and 20 m to the side, 2 m higher over 300 m, another radius, another steepness, a longer first part: blocks away from the road unchanged, all pieces of lanes and slopes keep their ids. Only blocks that the road newly covers or leaves appear and disappear. An added point in the line adds only the pieces at its own stations |
| P5 | **Random roads:** 200 for each steepness of ground (5, 10 and 20%), from any edge to any edge, bends with radii from 100 to 1,000 m. Each is either built and passes the check of faces and edges, or is refused with a reason from the list in [ops.md](ops.md). 20 of them also pass the full check |
| P6 | Every refusal in ops.md has a test, among them a road that ends inside, two roads, and a steep slope without ground |
| P7 | A second text with one changed number gives the same as a first run with it. No op runs whose inputs are the same |
| P8 | Pictures: the whole tile, a cut, a bank, the border of two blocks from close by. In a document through `ubertopo.Generated`, with a click on a lane that gives its key |
| P9 | Times and memory against the [stop rule](../2026-12-25-terrain-and-road.md#7-times-memory-and-the-stop-rule) |

## The tests

- **Permanent tests are small:** the tile of 61 × 61 samples. The large tile, the random roads and the full check get the label `long` and run in the full tier.
- **The old tests in `tests/gen/` stay.** They test the surfaces and the older slopes with corners between cut and fill, which saved files could hold.
- **Against another method:** the height of the slope's foot and of the road's edges is compared with a plain search in the samples.
- **Kept texts:** the graph with the small tile is added when the plan is finished.
