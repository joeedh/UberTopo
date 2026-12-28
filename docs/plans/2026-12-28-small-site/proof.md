# The proof and the tests

Part of [plan 9](../2026-12-28-small-site.md), draft 2.

## What was tried for draft 1

What the check of draft 1 ran, and the updates of a document's block, are in [pressure-test.md](pressure-test.md).

A copy of four source files (`run.cc`, `check.cc`, `placement.cc`, `assembly.cc`) with the changes, and the new ops, linked with the real library. Not committed. clang-cl, RelWithDebInfo.

**The site:** 200 × 200 m with heights every 2 m, a compound of 70 × 50 m, three buildings, 107 parts, six lamps, a road, a drive, 418 trees and 20 shrubs. The [graph](graph.md) runs without errors. `read_assembly` finds no fault in the 107 parts, nor in those of the lamps.

**Times** in ms, the median of five first runs and of 15 changes. "Mesh" is the time that `shape/` needs to make the drawn mesh again. It isn't the whole update of a block in a document, which is [below](#updates-of-a-documents-block).

| Change | Graph | Mesh | Ops run | Ops found | Bodies made by `body.finish` |
|---|---|---|---|---|---|
| First run | 192 | 34 to 53 | 557 | 17 | all |
| Gate opened further | 3.3 | 11.3 | 7 | 567 | 0 |
| Mast turned | 3.2 | 11.4 | 7 | 567 | 0 |
| A lamp moved | 3 | 11.8 | 5 | 569 | 0 |
| Another seed | 10 | 12.1 | 68 | 506 | 2 |
| A building wider, ground unchanged | 12.3 | 12.2 | 73 | 501 | 1 |
| A building moved, so other ground | 128.1 | 34.8 | 58 | 516 | 1, the drive |
| The road moved | 130.3 | 35 | 33 | 541 | 1, the drive |

- Of the 128 ms for a moved building, the road takes about 84 and the ground's body about 22. The building itself isn't made again.
- 300 lamps instead of 6: 5 ms for the graph, 0.6 ms of them for `assembly.place`, and 1,138 parts and plants altogether.

**Buildings from a table,** each of another width, without ground:

| Buildings | First run | Nothing changed | One more row | Another wall material |
|---|---|---|---|---|
| 3 | 16 ms | 0.7 ms | 4.8 ms | 7 ms |
| 30 | 137 ms | 4.2 ms | 9.4 ms | 79 ms |
| 100 | 540 ms | 18 ms | 25 ms | 328 ms |
| 300 | 2,422 ms | 61 ms | 77 ms | 1,522 ms |

- One more row leaves all other prototypes as they were, and runs 72 ops, as many as for one building.
- An unchanged building costs about 0.2 ms in each run. Above about 100 buildings that is noticeable while a slider is dragged.
- 30 rows with the same numbers and the same seed give one prototype.

**Old graphs:** the test of the kept texts passes with the changed evaluator and reader.

**Faults found, and what changed**

| Fault | Change |
|---|---|
| The drive was half buried on ground that falls to one side | `terrain.level_along` |
| The drive ended at another height than the road | The ground is levelled along the road's line first |
| Level places kept 5.7 m of level ground round them, so two places 15 m apart were refused on hills 1.4 times as high | Only samples that can touch the rectangle count. Now hills twice as high work too |
| A sheet of the fence can be seen from one side only in forgedcc | Known since plan 6. The fence is a thin closed body here |

**Pictures** (own small renderer, not forgedcc): `C:/dev/artifacts/plan9-wide_ubertopo_procedural_2026-12-28.png` and `plan9-gate_ubertopo_procedural_2026-12-28.png`.

## Updates of a document's block

Measured in the pressure test: the site as a document, one block for each of the five outputs, all shown. In ms, clang-cl, RelWithDebInfo. The time is that of `Generators::update`, without the time that forgedcc needs to draw.

| Change | Update | Of this, the graph | The mesh | Ops run |
|---|---|---|---|---|
| First update | 245 | 200 | 40 | 557 |
| Nothing changed | 0 | | | 0 |
| Gate opened further, or camera turned | 16 to 22 | 11 to 16 | 4 | 7 |
| Office moved by 0.5 m | 174 to 181 | 141 to 146 | 32 | 61 |
| Undo of that | 48 | 15 | 30 | 0 |

