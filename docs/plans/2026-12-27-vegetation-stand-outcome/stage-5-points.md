# Plan 8, stage 5: points and randomness

## Result

- The seven ops `sample.lattice`, `profile.area`, `field.noise`, `random.value`, `random.turn`, `column.by_text` and `column.join_text` are built, with the list type `text_number` and its op `text_number.add`.
- With 444,000 points each op takes 16 to 110 ms, and `sample.lattice` about 310 ms. The number of corners of the area hardly matters.
- Size, turn and species have nothing to do with each other, also with the same seed.
- Both graphs are shorter, and in `stand` the masks now come before the placing. Another shape of a plant runs no mask again.
- No committed hash, id, draw key or kept text changed. `all_ops.txt` has nine new lines and no changed one. The two graphs of this plan have new hashes in their values files.

## What is built

| File, in `source/ubertopo/` | What it has |
|---|---|
| `proc/nodes/scatter/noise.cc` | `field.noise` |
| `proc/nodes/scatter/random_rows.cc` | `random.value`, `random.turn` |
| `proc/nodes/columns/text_ops.*` | `column.by_text`, `column.join_text`, `text_number` |
| `proc/nodes/place/frame.*` | `level_turn()`: a frame from half the angle, without building a matrix first |
| `shape/scatter/scatter_ops.*` | `sample.lattice`, `profile.area` |
| `shape/scatter/area_rows.*` | Which points of a row of cells are inside an outline |
| `tests/test_proc_scatter.cc`, `tests/test_shape_lattice.cc` | New tests, 2.5 s and 2 s. `--spread` prints the table of the noise, `--times` the times |

## How the ops work

- **The grid of `sample.lattice`** has a corner at the origin. The area only decides which points are given, so another area leaves the others as they are, to the last bit.
- **Inside or not:** a side of the outline is compared only with points in cells that it may pass. Everywhere else it is counted once for the whole row of cells. The comparison is exact, and a point on a side counts as inside.
- **The noise** has 32 directions, and none of them lies along an axis or a diagonal. Each octave has a shift of its own. Without it, all octaves would be 0 at the corners of the first one's cells.
- **Streams:** `random.pick`, `random.value`, `random.turn` and the lattice each have their own. With the same seed and the same name they still give independent numbers.

## How the noise is spread

Share of the ground above a limit, in percent. 1,048,576 points from 16 seeds, size 60 m.

| Octaves | −0.6 | −0.5 | −0.4 | −0.3 | −0.2 | −0.1 | 0 | 0.1 | 0.2 | 0.3 | 0.4 | 0.5 | 0.6 | Least | Most |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 100 | 99.6 | 96.8 | 91.0 | 81.5 | 66.5 | 50.0 | 33.6 | 18.5 | 9.0 | 3.2 | 0.4 | 0 | −0.70 | 0.69 |
| 2 | 99.6 | 98.3 | 95.0 | 88.8 | 78.8 | 65.5 | 50.0 | 34.6 | 21.2 | 11.2 | 4.9 | 1.7 | 0.4 | −0.88 | 0.92 |
| 3 | 99.5 | 98.0 | 94.6 | 88.2 | 78.3 | 65.1 | 50.0 | 34.9 | 21.7 | 11.7 | 5.4 | 1.9 | 0.5 | −0.92 | 0.94 |
| 4 | 99.4 | 98.0 | 94.5 | 88.1 | 78.2 | 65.1 | 50.0 | 35.0 | 21.8 | 11.9 | 5.5 | 2.0 | 0.6 | −0.92 | 0.94 |
| 5 | 99.4 | 98.0 | 94.5 | 88.1 | 78.2 | 65.0 | 50.1 | 35.0 | 21.8 | 11.9 | 5.5 | 2.0 | 0.6 | −0.92 | 0.94 |

- **The stand's limit of −0.2** with 3 octaves keeps 78% of the ground.
- **Further octaves** change the edges of the patches and hardly their area.
- **On one small tile** the share can be different: with a size of 60 m, a tile of 600 m has only about 100 hills.
- **Half of all values** lie between about −0.155 and 0.155. The plan's prototype had ±0.12, with other directions.

## The graphs

| Definition | Nodes before | Nodes now |
|---|---|---|
| `stand`: `shapes` | 8 | 3 |
| `stand`: `placing` | 11 | 8 |
| `stand` together | 113 | 105 |
| `hedge` together | 41 | 38 |

- **The order in `stand`** is now seedlings, masks, placing, record. The noise and the queries read the rows from `prune.spacing`, which have no prototype and no height. The filter is the last node of the masks.
- **The ids fit,** because the flags and the filter use the same rows. `place.at` makes new ids afterwards, from those of the rows that are left. So a plant keeps its id when others come or go.
- **The prototype is set last,** after the height and the turn.
- **One thing is lost:** the weights of the three shapes are now the same for all species. A graph that needs others can go back to a pick for each species.

**What runs again** in `stand`:

| Change | Runs | Doesn't run |
|---|---|---|
| A mask, such as the noise's limit | Its comparison, `logic`, `filter`, all of `placing`, the record | The lattice, the spacing, the noise and the other queries, the plants' bodies |
| A shape of a plant | Its body and prototype, the table of prototypes, `column.lookup`, `attr.set`, `place.at`, the record | The lattice, the spacing, all masks, heights and turns |
| The road | The road and the ground with it, `corridor.clearance`, its comparison, `logic`. If a flag changes, also `filter`, `placing` and the record | The lattice, the spacing, the noise and the other queries |

