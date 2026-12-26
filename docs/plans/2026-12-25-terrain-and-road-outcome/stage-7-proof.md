# Plan 7, stage 7: the proof

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md). What had to be shown is in [proof.md](../2026-12-25-terrain-and-road/proof.md).

Two graphs make a terrain tile with a road, one of them also with a power line, posts and a building beside the road. Each is made in a document, written as text, and gives the same result from that text without coredcc. All ten proofs hold. On smooth hills all times and sizes are below their goals. **On bumpy ground they are at the stop limits** ([below](#times)).

## What was built

| Files in `source/ubertopo/tests/` | What they have |
|---|---|
| `data/proc/terrain_road.graph.txt` | The tile with a road, 26 nodes. `terrain_road.values.txt` is the small tile (61 x 61 samples, 200 m), `terrain_road.large.values.txt` the large one (421 x 421, 2 km), whose samples are in a file that the test writes |
| `data/proc/road_side.graph.txt` | The small tile with the power line of plan 6, posts along both shoulders, and the building of plan 5. 215 nodes, 9 outputs |
| `dcc/proc_terrain_proof.h`, `dcc/test_dcc_proc_generators.cc` | Both graphs made node by node in a document, and compared with the texts. `--large` does it with the large tile, `--times` measures, `--write` writes the texts, `--documents` writes the documents for pictures |
| `test_proc_terrain_proof.cc` | The proofs without coredcc. `--large` runs the large tile with the full check, `--times [BUMPS]` measures |
| `data/proc/kept/terrain-road-1.*` | The small tile as a text that every later version has to read (PD-017) |

- **Gone:** the files `g3.*`, `dcc/proc_generators.h`, and the guessed ops in `support/proc/generator_table.h`. No kept text or document used them.
- **`test_proc_kept_texts`** now also describes curved edges, with three places on each, and one height of each block of ground. So the shape of a road is part of what may not change. The rows of the older texts are the same as before.
- **`corridor.fit` is about a tenth faster on bumpy ground.** The cuts along the tile's edge and their surfaces are worked out side by side (`gen/road/fit/cuts.cc`), with equal bits. The proofs of the two feet were already spread over all threads, so running both feet at once would bring nothing.

## The proofs

| # | Proof | Result | Shown by |
|---|---|---|---|
| P1 | Full check, one solid space | Holds for the small and the large tile: 270 pieces of road, 1,511 blocks that stay, 89 that are gone | `test_proc_terrain_proof`, `--large` |
| P2 | A document, its text, and the samples in a file give the same hashes | Holds for both graphs and the large tile | `test_dcc_proc_generators`, `test_proc_terrain_proof`, each also with `--large` |
| P3 | Saved, loaded, renamed and renamed back: equal hash | Holds, small and large | `test_proc_terrain_proof`, `--large` |
| P4 | Only the ids that may change do | Holds. New: a road along an edge, where 48 blocks stay and 16 are gone, with each change of the table | `test_proc_terrain_proof`. Other roads: `test_road_place` and its long tests |
| P5 | Random roads | Held in stage 6: 512 of 540 roads were placed, and 127 full checks found no fault. One road of each kind ran again here | `test_road_place_random`, and the long tests in CI |
| P6 | Every refusal of ops.md has a test | Holds, by a comparison of the table with the tests | `test_road_corridor`, `test_road_place` |
| P7 | A changed number gives the same as a first run, and only what depends on it runs | Holds for 7 changes of `terrain_road` and 4 of `road_side` ([below](#what-runs-again)) | `test_proc_terrain_proof` |
| P8 | Pictures, and a click on a lane | Done ([below](#pictures)) | By hand |
| P9 | Times and memory | Smooth: all goals are met. Bumpy: at the stop limits | `--times`, by hand |
| P10 | The outline is exactly the tile's | Holds for both tiles | `test_proc_terrain_proof`, `--large`; all placed roads of stage 6 |

### What runs again

| Change in `terrain_road` | Ops that run |
|---|---|
| Steeper cuts | `corridor.fit`, `corridor.place`, and the two that make the placement |
| A wider lane | These, and the `road.lane` in the chain from this lane on |
| A height of the road | These four, `curve.profile` and one `column.math` |
| The depth of the ground | `terrain.body`, `corridor.place`, and the two for the placement |
| One sample | `terrain.grid`, `terrain.body`, `corridor.fit`, `corridor.place`, and the two for the placement |

- **In `road_side`** a change of the cuts runs the same four ops and none for poles, posts or building. Higher posts don't run the road again.
- **The test has the whole list for each change,** so an op that runs without need makes it fail.

## Times

Tile of 2 km with a road of 2.2 km, RelWithDebInfo with clang, Intel Core Ultra 9 386H with 16 threads. Each measurement is the median of 5 rounds and includes the triangles with normals. Other sessions were building all the time: the processor was between 30% and 95% busy. So the measurements were repeated, and the table has the median of the measurements with the smallest and the largest.

| | Smooth, 3 measurements | Bumps of 0.6 m, 6 measurements | Goal | Stop above |
|---|---|---|---|---|
| First run | 1.3 s (1.2 to 1.3) | **3.9 s (3.6 to 5.2)** | 2.5 s | 4 s |
| One number of the road changed | 1.0 s (1.0 to 1.0) | **3.2 s (2.9 to 4.5)** | 2.1 s | 3.5 s |
| Heights changed | 1.2 s (1.1 to 1.3) | **4.0 s (3.4 to 4.9)** | 2.5 s | 4 s |
| A saved tile loaded | 0.3 s | 1.0 s (0.8 to 1.3) | 0.7 s | 1.5 s |
| Saved size | 2.6 MB | 2.8 MB | 2.7 MB | 5 MB |
| Triangles and normals in memory | 8.7 MB (323,000) | **24.9 MB (773,000)** | 11 MB | 25 MB |
| In a document, from the change to the mesh: first run | 1.3 s (1.2 to 1.7) | 3.9 s (3.7 to 6.8), 4 measurements | 2.5 s | 4 s |
| In a document: one number of the road | 1.1 s (1.1 to 1.4) | 3.4 s (3.0 to 5.0), 4 measurements | 2.1 s | 3.5 s |
| In a document: heights | 1.5 s (1.2 to 1.5) | **4.4 s (3.8 to 5.4),** 3 measurements | 2.5 s | 4 s |

- **On smooth hills every goal is met.**
- **On bumpy ground no goal is met,** and the times lie on both sides of the stop limits, depending on what else the machine does. In three of the six measurements the first run was above 4 s. The machine was never idle, so how long it takes on an idle one is **not known**.
- **"Bumps of B"** means that neighbouring samples, 5 m apart, differ by up to B more than on the smooth hills. Stage 6 measured with other bumps of 0.6 m, and got 3.3 s, 24.6 MB of triangles and 3.0 MB saved.
- **Where the time goes on bumpy ground:** triangles 1.1 s, `corridor.place` 1.1 s, `corridor.fit` 0.8 s, `terrain.body` 0.7 s.
- **What would help:** splitting the two closing faces along the road ([stage 6](stage-6-place.md#times)), which changes the faces of the body, or triangles that are less exact on bumpy ground.

### At which bumpiness each limit is passed

One measurement of 5 rounds for each value, so each time can be off by a third. Sizes don't depend on the machine.

| Bumps | First run | Number of the road | Heights | Load | Saved | Triangles |
|---|---|---|---|---|---|---|
| 0.2 m | 2.6 s | 1.8 s | 2.2 s | 0.5 s | 2.7 MB | 15.6 MB |
| 0.4 m | 3.1 s | 2.4 s | 3.2 s | 0.8 s | 2.8 MB | 21.3 MB |
| 0.5 m | 4.0 s | 3.1 s | 3.8 s | 1.0 s | 2.8 MB | 24.8 MB |
| 0.8 m | 4.0 s | 3.1 s | 3.8 s | 1.0 s | 2.9 MB | 24.9 MB |
| 1.0 m | 4.3 s | 3.3 s | 4.2 s | 1.0 s | 3.0 MB | 25.0 MB |
| 1.2 m | 4.0 s | 3.2 s | 3.8 s | 0.9 s | 3.1 MB | 25.1 MB |
| 1.3 m | 4.3 s | 3.6 s | 4.4 s | 0.9 s | 3.2 MB | 27.1 MB |
| 1.5 m | 4.1 s | 3.5 s | 4.3 s | 1.0 s | 3.3 MB | 30.3 MB |
| 1.7 m | 7.1 s | 5.6 s | 6.9 s | 1.9 s | 3.4 MB | 42.1 MB |
| 2.0 m | 7.6 s | 6.1 s | 7.4 s | 2.0 s | 3.5 MB | 43.4 MB |
| 5.0 m | 13.5 s | 8.5 s | 8.6 s | 2.0 s | 4.0 MB | 43.7 MB |

| Limit | Passed at |
|---|---|
| First run and heights, 4 s | Between 0.5 and 1.3 m. The times hardly change in this range, so a more exact number would only measure the machine |
| One number of the road, 3.5 s | About 1.3 to 1.5 m |
| Load, 1.5 s | Between 1.5 and 1.7 m |
| Triangles, 25 MB | 1.2 m |
| Saved size, 5 MB | Not reached with 5 m |

- **The jumps** near 0.5 m and between 1.5 and 1.7 m come from the triangles: 773,000 from 0.6 m on, and 1,250,000 at 1.7 m.
- **No tile was refused** up to 5 m.

## Beside the road

- **No op was missing** to build `road_side`. How each part is done is in the [guide](../../design/procedural-terrain.md#things-beside-the-road).
- **What a test checks:** all poles stand on grass at most 5 cm from the ground's triangles, all posts on gravel at most 2 cm from the shoulder's, and the building's middle on the ground. Its corners are from 0.85 m below to 0.76 m above the ground, since its floor is level.
- **What a user has to do by hand, or can't do:**
  - No op says where the road enters the tile. The posts stand between two distances given as numbers, 64 and 290 m.
  - No op gives the length of a curve.
  - No op takes one number out of a column of vectors, such as the z of a place.
  - Nothing keeps poles and buildings away from the road. Their places are numbers.
  - A building gets no level place in the ground.
  - Wires are in the document, but forgedcc doesn't draw them yet.

## Pictures

All were made through `ubertopo.Generated` with `forgedcc.node`, in the style studio, with materials found by name. They are in the artifact viewer:

| Name | What it shows |
|---|---|
| `plan7-stage7-large-above.png`, `plan7-stage7-large-low.png` | The tile of 2 km |
| `plan7-stage7-side-above.png`, `plan7-stage7-side-driver.png`, `plan7-stage7-side-house.png` | The road with poles, posts and the building, from above, from a driver's height, and close to the building |
| `plan7-stage7-example.png` | The tile that the script in the guide makes |
| `plan7-stage7-side-cut.png` | The cut view through road and earth. The cut of the tile is one filled area of 4,970 m² |

- **A click on a lane:** `pickKey` gave a face with the class `lane`, the material `asphalt` and 136.26 m². After `cut` was changed from 1.5 to 2, the same key named the same face.
- **Details of slopes, block borders and the tile's edge** are in the pictures of [stage 6](stage-6-place.md).

## What differs from the plan

- **`test_proc_run` doesn't read the large tile.** `test_proc_terrain_proof` does, with the samples in a file, because it has the other proofs of the same tile.
- **26 nodes instead of about 18.** The graph has both ways to give heights, and `switch.curve` chooses. The small tile uses a table of heights, the large one `ground.follow`.
- **P4 along an edge** is one road that was made by hand, and not random ones.

## What isn't tested

- **An idle machine.** All times were measured beside other builds.
- **Real height data.** All ground comes from formulas.
- **Other compilers and the sanitizers.** CI does that. Hashes of the results are written down for it, but none of the triangles.
- **The long random roads of P5** didn't run again here after the change of `cuts.cc`, only one road of each kind. CI runs them. The hashes of `test_road_corridor` and of all three proofs are the same as before it.
- **Pictures** aren't compared by a permanent test.
