# Plan 7, Stage 3: ground (2026-12-26)

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md).

**The goal is met on smooth ground.** A graph makes a solid tile of 2 km from a grid of heights in a document, and `ubertopo.Generated` shows it. `terrain.body` takes 0.31 s, and the goal was 0.4 s. **On rough ground it takes 0.9 s,** see [the times](#times-of-stage-3). [procedural-terrain.md](../../design/procedural-terrain.md) is the start of a guide.

## What is built

- **`gen/terrain/`,** the target `ubertopo_terrain`, without coredcc: the type `terrain` and the ops `terrain.grid`, `terrain.body` and `ground.height`. The surface is made once, and the ops share it.
- **`gen/all_ops.h`:** `generators::add_all_ops` adds the ops of `shape/` and these. The kit and the tests use it. `shape::add_all_ops` stays for hosts without generators.
- **The block `ubertopo.Heights`** (`dcc/proc/height_block.*`) with the commands `ubertopo.heights.new` and `ubertopo.heights.set`. Its payload has version 1. coredcc lacked nothing.
- **When a graph runs again:** `ubertopo.Generated` now remembers the stamps of the heights that its graph used. Before, only a change of a graph made it run again.
- **Normals from the surface** (`shape/placed_mesh.cc`), so `PlacedMesh` is at version 3. The first pictures showed a line at every border of two blocks. Faces on a `road3` still have the mean of their triangles' normals.
- **Ground that is steeper than 45°:** the full check refused a block whose larger part was steeper. A face with a heightfield is now always projected along z (`Builder::prefer_axis`). This is a small change in `topo/`. Bodies without curved faces don't use it.

## What the pictures show

Tiles of 400 m and 2 km, drawn with `forgedcc.node`:

- **Lines between blocks:** none any more, also close by and in light from 7° above the horizon. The same tile with one single block looks the same: before the change 40,564 of a million pixels differed from it by more than 2 of 255 steps when seen from above, and now 3,059.
- **The cut view** shows solid earth below the ground, as one closed area. There are no warnings.
- **Dark marks on the ground in `inspect` pictures:** forgedcc draws outlines on slopes inside the blocks. The likely reason [read]: `lines.slang` takes the flat triangles of 5 m with their smooth normals for steps in depth. `studio` pictures don't have them. This is for forgedcc.

## What differs from the plan

- **The class of the space:** `terrain.body` can't store `earth` as a class, because a body keeps only an id and "solid" for a space. The id is made from that name.
- **More is refused:** ground that goes below the bottom, or above 8,192 m, *between* the samples. This happens only where neighbouring samples differ by many metres.
- **The samples are shared** between the document's grid and the run, and between the ops. A body has its own copy, 1.4 MB for 2 km, because its geometry store owns what it holds.
- **The guessed ops for G3** in the tests keep their names. They are in a table of their own, so nothing collides.

## Times of stage 3

`test_terrain --times` and `test_dcc_proc_heights --times`, RelWithDebInfo with clang on the owner's machine. The tile is 2 km with 421 x 421 samples.

| | Goal | Smooth hills | Bumps of up to 0.6 m between neighbours |
|---|---|---|---|
| `terrain.grid` and `terrain.body` | 0.4 s | **0.31 s** | **0.93 to 0.96 s** |
| Triangles and normals | 0.5 s | **0.31 to 0.34 s** | **1.27 s** |
| The body, loaded | 0.7 s | 0.27 s | not measured |
| The body, saved | 2.7 MB | 2.2 MB | not measured |

- **Rough ground misses the goals** because edges and faces need more points. The heights in the pictures, with hills from 40 m to 900 m wide, took 0.39 s and 0.42 s.
- **In the document:** the block takes 1.7 MB and 3 ms, a changed sample 2 ms and 368 bytes of undo, all samples 6 ms and 2.8 MB. An update without a change takes less than 1 µs. Saving takes 77 ms and 1.4 MB, loading 8 ms.

## What is tested

- **`test_terrain`** (2 s): bodies of three sizes with hashes and bytes, the full check, closed borders, ids when heights and block sizes change, steep ground, all refusals of `terrain.body`, saving, damaged files, `find_ground_faces`.
- **`test_terrain_ops`** (1 s): heights and normals against a second formula, refusals of the three ops, sharing between ops, groups, and a power line of G2 on the ground with `ground.height` and `place.offset`.
- **`test_dcc_proc_heights`** (1.4 s): the commands and what they refuse, undo, two graphs with one grid, a deleted grid, saving and loading, damaged files, copies, and the same hash as without coredcc.
- **`test_shape_curved_mesh`** now asks that blocks have the same normals where they meet, within 0.002 rad of the exact ones. It was 0.02 to 0.3 rad before.

## What isn't tested

- **Other compilers and the sanitizers.** CI does that.
- **Full check of the 2 km tile** from `terrain.body`. The full check ran on small tiles.
- **Pictures** aren't compared by a permanent test. forgedcc could have one.
- **Real height data.** All heights came from formulas.

## For stages 4 to 6

- **`ground.follow` (4):** read `Terrain::field()` with `curves::HeightfieldView`. It is in steps, and so are its heights. `Terrain::spacing()` is in metres. `terrain_ops.cc` shows how `ground.height` names a row whose place is outside.
- **`corridor.fit` (5)** gets the same field without a copy.
- **`corridor.place` (6):**
  - `shape::parts_of` and then `find_ground_faces(parts, terrain, faces, why)` give the blocks, sides, bottom, corners, surface and space. It refuses a body that isn't of `terrain.body`, has a road, or is of another terrain. Its reason goes on after the name of the input.
  - `append_side` makes the corners of a side again.
  - The surface is already in `parts.geometry`, so use `faces.surface` and don't add another one.
- **Normals on roads:** two pieces of lane or slope can show a line where they meet, as blocks did. `bent_normals` in `placed_mesh.cc` is the place for that. It needs the place of a corner on the `road3`. Look at the first pictures in low light.
- **Ground that a road cuts** is no problem for normals, since they depend only on x and y.
