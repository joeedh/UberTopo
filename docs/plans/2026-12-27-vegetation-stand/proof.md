# Plan 8: the proof and the tests

Part of [plan 8](../2026-12-27-vegetation-stand.md), draft 1.

## The graphs

**`stand`: a mixed stand on the tile of plan 7,** 600 m × 600 m with its road, and the same at 2 km.

1. `sample.lattice` over the whole tile, every 3 m.
2. **Species:** `random.pick` with oak, pine and hazel. `random.value` for the size, `random.pick` for one of three shapes, `column.lookup` for the prototype and its radius.
3. `prune.spacing` with radius × size. Large plants have priority.
4. `ground.height` for z, `random.direction` for the turn, `attr.set` with `scale`, and `place.at`.
5. **Masks:** `field.noise` above a limit, `query.inside` for the stand's outline and for a clearing, `corridor.clearance` above 3 m, `query.distance` above 8 m from a power line. `logic` joins them, and `filter` applies them.
6. **The record,** a group: `aggregate`, `stand.layers`, `profile.area`, `column.math`.

**`hedge`:** shrubs along a curve, by `curve.stations`, with sizes, and a nest box on the connector of each tenth plant. It shows sizes with connectors.

**The plants:** `section.make` with trunk and crown, `revolve`, faces with the materials `bark` and `leaves` by their class, `body.finish` with a solid inside, `proto.make.body`. 9 prototypes.

## What has to hold

| # | Check |
|---|---|
| S1 | The noise's limit goes down: every old plant is still there with an equal id, frame, size and prototype |
| S2 | The clearing moves: the plants that differ are exactly those in one of the two clearings |
| S3 | The road moves: the plants that differ are exactly those with less than 3 m clearance to one of the two roads. The ops before the masks don't run |
| S4 | A road that moves where there are no plants: nothing after the flags runs |
| S5 | The tile is cut in half: plants more than 40 m from the cut are equal |
| S6 | No two plants are closer than the sum of their radii, and no point that was dropped could stand |
| S7 | The record's crown volume is the sum over the plants' bodies, placed and measured one by one |
| S8 | The rows in another order: the same plants |
| S9 | The document, its text, and the text run without coredcc give equal hashes |
| S10 | The same with clang-cl, cl and gcc, in CI |
| S11 | A body of twice the size is drawn, picked, cut and realized like one that was made twice as large |

## The tests

- `test_proc_scatter`, `test_shape_queries`, `test_road_clearance`, `test_proc_aggregate`, `test_shape_stand`, `test_proc_stand_proof`, and more cases in the tests of placements.
- **Hostile inputs:** areas far from the origin, spacing below the least, no rows, NaN in a column, radii of 0, all points in one place, 1 million rows in one spot.
- **Kept text:** `stand` with 60 m of ground, once the plan is finished.
- **Pictures** in forgedcc after stages 3 and 6, on the graphics card: from above to see patterns, from the ground, and in the cut view.

## Measurements

The table in [section 7](../2026-12-27-vegetation-stand.md#7-times-memory-and-the-stop-rule) for the 2 km tile, each the median of five runs, and the time of each op.
