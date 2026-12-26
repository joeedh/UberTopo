# Procedural plan 7, a terrain tile with a road: outcome

- **Status:** all stages are built (2026-12-26), on the branch `procedural/terrain-road-plan`. It isn't merged.
- **Accepted by the owner:** on bumpy ground the times and the memory are [at the stop limits](#times-and-sizes) ([PD-038](../procedural-decisions.md#pd-038-bumpy-ground-may-be-slow-for-now-2026-12-26)).
- The plan is [2026-12-25-terrain-and-road.md](2026-12-25-terrain-and-road.md). The [guide](../design/procedural-terrain.md) says how to use what is built.
- Each stage has a file: what is built, what differs from the plan, times, what isn't tested, and what the next stages need to know.

| Stage | Result | Time for a 2 km tile | Goal |
|---|---|---|---|
| [1. Speed](2026-12-25-terrain-and-road-outcome/stage-1-speed.md) | Curves and surfaces are prepared once, and in parallel. No result changed | 0.4 s for a tile with a road | 1 s |
| [2. Curved bodies](2026-12-25-terrain-and-road-outcome/stage-2-curved-bodies.md) | The type `body` holds curved faces. Flat bodies keep their bytes and hashes | 0.45 s to load | 0.7 s |
| [3. Ground](2026-12-25-terrain-and-road-outcome/stage-3-ground.md) | `terrain.grid`, `terrain.body`, `ground.height`, and heights in a document | 0.31 s for smooth hills, 0.9 s for rough ground. Since stage 6 0.17 s and 0.51 s | 0.4 s |
| [4. The road's line](2026-12-25-terrain-and-road-outcome/stage-4-line.md) | Bends and height profiles in `curve`, `curve.alignment`, `curve.profile`, `ground.follow` | – | – |
| [5. Lanes, and the fit to the ground](2026-12-25-terrain-and-road-outcome/stage-5-fit.md) | `road.lane`, `corridor.fit` | 0.51 s on average, 0.8 s at most. Since stage 6 0.47 s for the road that was measured, and 0.90 s on rough ground | 0.8 s |
| [6. The road in the ground](2026-12-25-terrain-and-road-outcome/stage-6-place.md) | `corridor.place`. All 512 random roads that were fitted could be placed, and 127 full checks found no fault | 0.38 s for smooth hills, 0.94 s for rough ground | 0.8 s |
| [7. The proof](2026-12-25-terrain-and-road-outcome/stage-7-proof.md) | Two graphs, as documents and as texts. All ten proofs hold | 1.3 s for smooth hills, 3.9 s for bumpy ground, both from nothing to the triangles | 2.5 s |

## What you get

- **A graph makes a tile of ground with a road:** from a grid of heights, a line of corner points and a few numbers. The result is one solid body with lanes, shoulders and slopes, in which each piece of lane is one face that can be clicked.
- **It works in a document and without one,** with the same result.
- **Changes keep what they don't concern.** Another slope or another height keeps the keys of the road's pieces and of all blocks of ground that the road doesn't touch.
- **Roads in any direction:** of 540 random roads 512 could be built, also along edges and through corners. The others are refused with a reason and a place.
- **Things beside the road:** posts, a power line and a building from the earlier plans stand on the same ground.
- **Two examples:** `terrain_road.graph.txt` and `road_side.graph.txt` in `source/ubertopo/tests/data/proc/`, and a script in the [guide](../design/procedural-terrain.md#a-complete-example).

## Times and sizes

Tile of 2 km with a road of 2.2 km. "Bumpy" means that neighbouring samples, 5 m apart, differ by up to 0.6 m more than on smooth hills. The machine was also building other programs. How it was measured is in [stage 7](2026-12-25-terrain-and-road-outcome/stage-7-proof.md#times).

| | Smooth | Bumpy | Goal | Stop above |
|---|---|---|---|---|
| First run, with triangles | 1.3 s | **3.9 s** (3.6 to 5.2) | 2.5 s | 4 s |
| One number of the road changed | 1.0 s | **3.2 s** (2.9 to 4.5) | 2.1 s | 3.5 s |
| Heights changed | 1.2 s | **4.0 s** (3.4 to 4.9) | 2.5 s | 4 s |
| A saved tile loaded | 0.3 s | 1.0 s | 0.7 s | 1.5 s |
| Saved size | 2.6 MB | 2.8 MB | 2.7 MB | 5 MB |
| Triangles and normals in memory | 8.7 MB | **24.9 MB** | 11 MB | 25 MB |

- **Smooth ground meets all goals.** Bumpy ground meets none, and some measurements were above the stop limits. The plan says to ask in that case, and the owner accepted it (PD-038).
- **What could make it faster later:** coarser triangles, which would also take less memory. Splitting the two faces of ground beside the road would help the time only, and would change which faces a tile has.
- **Memory** passes 25 MB at 1.2 m, and is 42 MB at 1.7 m.

## What isn't solved

- **Bridges, junctions, several roads, roads that end in the tile.** All are refused, or can't be written.
- **A level place for a building,** or a cellar. Curved ground can't be cut (PD-035).
- **Keeping things away from the road.** Poles, posts and buildings stand where numbers put them.
- **Crash barriers in bends.** `sweep` refuses a line with bends.
- **Neighbouring tiles** that fit together.
- **Real height data** wasn't tried.
- **Wires** aren't drawn by forgedcc yet.

## For later plans

- **The ops of this plan are in the [kept texts](../design/procedural-ir-text.md#old-texts) now,** so their inputs, parameters and results can't change. A new input needs an op with another name.
- **Small ops that a user missed:** the distances at which a curve enters and leaves a tile, the length of a curve, and one number out of a column of vectors.
- **Vegetation (8):** `ground.height` gives heights and normals for any table of places. It doesn't know the road, so trees need a query that says how far away the road is.
- **Small site (9):** a level place in the ground has to be made before the body is, by changing the heights, because the body can't be cut.