- With the changes of draft 2 (more masks, a bed that keeps places): 19 to 25 for the gate and 185 to 191 for the office.
- The numbers are the same when bodies are given to the host as copies.

## What the finished work has to show

| # | Check | How it finds a fault |
|---|---|---|
| F1 | Groups in groups: the site's parts have ids that are all different, also with two buildings of equal size | Compare all ids of a run |
| F2 | Each building has its own windows, and the same ones in every run | Equal sizes, different keys: different prototypes. The rows in another order: the same prototypes by key. Two rows **without** a key: different draw keys |
| F3 | A mapped group gives the same as separate group nodes | The same buildings from three plain group nodes with the numbers typed in. Compare the bodies' hashes. The draw keys are also equal when the group is nested deeper. With no rows, and with an op that fails after the group: an error, no crash |
| F4 | A changed row leaves the others alone | Prototype hashes and the number of ops run |
| F5 | An opened gate makes no body, and only the two leaves move | Number of `body.finish` runs, all frames before and after |
| F6 | The leaf turns about the hinge | The hinge's connectors of post and leaf meet at every angle from −100 to 100 degrees, also on a mirrored parent, and a corner of the leaf is where sine and cosine put it, within 2^-14 m |
| F7 | Faults in an assembly are found | Move a leaf after it was attached, change its value, set a value beyond the limit, make a loop of two and of three tables, with columns that are put in by hand. Each has to be reported with the right parts. A part that was on a joint and is fastened or placed anew has no joint any more |
| F8 | Copies are complete | Each copy compared with the original moved by hand, and with an original made in the copy's pose, to the last bit. Every ref inside a copy points into the same copy |
| F9 | Ground under buildings is level | 200 × 200 points under each: equal height to the last bit. Turned by many angles, spacings of 1, 2 and 5 m. **After the drive's bed,** also with a bed that passes 1 to 10 m from a wall: level, or an error that names the building |
| F10 | Nothing stands in anything else | Bodies of buildings, fence, lamps, gate and mast don't overlap. Allowed: the fence's posts in its sheet, parts at their connectors, and the drive in the ground |
| F10b | Plants keep clear | By numbers, with 16 seeds: no crown reaches a building, the drive, a lamp or the mast, seen from above, and no trunk the fence or the road. The distance to each is calculated from the drawn leaves |
| F11 | No part hangs in the air or is buried | The foot of each post and building against the **drawn** ground: no foot above it, and none deeper than 0.4 m plus 0.3 m |
| F12 | Fence and gate leave no gap | Distance from the last post to the gate post, from the leaves to each other when closed: 2 cm and 4 cm by design, and none above 5 cm |
| F13 | The same bits on all compilers | Hashes in `expected.txt`, as for the other graphs |
| F14 | Documents: the same result as the text, also after saving and loading | As for plan 8. With a `coll` linked to a `row`, and a `proto` to a `column`, also after undo. The conversions are never called |
| F15 | The kept texts still give their hashes | The existing test, after every stage |

- **Several sites** and not only one, for F1, F2 and F9 to F12: other seeds, 0, 1 and 12 buildings, hills twice as high, a compound turned by 30 degrees.
- **Road and drive** at several real places: 10 m nearer, 36 m further, turned by 4 and 7 degrees. Draft 1 moved them by 25, 50 and 75 cm only.
- **Random tests** for `terrain.level` and `terrain.level_along`: rectangles in random order give the same heights. No two neighbouring samples are steeper than the allowed slope, unless the ground was so before. Slopes from 0.05 to 2, on hills of 5 and 40 m, and lines with hairpins.
- **A new kept text,** `small-site-1`, with the new ops, `hedge` and `text_number.add`. It has at least 12 lamps and three buildings, because plan 8 missed two faults with too few rows.

## Measurements at the end

The table of times above again, with the whole update of the block in forgedcc, and the memory of all values. The limits are in [the plan](../2026-12-28-small-site.md#6-times-and-when-to-stop).