- `test_proc_stand_graphs` checks the first two rows, without the record and with only the noise as a mask, since the other ops aren't built. **The row for the road is read from the graph and not run.** That is check S3 in stage 9.

## Times

Release, clang-cl, 444,000 rows, medians in the op itself, in ms.

| Op | Time | Plan, section 3 |
|---|---|---|
| `sample.lattice`, area with 4 corners | 308 | – |
| The same, 304 corners | 305 | – |
| The same, a comb with 4,095 corners | 319 | – |
| The same, 4,000,000 cells | 2,865 | – |
| `field.noise`, 1, 3 and 5 octaves | 16, 36 to 42, 64 | 69 for 3 octaves |
| `random.value` | 19 | – |
| `random.turn` | 104 | – |
| `random.pick`, for comparison | 37 | 43 for a run with it |
| `column.by_text` | 23 | – |
| `column.join_text` | 50 | – |

- **Of the 308 ms** about 140 go into the points and their draw keys, 108 into ids and rows, and 65 into the table. The test whether a point is inside doesn't show.
- **`profile.area`** adds up the corners once and wasn't measured.

## Pictures

In `C:/dev/artifacts`, 600 m × 600 m from above: `plan8-lattice`, `plan8-noise` and `plan8-points-left`, each with `_ubertopo_procedural_2026-12-28.png` after it.

- **The points** show no stripes and no grid. Some lie very close together and there are small gaps, since each point can be anywhere in its cell. `prune.spacing` takes the close ones away.
- **The noise** shows no stripes. With one octave some long hills lie along an axis or a diagonal, as usual for this kind of noise. With four octaves it is hard to see.
- **The points that are left** form patches with rough edges: 79% above −0.2, and 35% above 0.1.

## What differs from the plan

| Difference | Why |
|---|---|
| `random.turn` and `column.join_text` | Decided after stage 2. `random.direction` isn't built |
| `sample.lattice` has an upper limit for the spacing, the largest coordinate | A larger cell can't have its point in any area |
| `field.noise` refuses a size below 0.01 m, more than 16 octaves, and points beyond 2^51 cells | At size 0 there is no noise, and that far out a number has no digits left for the place in a cell |
| The noise divides x and y by the size once for each point | A multiplication with the inverse would round twice |
| `proc/` links litestl's `detmath` | `random.turn` needs a sine and a cosine |

## Tests

- **Lattice:** the cell, id and draw key of each point, negative cells, equal points in another area, other seeds and spacings. Random areas with holes, up to 60,000 km from the origin, compared with a simple test of each point. Points exactly on a side, on a corner, on the side of a hole and on a slanted side, and the next number beyond it.
- **Noise:** 0 at the corners of its cells for one octave, the slope and the bend across the edges of cells, both directions alike, the spread, large coordinates.
- **Random numbers:** the spread, the directions of the turns, and the correlation of size, turn and species in all pairs. For the lattice also that of x and y in the cell, and of the places with two seeds.
- **All ops except `profile.area`:** no rows, one row, twice in one graph, and in groups at two depths.
- **Pinned hashes** for the lattice with the area, the noise, the values and the turns. The two ops on texts are compared with written results.
- **NaN:** a column can't have one. The op that would make it fails, and the new ops never see it. An input that isn't a number is refused too.
- **Ran and passed,** Release with clang-cl, under 2 minutes together: `test_proc_` `scatter`, `stand_graphs`, `frames`, `turn`, `random`, `column_choice`, `kept_texts`; `test_shape_` `lattice`, `all_ops`, `profile`; `test_dcc_proc_kit`.

## Faults put in on purpose

Each was taken out again.

| Fault | Found by |
|---|---|
| The lattice's draw key leaves out the spacing | `test_shape_lattice` |
| Its ids count from the area's corner instead of the world's | `test_shape_lattice` |
| Its places don't depend on the seed | `test_shape_lattice` |
| A point on a side is outside | `test_shape_lattice` |
| A corner is counted for both of its sides | `test_shape_lattice` |
| A side is dropped two cells too early | `test_shape_lattice` |
| `profile.area` calculates from the origin instead of the first corner | `test_shape_lattice`, far from the origin |
| The noise's octaves have no shift | `test_proc_scatter` |
| It rounds towards 0 instead of down | `test_proc_scatter` |
| It uses only 4 of its 32 directions | `test_proc_scatter` |
| `random.turn` uses the stream of `random.value` | `test_proc_scatter`, by the correlation |
| `random.value` uses the stream of `random.pick` | `test_proc_scatter`, by the correlation |
| `random.value` gives `to` itself after rounding | `test_proc_scatter` |
| The turns leave out a part of the circle | `test_proc_scatter` |
| `column.by_text` gives 0 for an unknown text, or sorts the wrong way | `test_proc_scatter` |
| `column.join_text` joins by position instead of by id | `test_proc_scatter` |
| All octaves have the same key, or the turn's angle is doubled | Only the pinned hashes. The results are still evenly spread |
| The lattice doesn't look at the extra row of cells above the area | **Nothing.** See below |

## What wasn't checked

- **The extra cells round the area** are there for a point that is rounded onto the far edge of its cell, exactly where the area begins. Far from the origin that happens for about one point in ten million. No test has such a point.
- The whole stand: `prune.spacing` and three of the masks aren't built, so its number of plants isn't known yet.
- Debug builds, gcc and cl, Linux and the sanitizers. Only CI runs those. The three slowest tests are on the list `ut_san_slow`, without a measured time.
- The rest of UberTopo's tests wasn't run.
