# Water at the edge of the tile

- **Status:** built on the branch `procedural/water-at-tile-edge`. The permanent tests are compiled, but **not run yet**, as the owner asked. The numbers here come from throwaway programs.
- **Plan:** [2026-12-30-water.md](../2026-12-30-water.md). The op is that of [stage 2](stage-2-body.md).

## The fault

- Where a river or lake reaches the edge of the tile, its body ended in one plane with the side of the ground.
- The body reaches 10 cm into the ground below the bed, and a little into the banks. There both faces were drawn at the same place and flickered.

## The repair

- **The water ends 1/256 m (3.9 mm) inside the edge.** The side of the ground then hides the strip. It is `kEndInside` in `water_body.h`, and only the outermost lines of the grid move.
- **Why 1/256 m:**
  - It is a whole number of the body's steps (32), so the end stays exactly flat.
  - It is far more than what rounding in a renderer moves a face, and far less than the smallest cell that was tried (25 mm).
  - A larger distance only widens the slit between two tiles.
- **Unchanged:** the inputs and outputs of the op, its version, the ids of all faces, and water that doesn't reach the edge.

**Price:**
- From very near, one sees a strip of the bed, 4 mm wide, in front of the water's end.
- Between the waters of two tiles side by side there is a slit of 8 mm. In a picture of two equal tiles it is a thin, slightly darker line. Before, the two ends touched.

## Other ways

Each was run on the same 238 random tiles, 231 of them with water at the edge.

| Way | Failed the full check | Nearest to the ground's side | In one plane with it | Water's lower border above the drawn ground |
|---|---|---|---|---|
| Before | 0 | 0 mm | 3,778 m² | never |
| 1 mm inside | 0 | 0.98 mm | none | never |
| **4 mm inside (chosen)** | 0 | 3.9 mm | none | never |
| 10 mm inside | 0 | 10 mm | none | never |
| The end follows the bed, at least 1 cm of water | 84 | 0 mm | 24 m² | on 8,218 m, up to 9 cm |
| The end follows the bed, at least 10 cm of water | 0 | 0 mm | 238 m² | on 8,648 m, up to 12 cm |

- **An end that follows the bed** doesn't work, because the drawn bed and the drawn ground differ by centimetres. One sees gaps in some places, and the faces still share a plane in others.
- **Not built, only thought through:**
  - Ending outside the tile shows the strip everywhere and overlaps the next tile.
  - Moving only the lower border inwards gives a slanted end that isn't flat, and in the banks it still lies in the plane of the ground's side.
  - Leaving out the dry cells at the edge keeps the strip below the bed.

## The version stays

- `water.body` is still version 1. A version goes up only when the inputs, outputs or parameters of an op change ([rules](../../design/procedural-migrations.md)).
- A saved graph may give another result ([PD-052](../../procedural-decisions/from-pd-050.md#pd-052-old-graphs-may-give-another-result-and-are-migrated-2026-12-30)). So the kept texts stay as they are, and only their expected results changed.
- **Changed:** the second output in the expected files of `lake_and_river` and `bridge_and_culvert`, and the results of `lake-and-river-1` and `bridge-and-culvert-1` in `test_proc_kept_texts`. The two kept documents with water were made after the repair.

## What was measured

**759 random tiles** through the real ops, before and after: lakes, rivers, rivers into lakes, flat shores nearly along an edge, lakes in a corner, and water over the whole tile. 740 have water at the edge, along 105 km. 126 more were refused, the same ones before and after.

- **Full check:** all pass, and all triangles are closed.
- **Distance to the ground's side:** 3.9 to 4.03 mm. Before, it was 0 to 0.12 mm.
- **Water away from the edge:** all 19 tiles have the same hash. At the edge, all ids and all 75,548 faces that don't touch it are the same.
- **Gaps:** none are new. In 2 tiles the water's lower border is above the drawn ground, on 4.2 m and by up to 3.8 cm. It was so before too.
- **Threads:** the same hash with 1, 2, 7 and 16.
- **Ground in blocks of 10 samples:** another 145 tiles, with the same result and without any gap below the water. The 759 tiles had blocks of 1, but for the 27 with samples at most 0.5 m apart.

**Time of `water.body`** on 401 x 401 samples, the mean of four runs in turn. The times of one version differ by up to 40%.

| | Before | After |
|---|---|---|
| River, `steps` 4 | 1.09 s | 1.17 s |
| River, `steps` 2 | 0.21 s | 0.24 s |
| Lake over the whole tile, `steps` 4 | 5.8 s | 5.4 s |
| Lake over the whole tile, `steps` 2 | 0.84 s | 0.80 s |

The river was a little slower in each of the four pairs. Why wasn't looked into.

## Tests

- `test_ends_of_body` in `test_water.cc`: water over the whole tile with its corners, and a shore nearly parallel to an edge. `has_good_ends` in `support/water_bodies.h` checks the distance to the edge, and that the ground covers the lower border.
- `test_body_at_the_edge` and `test_straight_river` use it too.

## Found on the way

- **`water.body` refuses many tiles with samples 0.1 to 0.3 m apart** with "no body can be made of the water: DegenerateShell", 18 of 45 in the last run. It did so before this change. With samples 0.5 m apart or more it didn't happen.
