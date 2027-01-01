# Bridges, stage 4: culverts and the example

- **Status:** built on the branch `procedural/bridges-culvert` on 2026-12-31. The permanent tests are compiled, but **not run yet**, as the owner asked. The numbers here come from throwaway programs that run graphs with the real ops. A [kept document](#the-kept-document-is-missing) is missing.
- **Plan:** [2026-12-31-bridges.md](../2026-12-31-bridges.md), "Culverts". **Guide:** [procedural-culverts.md](../../design/procedural-culverts.md). **Before it:** the [pressure test](pressure-test-culvert.md) of a first prototype.

## What was built

- **`corridor.culvert`** closes a gap above the water: lanes, slopes, a flat roof and two head walls.
- **The example `bridge_and_culvert`:** one road with a beam bridge over a river and a culvert for a brook.
- **Tests and a guide.**

| Files in `source/ubertopo/gen/road/bridge/` | What |
|---|---|
| `head_wall.*` | Where a head wall stands, how high and thick it is, and what is refused |
| `culvert_op.cc` | The op |
| `bridge_gaps.*`, `bridge_ops.*` | What culverts share with bridges, and the inputs and outputs |

## The level head wall

The owner wanted a level wall, slightly higher than the slope behind it. **It works,** so the wall with a sloping edge isn't needed.

1. **The back** is a straight line in plan, through the two points at the ends of the gap where the slope has the same height: `wall_height` above the roof.
2. **It moves towards the road** until there is enough earth behind it everywhere, and then away from the road if it is closer than 5 cm to the lanes.
3. **The top** is level, 10 cm above the highest place of the slope behind it.
4. **The thickness** is 30 cm, or down to 10 cm where there isn't enough earth at the front corners.

- **The wall is slightly turned from the road** because its two ends are at the same height of the slope. A wall parallel to the road would stand higher above the slope at one end.
- **Pictures** are in the artifact viewer, as `culvert_level_wall_outside`, `_cut` and `_hilly`, and `example_bridge_and_culvert_whole`, `_bridge` and `_culvert`. A simple program drew them, and not forgedcc.

## What differs from the plan

| Plan | Built | Why |
|---|---|---|
| No `most_width` in the list of ops | An input, 12 m by default | The owner's answer of 2027-01-01 |
| The head wall stands where the slope is `wall_height` above the roof | The same, but the wall is level and turned a little | See above |
| `room` is the free height plus `wall_height` plus 5 cm, or more | The same is the least, and the guide advises 0.3 m more | The slope falls from the lanes to the wall, and with the least number 8 of 55 roads were too low |
| A road too low is refused | So is one that bends too much for a straight wall | |
| `water.crossings` and `curve.raise` run twice for a bridge and a culvert | The same | Joining two tables from the first line was tried too, and is wrong, see below |

## What was measured

### The final code

1,100 random roads of 11 kinds: winding and slanted rivers, two rivers, hills, wide roads, rivers near the edge of the tile, and odd sizes. Each ran twice, with and without the limit of 12 m, always with the full check.

| | With 12 m | Without a limit |
|---|---|---|
| Roads made | 401 | 1,056 |
| Refused for their width | 661 (60%) | – |
| Refused as too low by `corridor.culvert` | 3 | 6 |
| Refused by other ops | 35 | 35 |
| Refused by `body.finish` | 0 | 3, see "Known faults" |
| Culverts | 578 | 1,351 |
| **Wrong** | **0** | **2,** both more than 15 m wide, which stick out up to 7 cm inside the dam |
| Step between lanes | 0.7 mm at most | 0.8 mm |
| Step between slopes | 3.1 mm at most | 3.1 mm |
| Slit between culvert and dam | 5.6 mm deep at most | 7.8 mm |
| Top from the road's surface | 6.9 mm at most, 90% below 0.1 mm | 8.3 mm |
| Free height | At most 0.6 mm less than asked for | The same |
| Open area above the water | 1.1 m² at least, usually 5 m² | 1.0 m² at least |
| Head wall from the lanes | 6 cm at least | 5 cm |
| Head wall above the slope behind it | 10 cm at least, usually up to 23 cm, 54 cm at most | 7.7 m at most, 31 of 2,702 walls over 1 m |
| Head wall turned from the road | Usually 1.8 degrees, 20 at most | 24 at most |
| Ground through a slope | 9 culverts, 16 cm at most | 103 culverts, 1.3 m at most |
| Ground through the lanes | Never, at least 30 cm below | The same |
| Faces | Usually 184 | Usually 257 |

- **Of the 1,351 culverts, 721 are wider than 12 m,** which is 53%. The width is usually 12.5 m.
- **The same numbers from 1,100 other roads,** with the code from just before the last change: 629 refused (57%), 603 culverts, 5 with ground through a slope, by 6 cm at most.
- **Together:** 59% of the roads are refused for their width. Ground comes through a slope in 14 of 1,181 culverts of up to 12 m, which is 1.2%.
- **These rivers are harder than most.** Many cross at a slant or wind under the road.

### Other cases

- **About 440 roads in eight odd groups:** margins of 0 and 3 m, ground that is tilted across, a road up to 9 m higher, bends of 15 m to 40 m, rivers three times as wide, the lowest possible road, and lakes. Nothing was wrong after the repairs.
- **A bridge and a culvert in one road:**

  | How the gaps are found | Roads made | Dam in the water | Roof too close to the water |
  |---|---|---|---|
  | The second time on the raised line | 120 | 0 | 0 |
  | Two tables from the first line, joined | 120 | 12 | 3 |

- **River moved and water raised** in 42 places: all followed, and faces kept their ids.
- **The river and its bed** aren't inputs of the op. Ground and water are the same as with an open gap, and no side wall stood in the water.
- **The same result** on a second run and with 1 or 3 threads, for 88 roads. The example is the same with 1, 3, 7 and 16.
- **Times:**

  | Step | Usually | 90% | Slowest |
  |---|---|---|---|
  | `corridor.culvert` | 0.9 ms | 3.4 ms | 9.1 ms |
  | `body.finish` with the full check | 7 ms | 13.5 ms | 51 ms |

- **`corridor.deck` and `corridor.edge`** give the same hashes as before the change of `bridge_gaps`, on 205 roads.

### In a document

A program with the product's two kits in a strict coredcc runtime made the example as a document, with the block for its heights. It was saved without notes, loaded in a new runtime and translated back: the texts of graph and values are the same as the files. It ran with the expected hashes, and a second save gave the same bytes.

## The example

The graph is `source/ubertopo/tests/data/proc/bridge_and_culvert.graph.txt`, with `.values.txt` and `.expected.txt` beside it. `lake_and_river` stays as it is.

- **The tile** is 180 m x 90 m with samples 2.5 m apart. The heights are in the text of the values, as there are only 3,645.

  | Output | What | At the values of the file |
  |---|---|---|
  | `tile` | The ground with the road | 91 faces, 6,306 triangles |
  | `water` | Both rivers as one body | 167 faces, 23,326 triangles |
  | `culvert` | One culvert | 135 faces, 328 triangles |
  | `bridge` | An assembly: deck, piers, and a bar and posts for each side | 1 pier, 9 posts for each side |
  | `crossings` | The gaps: `river` and `river B` | 73.25 m to 91.25 m, and 168.75 m to 174.75 m |

- **Railings** have a group for each side, which gets its two lines from `corridor.edge` in the root. So all posts share one prototype. [The guide for bridges](../../design/procedural-bridges.md) had described this way without a run.
- **All four bodies** pass the full check. The steepest place of the road has 4.4%.
- **Time:** 90 ms to 134 ms for the first run, and about 0.4 s with the full checks.

| Changed input | Result |
|---|---|
| Free height 1.4 m with `room` 2.1 | The road goes up by 0.60 m |
| Free height 1.4 m alone | Refused: the road has to be 0.26 m higher |
| `wall_height` 0.6 | Works |
| Brook moved 15 m west, or beside the river | Works. Its culvert is 5.75 m and 7.75 m wide |
| Brook at a slant | 11 m wide. A stronger slant needs 13.75 m and is refused, and works with `most_width` 14 |
| Bed of the brook 9 m, 12 m | 10.75 m wide. The second needs 13.5 m and is refused |
| Road moved, or 2 m above the ground | Works |

## Tests

All are compiled, and **none was run**. Their numbers come from throwaway programs that made the same graphs.

- **`test_road_culvert`** is new, in `ut_tests_road`: a straight road that can be worked out by hand, a bend, which gaps are closed, ids, and the messages.
- **`test_proc_bridge_and_culvert`** is new, in `ut_tests_proof`: texts and hashes with 1, 3 and 16 threads, the full check of the bodies, heights of bed, water and road in both gaps, three sets of other values and two that are refused.
- **`test_proc_kept_texts`** has a row for `bridge-and-culvert-1`, whose files in `tests/data/proc/kept/` are those of the example.
- **`all_ops.txt`** has a line for the op. A throwaway program compared it with the table of ops.

### The kept document is missing

A document is made by the test program itself, which may not run at present. To add it:

1. Add the row `{"bridge-and-culvert-1", "", "", true}` to `kKept` in `source/ubertopo/tests/dcc/test_dcc_proc_generated_kept.cc`.
2. Build it and run `test_dcc_proc_generated_kept --write FOLDER`, with a folder outside the repository.
3. Copy only `bridge-and-culvert-1.document` and `bridge-and-culvert-1.expected.txt` to `source/ubertopo/tests/data/proc/kept/documents/`.
4. Run it with `--describe`, and put the two hashes that it prints into the row.

The document for `lake-and-river-1` is [missing too](../2026-12-30-water/stage-4-example.md#the-kept-document-is-missing), and both can be made in one go.

## Known faults

- **Very wide culverts:** on uneven ground a head wall can cross a slope, and then `body.finish` refuses the body, if it has `check: full`. That was 4 of 2,200 roads without the limit, and none with 12 m.
- **Ground through a slope,** as in the table above.
- **Earlier stages:** no new fault was found in them.

## What was not checked

- The permanent tests, with their new cases.
- Anything drawn by forgedcc, such as a cut view through a tunnel.
- Compilers other than clang-cl on Windows.
- Real elevation data, and tiles of 2 km.

## What stage 5 can use

- **`kept/bridge-and-culvert-1.*`** has everything in its text, also the heights.
- **Materials:** `grass`, `earth`, `asphalt`, `gravel`, `concrete`, `steel` and `water`.
- **`bridge` is an assembly,** and the other outputs but `crossings` are tables of placements.
- **The water goes through the tunnel,** so a picture from the side shows it there. It has no contact with the culvert.
