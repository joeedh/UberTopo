# Procedural plan 9, a small fenced site: outcome

- **Status:** all seven stages and the extra stage 5b are built (2026-12-28), on the branch `procedural/small-site`. It isn't merged yet.
- The plan is [2026-12-28-small-site.md](2026-12-28-small-site.md). To make a site, read the [guide](../design/procedural-sites.md).

## What a user can do now

One graph makes a fenced compound on hilly ground: buildings, a fence, a gate that opens, camera masts, lamps, a drive, a road and a wood that keeps clear of all of it.

- **Make many different buildings from one table.** Each row has a place, a size and a number of storeys. One more row is one more building, and the others stay as they are.
- **Open the gate with one number, and turn each camera by itself.** Values outside the limits are an error. No body is made again.
- **Put a lamp or a mast together once and copy it** to every row of a table, each copy with its own pose.
- **Get level ground under buildings and the drive,** and a fence that follows the ground.
- **Get an error if the road digs into a building's ground.** It names the building and says how far the road has to move.
- **Do all of this in a document,** with undo, clicks and saving. forgedcc draws, picks and cuts the site without any change in its C++.

The new ops are `row.number`, `row.seed`, `place.points`, `place.joint`, `assembly.place`, `terrain.level`, `terrain.level_along`, `ground.drape` and `corridor.keep_clear`, with `place_point.add` and `pose.add` for lists that are made inside a group. A group with an input of the type `row` runs once for each row of a table.

## Times

RelWithDebInfo, clang-cl, 16 threads. All goals are met.

| | Measured | Goal | Stop above |
|---|---|---|---|
| The whole site, first run | 185 ms | 300 ms | 600 ms |
| Gate or mast moved, graph | 2.6 to 2.9 ms | 10 ms | 30 ms |
| Gate or mast moved, whole update of the document | 19 to 22 ms | 40 ms | 100 ms |
| A building moved, graph | 116 ms | 200 ms | 400 ms |
| A building moved, whole update of the document | 163 ms | 250 ms | 500 ms |
| 30 buildings, first run | 138 ms | 200 ms | 400 ms |
| One more building beside 30 others | 9 ms | 15 ms | 40 ms |
| 100 different buildings, nothing changed | 18 ms | 25 ms | 50 ms |
| 300 masts with their own poses, the op alone | 1.3 ms | 5 ms | 20 ms |

- **In forgedcc** an opened gate takes 24 to 28 ms to update, and the next frame 28 to 69 ms ([more](2026-12-28-small-site-outcome/stage-6-forgedcc.md#times)).
- **The plan has no limits for the ground's ops.** On ground of 2 km with samples 5 m apart, `terrain.level` takes 3 to 49 ms, `terrain.level_along` 25 to 52 ms ([more](2026-12-28-small-site-outcome/stage-2-ground.md#times)) and `corridor.keep_clear` 17 ms for 100 places.

## What differs from the plan

| Plan | Built | Stage |
|---|---|---|
| An error names the row in its text | The row is also a field of the error, in `proc/` and in documents, so a user interface can show it | 1 |
| The building's group gives a prototype | It also gives the frame that the body was made in, because a building that is deeper than wide has its long side along x | 1 |
| Two places that are too close always get an error with a slope that would do | If both need the same sample of the ground, no slope would do, and the error says so | 2 |
| A line has the height of a kept place where they touch | It can differ by up to 0.1 m, and the kept place wins | 2 |
| Nothing about it | A kept place has to be level already | 2 |
| Nothing about it | The number columns of `place.joint` take whole numbers too, unlike `offsets` of `place.mate` | 3 |
| Wires between posed parts can be made after `assembly.place` | They can't, because no op gives a table back out of an assembly ([more](2026-12-28-small-site-outcome/stage-4-copies.md#doubts)) | 4 |
| One camera mast | Four near the corners, each with its own pan and tilt | 5 |
| The drive's body follows the line that made its bed | It follows the final ground, because the ground came through the drive | 5 |
| Nothing reports a road that digs under a building | A new op, `corridor.keep_clear`, does (PD-043). It has an input `distance` too, because the ground that is drawn right beside a road can differ from the level by a few centimetres | 5b |
| One kept text | Three: the site, a graph for what the site doesn't use, and the hedge of plan 8 | 7 |

## What was tested

- **What stands where:** on 18 sites with other seeds, hills, angles and numbers of buildings, no part hangs, is buried or stands in another ([stage 5](2026-12-28-small-site-outcome/stage-5-site.md#what-the-checks-measured)).
- **In forgedcc:** the gate, the cameras, clicks, cuts, undo and mistakes, checked in the pixels ([stage 6](2026-12-28-small-site-outcome/stage-6-forgedcc.md)).
- **Old graphs:** no committed hash, id, draw key, kept text or line of an existing op changed.
- **Faults on purpose:** each stage put faults into its code. Its file says which test found each, and which weren't found.
- **CI:** all 11 configurations pass, on Linux and Windows, with clang, gcc and MSVC, also with the address, undefined and thread sanitizers. All compilers give the same hashes for the site. The full tier, with the slow tests, passed on all 11 too (commit `bf6c046`).

## What is open

The [tasklist](procedural-tasklist.md#from-plan-9) has these points. Which of them comes first is the owner's decision.

| Point | What it means for a user |
|---|---|
| One mistake empties the whole site | The message is good, but the picture is empty until the mistake is gone. A failed graph could keep showing its last good output |
| Parts that stand in each other aren't reported | A building on the fence or a lamp in the drive is only seen in a picture |
| No op gives a table back out of an assembly | No wires between copied masts |
| A clicked part doesn't name its row. **Built** since, by [a plan of its own](2026-12-29-clicked-rows.md) | A script can't get from a clicked lamp to its row in the table, only to its place |
| The drive and the road aren't joined | A strip of grass of 0.5 to 0.7 m is left between them. **Built later** by a [plan of its own](2026-12-30-drive-joins-road.md) |
| Each run looks at all rows | With 300 buildings a run takes 64 ms, also if nothing changed |

**After the merge,** forgedcc's pin has to move from the commit `5a1c3e7` of this branch to UberTopo's master.

## The stages

| Stage | What | File |
|---|---|---|
| 1 | Buildings from a table | [stage-1-rows.md](2026-12-28-small-site-outcome/stage-1-rows.md) |
| 2 | Level ground, and lines on the ground | [stage-2-ground.md](2026-12-28-small-site-outcome/stage-2-ground.md) |
| 3 | Joints: parts that turn or slide | [stage-3-joints.md](2026-12-28-small-site-outcome/stage-3-joints.md) |
| 4 | Copies of an assembly, each with its own pose | [stage-4-copies.md](2026-12-28-small-site-outcome/stage-4-copies.md) |
| 5 | The whole site as a graph and as a document | [stage-5-site.md](2026-12-28-small-site-outcome/stage-5-site.md) |
| 5b | A road that digs into level ground is an error | [stage-5b-roads.md](2026-12-28-small-site-outcome/stage-5b-roads.md) |
| 6 | The site in forgedcc | [stage-6-forgedcc.md](2026-12-28-small-site-outcome/stage-6-forgedcc.md) |
| 7 | Guide, kept texts and the end | [stage-7-end.md](2026-12-28-small-site-outcome/stage-7-end.md) |
