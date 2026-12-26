# Plan 7, stage 5: lanes, and the fit to the ground (2026-12-26)

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md).

**The goal is met.** `corridor.fit` takes 0.51 s on average for a road through a tile of 2 km, and the goal was 0.8 s. The random roads reach every share that the plan asks for. The stage makes no faces: `corridor.place` will do that in stage 6.

## What is built

- **The move:** `road_build.h` and `daylight_build.h` are in `gen/road/` (row 1 of the tasklist). The kinds of curves and surfaces stay in `curves/`.
- **The target `ubertopo_road`** (`gen/road/`), without coredcc. `generators::add_all_ops` adds its ops.
- **`road.lane`** (`lanes.*`) adds a lane or a shoulder to the type `lanes`.
- **`corridor.fit`** (`fit_corridor.*`, `fit/`) makes the type `corridor` (`corridor.*`). It has:
  - the line, and a border for each edge of a lane and each foot, with offset and height
  - where each border enters and leaves the tile
  - the stations with their names
  - the straight pieces along the edge of the tile, with their lines on the surfaces and their tolerances
  - for each foot and each pair of stations, how far it is from the ground at most
  - the deepest cut and the highest fill
- **It uses only** sums, products, square roots, minima and maxima, so all compilers should give equal bits.

Pictures: `plan7-road-hills`, `-terraces`, `-corner` and `-sections` in the artifact viewer.

## Random roads

