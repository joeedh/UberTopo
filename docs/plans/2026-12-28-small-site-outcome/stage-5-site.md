# Stage 5: the whole site as a graph and as a document

Part of the [outcome of plan 9](../2026-12-28-small-site-outcome.md). Built on 2026-12-28. The graph is in [graph.md](../2026-12-28-small-site/graph.md).

## One question for the owner

**A road that is moved into the compound digs under the buildings, and nothing reports it.**

- This is one of the [stop conditions](../2026-12-28-small-site.md#6-times-and-when-to-stop): ground under a building isn't level, and no error says so. The brief asked for this case, so the stage went on after writing it down.
- `terrain.level` and `terrain.level_along` do what they should. Afterwards `corridor.fit` cuts the road's bank into the ground, and it knows nothing of the level places.
- It begins when the road moves 36 m or more to the north, so that it runs inside the fence. Then walls stand up to 0.47 m too deep, or hang up to 0.34 m above the ground.
- On all sites that proof.md names, the buildings stand exactly on the ground.
- **I recommend** the three inputs `keep`, `keep_widths` and `keep_depths` for `corridor.fit`, as `terrain.level_along` has them, with an error that names the building. That changes the inputs of a committed op, so it wasn't done here. Until then [the guide](../../design/procedural-level-ground.md#the-order-of-the-steps) warns of it.

## What was built

- **The site as a graph:** `small_site.graph.txt` with its values and its expected hashes. It has 3 buildings, a fence, a gate, 4 masts, 6 lamps and a drive, 128 parts in all, and also a road, 419 trees and 19 shrubs. The number of lamps, masts and buildings depends only on the tables.
- **Expected hashes** for the site and for `buildings`. All compilers have to give them (F13).
- **The site as a document** with six blocks: ground, compound, lamps, trees, shrubs and masts.
- **Checks** in `tests/support/site_checks.h`. They calculate from the drawn triangles and don't use the ops.

| Test | What it covers |
|---|---|
| `test_small_site` | The files, the hashes, and which ops run after a change |
| `test_small_site_checks` | F1, F9 to F12 on 18 sites, and parts that were moved on purpose |
| `test_dcc_proc_site` | F14, clicks, errors and undo in a document |

## A fault in an op of stage 2

`terrain.level_along` refused the guard's hut as not level. The hut stands on the level ground of the entrance, and its height from `ground.height` differed in the last bits. Now 1e-9 m is allowed. This has its own commit with a test, and no committed result changed.

## What the checks measured

The 18 sites: the site as in the file; three other seeds; 0, 1, 2 equal and 12 buildings; hills twice as high; the compound turned by 30 and by −30 degrees; the road 10 m nearer, 36 m further, and turned by 4 and 7 degrees; and the gate closed, wide open, and open to the outside. All pass.

| Check | Result |
|---|---|
| F9: ground under buildings | Exactly level |
| F10: parts in each other | None |
| F10b: plants, with 16 seeds | 6,439 plants. The nearest crown is 0.15 m from a part, the nearest trunk 2.98 m |
| F10b: six dense woods that grow into the compound | 2,752 trees, all clear |
| F11: how deep feet are in the ground | Buildings 0.00 m, masts 0.29 to 0.47 m, lamps 0.37 to 0.41 m, fence posts 0.35 to 0.44 m, trees 0.04 to 0.52 m, shrubs 0.03 to 0.28 m |
| F12: gaps at the gate | 2 cm at the posts, 4 cm between the closed leaves |
| The drive above the ground | 0.01 to 0.16 m |
| The fence's lower edge | From 0.04 m in the ground to 0.20 m above it |
| The gate's leaves | At least 0.147 m above the ground |
| From the drive's end to the road | −0.03 to 0.78 m, with a step of at most 0.18 m |

**In a document** a click on a leaf of the gate, on a copied lamp and on a posed camera gives the right part. `copy_of` leads from the lamp and the camera to the row of its copy.

**Seen in a picture and not found by a check:** a strip of grass, 0.5 to 0.7 m wide, between the drive's end and the road. The plan accepts such a gap. I tried a longer drive, but then the ground comes through it on steep hills. So the drive stayed as it was, and a new check allows at most 0.9 m.

## What a change makes again

| Change | Ops run | Bodies made |
|---|---|---|
| Nothing | 0 of 607 | 0 |
| Gate opened | 4 | 0 |
| One camera turned | 7 | 0 |
| One mast moved | 13 | 0 |
| One more lamp | 6 | 0 |
| Office moved | 86 | 0 |
| Office removed | 93 | 0 |
| Store wider | 127 | 2: the store, and the fence, whose ground changes |
| One more building | 160 | 1 |

"Bodies" doesn't count the ground. No other building changes in any of these cases.

## Times

RelWithDebInfo, clang-cl. Other programs ran on the machine too. No limit is exceeded, and all goals are met.

| | Prototype | Now | Goal | Stop above |
|---|---|---|---|---|
| First run of the graph | 192 ms | 185 ms | 300 ms | 600 ms |
| Gate or mast moved, graph | 3 ms | 2.6 to 2.9 ms | 10 ms | 30 ms |
| Gate or mast moved, whole update of the document | 16 to 25 ms | 19 to 22 ms | 40 ms | 100 ms |
| A building moved, graph | 128 ms | 116 ms | 200 ms | 400 ms |
| A building moved, whole update of the document | 174 to 191 ms | 163 ms | 250 ms | 500 ms |
| First update of the document | 245 ms | 232 ms | – | – |
| Undo in the document | 48 ms | 23 to 25 ms | – | – |
| One more building beside 30 others | 9 ms | 9 ms | 15 ms | 40 ms |
| 30 buildings, first run | 137 ms | 138 ms | 200 ms | 400 ms |
| 100 buildings, nothing changed | 18 ms | 18 ms | 25 ms | 50 ms |
| 300 lamps, the op alone | 0.6 ms | 0.5 ms | 5 ms | 20 ms |
| 300 masts with poses, the op alone | 1.8 ms | 1.3 ms | 5 ms | 20 ms |

- **Where the first run goes:** `corridor.fit` 44 ms, `corridor.place` 41 ms, `terrain.body` 21 ms, `body.finish` 19 ms.
- **Where a small update of the document goes:** about 15 ms are six runs of the graph, one for each block, although almost nothing changed.
- **Memory of all values:** 8.3 MB.
- To repeat it: `test_small_site --times`, `test_proc_buildings --times` and `test_dcc_proc_site --times`.

## Likely mistakes, and what the user sees

In a document an error empties all six blocks, and each block shows the message.

**Nothing is reported,** and only the checks of the tests find it:

| Mistake | What happens |
|---|---|
| A building on the fence, or in the gate and the drive | They stand in each other |
| A mast in the drive, or a lamp in a building | They stand in each other |
| The road through the compound | [The question above](#one-question-for-the-owner) |
| An empty table of places | No level ground at the gate. Its leaves touch the ground and the drive |
| Only one gate post | A gate with one leaf |

**An error is reported:**

| Mistake | The message, shortened | Does it name what to change? |
|---|---|---|
| Two buildings in or right beside each other, at different heights | `the places "store" and "office" need the same ground, but at different heights: 109.73 m and 110.3 m. No slope would do` | Yes |
| A building outside, in the drive | The same with `"store" and "entrance"` | Yes |
| Twelve buildings on hills twice as high, too close | `the places "b10" and "b5" are too close together for a slope of 0.5 … A slope of 0.55 would do` | Yes |
| Gate at 120 degrees | `its joint "left" has the value 120, but -100 to 100 degrees are allowed` | Yes |
| Camera at 95 degrees | `in the copy "north_east" the joint "tilt" has the value 95, but -30 to 80 degrees are allowed` | Yes |
| Hills six times as high | `the ground is too steep to follow: the grade is 39.1% at the distance 292.77 m, and can't be more than 25%` | The place on the road, yes. That the hills are the cause, no |
| Two places with one name | `entries 0 and 1 have the key "office"` | Yes |
| A building without a width | `the place "store" has the width 0, but it has to be more than 0` | Yes |
| A gate post with another name | `row 1 has the text "east", which has no number` | Yes |
| A building outside the ground | `row 1 (id …) is at x 300 and y 26 m, outside the samples of the terrain` | **Only by its row and id,** not by its name "store" |

- **I recommend** that `ground.height` names the key of the row, as `terrain.level` does. It is a small change of one message.
- An op that reports parts in each other would find the first two rows of the upper table. That is a plan of its own.

## What differs from the plan

[graph.md](../2026-12-28-small-site/graph.md#what-changed-since-draft-2) lists every change of the graph. The important ones:

| Plan | Built | Why |
|---|---|---|
| One camera mast | Four near the corners, copied with `assembly.place`, each with its own pan and tilt | The owner's answer (PD-042) |
| The drive's body follows the line that made its bed | It follows the final ground | The ground came through the drive |
| Hinge 12 cm from the middle of the post | 14 cm | An opened leaf stood in its post |
| The compound turned by 30 degrees | Turned by 30 and by −30 degrees. The drive's end is typed in for both | A turned compound is made by turning the numbers of its lists |

## Faults put in on purpose

Each was taken out again.

| Fault | Found by |
|---|---|
| A part moved for each of F1, F10, F10b, F11, F12 and the drive's end | The check it belongs to. This stays in the test |
| Hinge at 12 cm, as in the plan | F10 |
| Drive only 2 cm above the ground, or with a point for each 10 m | The drive's height |
| Fence with a point for each 25 m | The fence's height |
| Trees too near to the drive, the road, the masts, the fence | F10b |
| Shrubs without the masks for lamps or masts | F10b |
| Trees too near to buildings | At first nothing, because the wood keeps away from the compound. The dense woods were added, and they find it |
| Trees without the mask for lamps | **Nothing.** A lamp is thin, and no tree of these woods hits one. The same check finds it for shrubs |
| No tolerance in `terrain.level_along`, or a large one | `test_ground_level_along` |
| `copy_of` leads to another copy | `test_dcc_proc_site` |

## What wasn't checked

- **Tests that ran:** the three above, `test_proc_buildings`, `test_ground_level`, `test_ground_level_along`, `test_ground_level_proof`, `test_dcc_proc_rows`, `test_dcc_proc_stand`, `test_dcc_proc_poses`, `test_dcc_proc_ground` and `test_proc_kept_texts`. All with clang-cl in RelWithDebInfo.
- **Not run here:** all other tests, Debug, the sanitizers and other compilers. CI has them, and its result wasn't looked at. So nobody has seen yet whether gcc and MSVC give the new hashes.
- **Drawing in forgedcc** belongs to stage 6, and the kept text to stage 7.

## Pictures

In `C:/dev/artifacts/`, drawn with a small renderer of this stage and not with forgedcc. Each is called `plan9-NAME_ubertopo_procedural_2026-12-28.png`, with these names: `site-above`, `site-angle`, `site-gate`, `site-drive-end`, `site-twelve` (12 buildings) and `site-hills` (hills twice as high). Nothing hangs, is buried or stands in something else.
