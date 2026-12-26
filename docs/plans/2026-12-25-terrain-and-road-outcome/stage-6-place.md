# Plan 7, stage 6: the road in the ground (2026-12-26)

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md).

**The goals are met on smooth hills.** `corridor.place` takes 0.38 s for a tile of 2 km, and the goal was 0.8 s. Every random road that `corridor.fit` accepted could be placed, and 127 full checks found no fault. Rough ground takes longer than the goals, but less than the limits of the stop rule.

## What is built

- **`corridor.place`** (`gen/road/place/`, in the target `ubertopo_road`) with the six steps, the ids and the refusals of [ops.md](../2026-12-25-terrain-and-road/ops.md#the-road):
  - `ground.*` reads the body from `terrain.body`, finds the blocks that go, and follows the outline of the gap.
  - `road_net.*` makes the corners and edges of lanes and slopes.
  - `place_corridor.*` puts the parts together and compares the area.
  - `placed_body.cc` builds the body and names what is wrong if that fails.
- **Normals of roads** (`shape/surface_normals.*`) come from the road's surface, as those of ground do.
- **Faster steps before and after it,** with equal bits: see [Times](#times).

Pictures in the artifact viewer: `plan7-s6-tile`, `-deep-cut`, `-high-bank`, `-bend-low-sun`, `-bend-low-sun-no-shadows`, `-border-of-pieces`, `-tile-edge`, `-corner` and `-cut-view`.

## Random roads

All 540 roads of [P5](../2026-12-25-terrain-and-road/proof.md#random-roads-p5), on tiles of 600 m. "Placed" is also the number that was fitted, as no fitted road was refused.

| Ground | Placed | Asked for | Full checks |
|---|---|---|---|
| Smooth, 5% | 59 of 60 | 95% | 12 |
| Smooth, 10% | 97 of 100 | 95% | 20 |
| Smooth, 20% | 57 of 60 | 90% | 11 |
| Cuts a corner of the tile off | 29 of 30 | – | 6 |
| Through a corner, or close to it | 23 of 30 | – | 4 |
| Along an edge | 27 of 30 | – | 6 |
| Both ends on one edge | 29 of 30 | – | 6 |
| Bends that touch | 39 of 40 | 90% | 8 |
| Hairpins | 35 of 40 | – | 35 |
| Terraces of 4 m | 39 of 40 | 90% | 8 |
| Banks | 39 of 40 | 90% | 8 |
| Noise of ±1 m | 39 of 40 | 90% | 3 |

- **512 of 540 roads were placed,** and each of these tiles has exactly the area of its square, all four corners and one solid space (P10).
- **127 full checks found no fault.**
- **A tile of 2 km** passes the full check too, also after saving, loading and renaming: smooth hills in 58 s, rough ground in 254 s. The one on rough ground was run once, by hand.

## Ids (P4)

- 33 roads, 3 of each kind but "along an edge", with the 12 changes of [the table](../2026-12-25-terrain-and-road/proof.md#which-ids-may-change-p4). 380 of the 396 changed roads could be fitted.
- **Only ids that the table lists have changed.** Everything else kept its id.
- **The first and last section** are those of the stations inside the tile. A road can enter the tile behind its first bend, and then its first station is already called after that bend.

## Times

RelWithDebInfo with clang on the owner's machine, a tile of 2 km with a road of 2.2 km. Medians of 5 runs. "Rough" has up to 0.6 m between neighbouring samples.

| Step | Goal | Smooth, before | Smooth, now | Rough, before | Rough, now |
|---|---|---|---|---|---|
| `terrain.grid` | – | 4 ms | 4 ms | 3 ms | 4 ms |
| `terrain.body` | 0.4 s | 0.24 s | **0.17 s** | 1.0 s | **0.51 s** |
| Line and lanes | – | 1 ms | 1 ms | 1 ms | 1 ms |
| `corridor.fit` | 0.8 s | 0.62 s | **0.47 s** | 2.0 s | **0.90 s** |
| `corridor.place` | 0.8 s | 0.46 s | **0.38 s** | 1.5 s | **0.94 s** |
| Triangles and normals | 0.5 s | 1.4 s | **0.29 s** | 3.5 s | **1.0 s** |
| All of these | 2.5 s, stop above 4 s | 2.7 s | **1.3 s** | 8.1 s | **3.3 s** |
| Saving | – | 26 ms | 24 ms | 25 ms | 27 ms |
| Loading | 0.7 s, stop above 1.5 s | 0.34 s | **0.28 s** | 1.2 s | **0.70 s** |

| Size | Goal | Stop above | Smooth | Rough |
|---|---|---|---|---|
| Saved | 2.7 MB | 5 MB | 2.6 MB | 3.0 MB |
| Triangles and normals in memory | 11 MB | 25 MB | 8.7 MB | **24.6 MB** |
| Triangles | – | – | 324,000 | 764,000 |
| Faces | – | – | 1,800 | 1,798 |

- **The memory on rough ground is just below the limit.** Rougher ground, or a larger tile, will be above it.
- **What was made faster,** each with equal results:
  - A surface is asked for its kind once, and not once for each face. This was 1 s of the triangles of a road.
  - A draped edge remembers the bounds of the cells that it crosses, instead of computing them at each step of the search.
  - The proof of a slope's foot and the volumes of faces run in parallel, where one slow part no longer holds up the others.
- **The normals from the surface** cost 0.07 to 0.1 s of the triangles.
- **Where the time goes on rough ground,** from a profile:
  - `terrain.body`: 0.3 s for the triangles of the faces, which say what is inside, and 0.17 s for flattening the draped edges.
  - `corridor.fit`: 0.32 s for the proofs of the two feet, 0.18 s for the cuts, 0.12 s for the curves of the surfaces.
  - `corridor.place`: 0.65 s for building the body and 0.27 s for corners, edges and the outline. A closing face has about 10,600 corners, and splitting one of them into triangles takes 0.26 s on one thread.
- **What would help next:** splitting the closing faces along the road, so that several threads can work on them. It isn't done because it changes which faces the body has. Running the two feet, the cuts and the curves side by side would keep all results.

## What differs from the plan

- **A second output, `faces`:** a table of the pieces of lanes and slopes and of the two closing faces, with `class`, `material`, `key` and `number`. A body only holds columns of numbers and flags, so the text `key` can't be in it.
- **The body has `number`,** with -1 for faces that aren't pieces of road. A column of this name that the ground had already is replaced. Other columns of the ground have 0 or false on the new faces.
- **More corners in a tight bend** are at the same stations for all borders of a piece.

## Found on the way

- **Two pieces of a road had different normals where they meet,** by up to 3.5 degrees on small roads over hills. Now it is less than 0.001 degrees.
- **The crown of the road and the edges between lane, shoulder, slope and ground stay sharp,** as they are real corners. In the pictures they look right.
- **Dark scallops on lanes in low light come from the sun's shadow map** in forgedcc, which covers the whole tile. They are gone when the sun casts no shadows. On a tile of 500 m they are much weaker.
- **Nothing was wrong** in `proc/`, coredcc or litestl, and no design fault was found.
- How the slow places were found is in the [debugging guide](../../debugging/topology.md#building-or-drawing-rough-ground-takes-three-times-as-long-as-smooth-ground).

## What is tested

| Test | Time | What |
|---|---|---|
| `test_road_place` | 7 s | Values, corners in the road, a road along an edge, tight bends, blocks that are cut off or touch at a corner, ids, groups at two depths, saving, all refusals, messages of failed builds, normals, three hashes for all compilers |
| `test_road_place_random` | 7 s | One road of each kind |
| `test_road_place_random_long_0` to `_7` (`long`) | 17 min in all | All 540 roads, in 8 parts that can run at the same time |
| `test_road_place_ids_long` (`long`) | 4 min | The changes above |
| `test_road_place_large` (`long`) | 1 min | The smooth tile of 2 km. By hand: `--times`, and `--bumpy` for rough ground |
| `test_dcc_proc_roads` | 0.5 s | A document gives the hashes of the run without coredcc, also after saving and loading |

## What isn't tested

- **Other compilers and the sanitizers.** CI does that.
- **Ids on roads along an edge** by the long test, because none of them has two bends. `corridor.place` treats them like all others.
- **Real height data.** All ground came from formulas.
- **Messages for things that a fitted road never does,** such as a road that doesn't cross the tile in one piece. Some of them are tested by changing the parts by hand.

## For stage 7

- **The graph:** `terrain.grid` → `terrain.body` and `corridor.fit` → `corridor.place` → `proto.make.body` → `place.set`. The [guide](../../design/procedural-terrain.md#the-road-in-the-ground) has the steps.
- **`test_dcc_proc_roads`** has this graph in a document already. The files `g3.*` and the guessed ops are still there.
- **Measure rough ground again.** The time to the first picture is 3.3 s, and one changed number of the road takes about 2.8 s of at most 3.5 s. The memory of the triangles is 24.6 MB of at most 25 MB.
- **For forgedcc:** a shadow map that covers only what the camera sees would remove the scallops.
