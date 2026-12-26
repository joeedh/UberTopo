# Procedural plan 7, a terrain tile with a road: outcome

- **Status:** stages 1 to 6 of 7 are built (2026-12-26), on the branch `procedural/terrain-road-plan`. It isn't merged.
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
| 7. The proof | Not built | | |