The 540 roads of [P5](../2026-12-25-terrain-and-road/proof.md#random-roads-p5), on tiles of 600 m:

| Ground | Fitted | Asked for |
|---|---|---|
| Smooth, 5% | 59 of 60 | 95% |
| Smooth, 10% | 97 of 100 | 95% |
| Smooth, 20% | 57 of 60 | 90% |
| Cuts a corner of the tile off | 29 of 30 | – |
| Through a corner, or close to it | 23 of 30, 13 of them with the corner in the road | – |
| Along an edge | 27 of 30 | – |
| Both ends on one edge | 29 of 30 | – |
| Bends that touch | 39 of 40 | 90% |
| Hairpins | 35 of 40 | – |
| Terraces of 4 m | 39 of 40 | 90% |
| Banks | 39 of 40 | 90% |
| Noise of ±1 m | 39 of 40 | 90% |

- **Every other road is refused** for a reason from [ops.md](../2026-12-25-terrain-and-road/ops.md#the-road): a border crosses the edge too often, runs along it or never enters the tile, or the ground is too far away.
- **The foot is on the ground** within 5 mm at all places that the test looks at. The proven bound is 16 mm.
- **The foot can be closer to the road than the formula says,** by up to 10 cm at terraces, 6 cm with noise and 4 cm at banks. It is looked for at places 25 cm apart, and the ground can rise between them. On smooth ground the difference is at most 2 cm, which is the step of the plain search that it is compared with.

## Names of stations (claim 18)

300 random lines, each change once, compared by name. The right half is the real fit over hills of 10%, for the 220 lines that `curve.alignment` accepts. It was run once by hand.

| Change | Roads with another station | At most | With the fit | At most |
|---|---|---|---|---|
| A point moved 10 cm | 0.7% | 1 | 0.5% | 1 |
| A point moved 1 m | 3.7% | 1 | 3.2% | 1 |
| A point moved 20 m in any direction | 45% | 2 | 43% | 2 |
| A point moved 20 m to the side | 29% | 2 | 30% | 2 |
| Radius 5% larger | 3.0% | 1 | 3.2% | 1 |
| First point 1 m further out | 0 | 0 | 0 | 0 |
| Whole road 1 m to the side | 0 | 0 | 0 | 0 |
| Whole road 20 m to the side | 0 | 0 | 0.9% | 1 |
| Whole road 37 m along itself | 89%, only in the first and last section | 4 | 90%, the same | 4 |

- **The claim holds:** at most as many stations change as the simulation in the plan said, with one exception, which is the next point. Small moves of a point change stations on more roads than it said: 0.7% instead of 0.1%, and 3.7% instead of 1.2%.
- **The whole road 20 m to the side** changed one station on 2 of 220 roads, where the plan says none. The likely reason is that the slopes at the edge of the tile get another width there.

## Times

RelWithDebInfo with clang on the owner's machine, on one thread:

| | Mean | Longest |
|---|---|---|
| 2 km tile, 20 roads of 1.9 km, smooth hills | 0.51 s | 0.80 s |
| 600 m tile, smooth hills | 0.13 to 0.15 s | 0.37 s |
| 600 m tile, terraces | 0.31 s | 0.74 s |
| 600 m tile, noise | 0.50 s | 0.83 s |

**A long road over rough ground** wasn't measured. If the time grows with the length, it is about 1.7 s for 2 km.

## What differs from the plan

- **After smoothing, the foot is moved out again** where smoothing had brought it closer than the formula allows.
- **The foot is found twice as far as needed:** first with samples for a good way beyond the tile, which give the crossings. The exact lines are made only for the part inside. So a bend outside the tile doesn't matter.
- **`road.lane` has a second optional input, `widths_before`,** with rows that come before its own `widths`. This is how a group can pass widths on, since a list can't be a literal of a group's input. The op `lane_width.add` exists because each list type gets one.
- **Limits that the plan didn't have:** `cut` and `fill` 0 to 100, `verge` 0.1 to 100 m, `limit` from `verge` to 200 m, `step` 5 to 10,000 m, widths of lanes 0.1 to 100 m, a crossfall of at most 1, 60 lanes, and 1 m to 100 km of road in the tile.
- **More refusals,** besides those of ops.md: the road is in the tile for less than 1 m, it is too wide for the tile, or a border crosses the edge at too flat an angle.
- **In a group, each copy of a road is fitted again,** as the ids of the curve's points differ. The corridors have equal hashes.

## Found on the way

- **A road that can't be fitted took minutes to be refused,** as 10 rounds ran inside 10 others. Now each foot has 10 rounds in all, and the worst case that was tried takes 6 s ([debugging guide](../../debugging/numerics.md#a-road-over-rough-ground-takes-minutes-to-be-refused)).
- **Nothing was wrong** in `curves/`, `proc/`, coredcc or litestl.

## What is tested

- **`test_road_lanes`** (0.1 s): order, widths, all refusals, saving, damaged files, groups at two depths.
- **`test_road_corridor`** (2.6 s): fitted roads against a plain search in the samples, level ground, corners, refusals, saving, damaged files, 11 kinds of wrong values, renaming, groups at two depths.
- **`test_road_names`** (7 s): the names above without the fit, and two lines with it.
- **`test_road_random`** (3.5 s): two roads of each kind. **`test_road_random_long`** (100 s, label `long`): all 540.
- **`test_dcc_proc_roads`** (0.3 s): a document gives the hashes of the run without coredcc, also after saving and loading.
- Three hashes are written down, so CI compares the compilers.

## What isn't tested

- **Other compilers and the sanitizers.** CI does that.
- **Refusals that no input was found for:** a cut that can't be made exact enough, more than 100 km of road, a road too wide for the tile, and lanes, surfaces or feet that `curves/` refuses.
- **The proven bounds with a full check of a body.** Stage 6 makes the first faces.
- **Real height data.** All ground came from formulas.

## For stage 6

- **`add_curves(corridor, store, out)`** gives the entries for `BodyParts::geometry`: the line, the borders with their lines on the surfaces, and the surfaces. `out.surface(corridor, strip)` and `piece(corridor, strip)` say which part a face lies on. Nothing has to be fitted again.
- **Strips** go from the right to the left: the right slope, the lanes, the left slope. Border *i* is on the right of strip *i*.
- **A face** lies between two neighbouring stations. The first one begins at the edge of the tile and has the name `start` 0, which no station has.
- **At the edge,** `cuts[0]` and `cuts[1]` have the corners of each strip, in whole steps for x, y and z, and in `s`, `t` on the surface. The last point of a strip is the first of the next one. Straight lines in `(s, t)` between them have the tolerances given.
- **The foot** between two stations has the tolerance `foot_tolerances[side][i]`, with one more entry than there are stations.
- **Long pieces of a border** that bend more than 1 m need more corners. `corridor.fit` doesn't make them.
- **`corridor.terrain`** is the hash of the terrain, to compare with that of `ground`.
- **`corridor.place` has to refuse** a road that is less than 1 m above the ground's bottom, and a `ground` that doesn't fit.
