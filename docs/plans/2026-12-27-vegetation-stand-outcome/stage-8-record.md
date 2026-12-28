# Plan 8, stage 8: the stand's record

## Result

- **All five outputs of `stand` run** on both tiles. The record's numbers agree with a second calculation from the plants' bodies, plant by plant.
- **The leaf area index is 1.28 on the tile of 600 m and 1.36 on that of 2 km.** That is right for these prototypes and this open stand, but low for a forest. [What a forester would doubt](#what-a-forester-would-doubt) says why.
- **One goal is missed.** With the record, another limit for the noise takes 236 ms on 2 km (goal 200 ms, stop at 500 ms). Without it, it takes 160 to 167 ms.
- All three ops are exact. No existing op, id, hash, draw key or kept text changed.
- All ops of the plan are built, so `tests/support/proc_planned_ops.h` is gone.

## What is built

| File, in `source/ubertopo/` | What it has |
|---|---|
| `proc/nodes/scatter/aggregate.cc` | The op `aggregate` |
| `shape/scatter/plant_size.*` | The height and the crown of a body, and the crown's volume below any height |
| `shape/scatter/stand_ops.*` | The ops `stand.measure` and `stand.layers` |
| `tests/test_proc_aggregate.cc`, `tests/test_shape_stand.cc` | The tests of the ops |
| `tests/test_proc_stand_record.cc` | The record of both tiles and one of the hedge. `--table` prints the tables below |
| `tests/support/cut_volume.h` | A second way to a volume below a height, for the tests |

### `aggregate`

- **Sums** go from the lowest id to the highest one, one after the other.
- **The standard deviation** is that of all rows (divided by n, not by n − 1). It uses the differences from the mean and corrects them for the rounding of the mean. So numbers near 10¹⁵ that differ by a few units get the right one. The square root is `std::sqrt` as in the other exact ops. IEEE 754 demands the nearest number for it, so it has the same bits everywhere.
- **The result has only new columns.** If the input has a column `count`, it is dropped like all others, and it can be added up as `count_sum`.
- **Two equal names** are refused with the name. This can only happen if `by` itself is called `count` or, for example, `height_sum`.

| Input | Result |
|---|---|
| No rows, no `by` | One row with zeros |
| No rows, with `by` | No rows, but all columns |
| One row | Deviation 0 |
| `by` is a column of numbers with decimals, of flags or of anything else | Refused: texts and whole numbers only |
| A missing column, or a text in `columns` | Refused, with the column's name |
| Numbers so large that the sum or a square isn't finite | Refused |

### `stand.measure`

- **Heights count from the frame.** The part of the trunk below it doesn't count.
- **Each prototype is measured once** and kept for later runs. The key is the prototype's content and the name of the crown's class.
- **Existing columns** `height`, `crown_base` and `crown_radius` are replaced.
- **A plant without a crown** has its height as `crown_base`, and the radius 0.
- **Heights are along the plant's own axis,** so leaning, turning and mirroring change nothing.
- **Attached parts:** only the body of the row's own prototype counts. The nest boxes of the hedge are rows of another table, with their own height. A larger shrub doesn't make its box larger.

### `stand.layers`

- **The crown** is everything in the body above the lowest point of the crown's faces, so the trunk inside it and rooms count too.
- **The volume below a height is exact for flat faces.** Between two heights at which a corner lies, it is a polynomial of degree 3. Its numbers are found once for each prototype and kept.
- **Borders:** a plant that ends exactly at a border needs no layer above it. A layer thicker than the highest plant gives one row.
- **Part of a crown below the frame** is in no layer.

## What differs from the plan

| Plan | Now | Why |
|---|---|---|
| Ids and draw keys come from the node and the value | Ids do. Draw keys come from the value (or the number of the layer) alone | A draw key never comes from an id or a node, as with all new ops |
| A prototype that isn't closed is refused | Only if it has a crown | The volume isn't needed otherwise |
| `stand.measure` says nothing about curved faces and open bodies | Curved faces are refused, open bodies are measured | A corner doesn't tell how high a curved face goes. Heights don't need a closed body |

- **The last digits depend on ids.** The same stand inside another group has other ids, so it is added up in another order, and its sums can differ in the last digit. Another order of the rows changes nothing.

## The numbers of the stand

The trunk diameters (oak and pine 0.4 m, hazel 0.12 m, times the size), the leaf area in a cubic metre of crown (0.55, 0.8 and 0.7 m²) and the shares of the species are **plausible numbers without a source.** What follows from them is no better.

- **Stage 9 changed the oaks' trunks** from 0.6 m to 0.4 m, in the graph's numbers and in the shapes, because the basal area was too large. The tables have the new numbers. Apart from the diameters and the basal area, only the volume and the leaves of the oaks' crowns changed, by 0.2 %, because the neck of the trunk belongs to the crown.

- The area is that of the outline, with the clearing, the road, the strip under the power line and the gaps of the noise in it.
- The basal area (the cross-section of all trunks) isn't in the record. The test calculates it from the diameters.
- Heights are the mean, and then the smallest and the largest.

### 600 m, 30.97 ha

| | All | Oak | Pine | Hazel |
|---|---|---|---|---|
| Stems | 3,198 | 1,496 | 512 | 1,190 |
| Stems per ha | 103.3 | 48.3 | 16.5 | 38.4 |
| Crown cover | 0.392 | 0.320 | 0.046 | 0.026 |
| Height, m | 11.4 (1.8 to 25.9) | 15.9 (8.5 to 20.8) | 17.5 (10.5 to 25.9) | 3.2 (1.8 to 5.2) |
| Deviation of the height, m | 6.9 | 3.0 | 3.9 | 0.8 |
| Mean base of the crown, m | 3.1 | 4.6 | 5.1 | 0.3 |
| Mean trunk diameter, m | 0.319 | 0.454 | 0.395 | 0.116 |
| Basal area, m² per ha | 10.5 | 8.0 | 2.1 | 0.4 |
| Crown volume, m³ per ha | 22,260 | 19,907 | 1,936 | 417 |
| Leaf area index | 1.279 | 1.095 | 0.155 | 0.029 |

### 2 km, 361.31 ha

| | All | Oak | Pine | Hazel |
|---|---|---|---|---|
| Stems | 39,744 | 18,529 | 6,350 | 14,865 |
| Stems per ha | 110.0 | 51.3 | 17.6 | 41.1 |
| Crown cover | 0.418 | 0.341 | 0.049 | 0.028 |
| Height, m | 11.4 (1.8 to 26.0) | 15.9 (8.4 to 20.8) | 17.4 (10.5 to 26.0) | 3.2 (1.8 to 5.2) |
| Deviation of the height, m | 6.9 | 3.0 | 3.8 | 0.8 |
| Mean base of the crown, m | 3.0 | 4.5 | 5.1 | 0.3 |
| Mean trunk diameter, m | 0.318 | 0.453 | 0.394 | 0.116 |
| Basal area, m² per ha | 11.1 | 8.5 | 2.2 | 0.5 |
| Crown volume, m³ per ha | 23,658 | 21,181 | 2,028 | 449 |
| Leaf area index | 1.359 | 1.165 | 0.162 | 0.031 |

### Layers

m³ of crown and m² of leaves in a m³ of air:

| Height, m | 600 m: crown | leaves | 2 km: crown | leaves |
|---|---|---|---|---|
| 0 to 1 | 0.0063 | 0.0044 | 0.0068 | 0.0047 |
| 1 to 2 | 0.0198 | 0.0138 | 0.0214 | 0.0150 |
| 2 to 3 | 0.0125 | 0.0087 | 0.0136 | 0.0095 |
| 3 to 4 | 0.0140 | 0.0092 | 0.0153 | 0.0100 |
| 4 to 5 | 0.0488 | 0.0297 | 0.0524 | 0.0319 |
| 5 to 6 | 0.1136 | 0.0671 | 0.1211 | 0.0715 |
| 6 to 7 | 0.1717 | 0.0998 | 0.1839 | 0.1067 |
| 7 to 8 | 0.2249 | 0.1292 | 0.2397 | 0.1376 |
| 8 to 9 | 0.2589 | 0.1473 | 0.2761 | 0.1571 |
| 9 to 10 | 0.2644 | 0.1504 | 0.2818 | 0.1601 |
| 10 to 11 | 0.2520 | 0.1429 | 0.2683 | 0.1521 |
| 11 to 12 | 0.2269 | 0.1284 | 0.2411 | 0.1364 |
| 12 to 13 | 0.1924 | 0.1087 | 0.2047 | 0.1155 |
| 13 to 14 | 0.1460 | 0.0826 | 0.1553 | 0.0877 |
| 14 to 15 | 0.1052 | 0.0596 | 0.1108 | 0.0627 |
| 15 to 16 | 0.0744 | 0.0423 | 0.0775 | 0.0440 |
| 16 to 17 | 0.0474 | 0.0271 | 0.0487 | 0.0278 |
| 17 to 18 | 0.0283 | 0.0164 | 0.0290 | 0.0167 |
| 18 to 19 | 0.0129 | 0.0076 | 0.0131 | 0.0077 |
| 19 to 20 | 0.0039 | 0.0025 | 0.0039 | 0.0025 |
| 20 to 21 | 0.0009 | 0.0007 | 0.0009 | 0.0007 |
| 21 to 22 | 0.0004 | 0.0003 | 0.0004 | 0.0003 |
| 22 to 23 | 0.0002 | 0.0001 | 0.0002 | 0.0001 |
| 23 to 24 | 0.0001 | 0.0001 | 0.0001 | 0.0001 |
| 24 to 25 | 0.0000 | 0.0000 | 0.0000 | 0.0000 |
| 25 to 26 | 0.0000 | 0.0000 | 0.0000 | 0.0000 |

- The leaves of all layers, times their thickness, add up to the leaf area index.
- **By hand,** for the oaks on 600 m: the three prototypes have 269.0, 239.7 and 292.9 m³ of crown, 267.2 on average. The oaks have a mean size of 1.135, so a mean crown should have a little more than 267.2 × 1.135³ = 391 m³, as large ones count more. It has 412.1. 48.3 stems × 412.1 m³ × 0.55 / 10,000 m² = 1.095.

### What a forester would doubt

This list is from general knowledge. No yield table was looked up.

- **The leaf area index** of closed mixed forests is usually 3 to 6. Here it is 1.3 because only about 40 % of the ground is under crowns. Under the crowns alone it is 3.3, which is plausible.
- **The basal area fits the cover now.** 10.5 m² per ha at a cover of 0.39 would be about 27 at full cover, and closed stands usually have 25 to 40. A mean oak has a trunk of 45 cm and a crown 9 m wide, which go together. With trunks of 0.6 m it was 52 at full cover.
- **Oaks are still short for their trunks.** 15.9 m at 45 cm is a ratio of 35. That is a tree with much room and not one in a closed forest. For the pines it is 44. Both fit an open stand.
- **There are no young trees.** All sizes are between 0.7 and 1.3, so no oak is below 8.4 m and no pine below 10.5 m.
- **A hazel has many thin stems** and not one of 12 cm. The means over all species mix it with the trees, so 11.4 m describes neither of them. The table of the species is the better one.
- **The layer from 0 to 4 m is nearly empty.** Its leaf area index is 0.04, which would be a forest without undergrowth.
- **The crown cover adds up all circles,** also where they overlap. A circle is 2.6 % larger than the crown's outline with 16 corners.

**Recommendation:** take the diameters, the leaves and the shares from a source before anybody uses the numbers. This only needs other values in the graph.

## Times

Release build, clang-cl, medians of 7 runs, 2 km.

| | Without the record | With it | Goal | Stop |
|---|---|---|---|---|
| First run | 1.52 s | 1.56 s | 2.5 s | 5 s |
| Another limit for the noise | 160 to 167 ms | **233 to 239 ms** | 0.2 s | 0.5 s |
| Another shape of the oaks | 51 to 57 ms | 110 to 113 ms | 0.3 s | 0.6 s |
| The road moved, all | 550 to 563 ms | 616 to 628 ms | | |
| The road moved, without the road's own ops | 211 to 229 ms | **290 to 297 ms** | 0.2 s | 0.5 s |
| Layers of another thickness | | 11 ms | | |
| Values of the first run | 223.5 MB | 255.1 MB | 300 MB | 512 MB |

On the tile of 600 m the record adds 7 ms to another limit (15 to 22 ms).

**Where the 70 ms go:**

| | ms |
|---|---|
| `aggregate`, twice | 11 |
| `stand.layers` | 10 |
| `stand.measure` | 2 |
| Small ops on columns | 3 |
| Outside the ops: ids, hashes and the cache, for 11 nodes with 40,000 rows | 42 to 45 |

- **What was gained:** `aggregate` reads each column once in the order of the ids and compares texts directly while there are few groups. That took both calls from 13.5 to 11.7 ms.
- **What would help,** best first:
  1. Books that nodes with the same rows share. 139 of the 236 ms are outside the ops. Stage 6b says what stands in the way. Nobody has tried it, but saving a quarter to a third of the 139 ms would reach the goal.
  2. Fewer nodes for each plant. π could be multiplied after the sums, which saves about 4 ms by estimate. This changes the text of the graph and its hash.
  3. One sorted order of the ids for the two calls of `aggregate` and for `stand.layers`, which saves about 3 ms by estimate.
- 2 and 3 together aren't enough for the goal, so the graph is as it was.

## Tests

| Test | What it checks | Time |
|---|---|---|
| `test_proc_aggregate` | Sums from the last to the first with a correction, the deviation from the differences of all pairs, by hand, 50,000 groups, large numbers, orders, depths, refusals | 0.7 s |
| `test_shape_stand` | Crown volumes against bodies that are cut at each height, stands calculated by hand, sizes from 0.01 to 100, 49 pairs of sizes and layers, what is kept, orders, depths, refusals | 3 s |
| `test_proc_stand_record` | S7 and S8 on 600 m, and a record of the hedge | 4 s |
| `test_proc_stand_record --large` | The same on 2 km, labelled `long` | 42 s |

- **S7:** each plant's crown is moved to its place with all its corners, and its volume is taken there. The sum is that of the layers, to 1 part in a million. The rest comes from faces whose corners are rounded to the grid, so they aren't quite flat and the two ways divide them differently.
- **S8:** the plants in reverse order give the same record to the last bit.
- The hashes of the plants and of all three tables are pinned for both tiles.
- Also run, without a failure: `test_proc_stand_graphs`, `test_proc_stand_masks`, `test_shape_all_ops`, `test_proc_kept_texts`, `test_dcc_proc_shapes` and the three checks of includes and symbols.

### Faults on purpose

| Fault | Found by |
|---|---|
| `aggregate` adds in the order of the rows | `test_proc_aggregate`, `test_proc_stand_record` |
| Deviation from the sum of the squares | `test_proc_aggregate` |
| Deviation divided by n − 1 | `test_proc_aggregate` |
| Groups in the order in which they come | `test_proc_aggregate` |
| The number 1 and the text "1" have the same draw key | `test_proc_aggregate` |
| Two columns with the same name aren't noticed | `test_proc_aggregate` |
| Squares that aren't finite give the deviation 0 | First by **nothing**. `test_proc_aggregate` has the case now |
| The mean isn't limited to the smallest and the largest number | **Nothing.** The correction seems to be enough alone, and the limit is only a safeguard |
| `stand.layers` adds in the order of the rows | `test_shape_stand`, `test_proc_stand_record` |
| Volumes grow with the square of the size | `test_shape_stand` |
| Heights count from the lowest point | `test_shape_stand` |
| The whole body counts as the crown | `test_shape_stand` |
| Kept numbers forget the class of the crown | `test_shape_stand` |
| The first layer of a plant is rounded up | `test_shape_stand` |
| One layer too many or too few after rounding (two faults) | `test_shape_stand` |
| Open crowns aren't refused | `test_shape_stand` |

## What wasn't checked

- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those. The pinned hashes show there whether the bits are equal.
- The rest of UberTopo's tests, among them `test_proc_stand_masks --large`, and forgedcc with this version.
- Rooms inside a crown with the second way of the tests. One box with a room is calculated by hand.
- The numbers without a source, against real stands.
