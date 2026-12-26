# Plan 7, Stage 1: curves and surfaces are prepared once (2026-12-26)

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md).

**The goal is met.** The 2 km tile with a road builds in 0.4 s instead of 6.3 s, and the plan allowed 1 s. No result changed.

## What is built

To *prepare* a curve or surface means to build its evaluator, the object that computes points on it. The check that the curve or surface is valid is part of that. For the border of a road this costs far more than using it for one edge.

- **`topo/edge_points.h`**, new. `for_each_curved_edge` takes a list of edges and calls a function for each in parallel, with the prepared curve.
  - A curve that several edges of the list share is prepared once, before the first call.
  - A curve with only one edge is prepared for its call and then dropped. So many edges with their own curves need no more memory than before.
- **`Skeleton::warm()`** (`topo/face_skeleton.h`) works in parallel. `build_regions` calls it, and it used to work edge by edge and face by face.
  - `flatten_all` flattens a list of edges.
  - `prepare_face_points` finds the points inside a list of faces. Each surface is checked and prepared once.
  - Only surfaces with points inside their faces are prepared, which means heightfields. A `road3` was prepared for each of its faces before, and then not used.
- **`TessCache`** (`build`, `update`, `refresh`) uses the same functions.
- **`bench_terrain_tile [blocks] [runs] [bands]`** builds the tile and prints the times. Its last line has digests of the saved bytes and of the triangles, for comparing two versions of the code.
- **`tests/gen/terrain_tile.h`** makes the tile, also in other sizes and as a sheet. The benchmark and the new test use it. It is only for tests: the real generator comes in stages 3 to 6.

## Why it is safe

- **Lifetime:** a prepared curve or surface can point into the complex's geometry store, which the next edit may move. So it lives only until the function that made it returns. Edits, undo and the journal can't meet one.
- **Threads:** the threads only compute points. One thread then numbers them, in the order of the rows. So the ids don't depend on the number of threads.
- **Faults:** a curve or surface that is missing or of the wrong kind gives no points, as before. Validation reports it, in code that this stage didn't touch.
- **After `freeze()`,** `prepare_face_points` stops the program if a face is missing, as `face_points` does.

## What differs from the plan

- **Nothing in the result.** The prototype kept every curve until the end. The built version keeps only shared ones.
- **The tile isn't the prototype's.** It has 1,810 faces, 3,796 edges and 393,016 triangles, where the prototype had about 1,800 faces and 387,000 triangles. The times before the change agree with the plan's.

## Times

`bench_terrain_tile 40 5`, medians of 5 runs (3 for the old code), RelWithDebInfo with clang on the owner's machine, where other programs ran too. The old code was measured with the same benchmark, before the library was changed.

| | Before | After |
|---|---|---|
| **2 km tile, built** | **6,259 ms** | **412 ms** |
| of that, finding the spaces | 6,228 ms | 383 ms |
| Its triangles | 3,350 ms | 360 ms |
| 2 km tile, built with one thread (1 run) | 7,037 ms | 2,506 ms |
| Its triangles with one thread (1 run) | 6,912 ms | 2,487 ms |
| 400 m tile, built | 430 ms | 56 ms |

Reading everything that a skeleton holds, edge by edge as before, and with `warm()` (the fastest of 400 runs):

| | One by one | `warm()` |
|---|---|---|
| A box | 0.3 µs | 0.3 µs |
| Rooms with windows, no curves | 2.3 µs | 1.5 µs |
| A box and a strip with one arc | 56 µs | 54 µs |
| The same with three curved wires | 135 µs | 112 µs |
| A road's sheet, 12 faces | 1,964 µs | 233 µs |
| 16 faces on a heightfield | 7,238 µs | 965 µs |

So complexes with few or no curved faces don't get slower.

## What is tested

- **`test_skeleton_warm`** (6.5 s) compares positions, ids, owners and failed edges, bit for bit, with a skeleton that is read one edge and one face at a time, at 1, 2 and 8 threads. It also compares the triangles with `FaceTess`, and the spaces at 1 and 8 threads.
  - Shapes: a solid tile and a sheet of 400 m, a road's sheet, a sheet on a heightfield, a strip and wires with arcs in all three kinds of coordinates.
  - Wrong inputs: a missing surface, a missing curve, a curve as a surface, a surface as a curve, an empty range. The issues of the full check are written down in the test.
  - An edit of all curves and surfaces, its undo and its redo, each against a cache built from nothing.
- **Once, by hand:** an earlier form of this test was also built with the old library. A digest over all points, ids, triangles, spaces and issues was the same. So were the benchmark's digests for the tiles of 400 m and 2 km.
- **Once, by hand:** the full check of the 2 km tile finds no issue. It takes 45 s.
- **15 programs pass,** in 39 s: `test_skeleton_warm`, `test_face_skeleton`, `test_face_tess`, `test_face_interior`, `test_tess_cache`, `test_tess_cache_small`, `test_tess_refresh`, `test_topo_regions`, `test_region_nesting`, `test_region_precheck`, `test_validate_heightfield`, `test_validate_surfaces`, `test_edit_surfaces`, `test_edit_curves`, `test_containers`.

## What isn't tested

- **The long tests** `test_road_terrain`, `test_daylit_road` and `test_tess_cache_road`. They bear on this change and run in CI.
- **Other compilers and the sanitizers,** also the one that looks for races. CI does that.
- **Memory** wasn't measured.

## For stage 2

- **`warm()` first.** Code that reads many faces of a curved body should call `Skeleton::warm()`, or `flatten_all` and `prepare_face_points` for some of them. `face_points` and `interior` by themselves still prepare a curve or surface at each call.
- **The full check still does that,** and so does `dcc/complex_spatial.h` for its edges. Both could use the new functions. The plan accepts the full check's time.
- **A body for tests:** `plan_tile` with `blocks = 8` gives a small solid tile that passes the full check, with the default wave of 7 m each 520 m and also with `wave = 3, wave_length = 260`. In stage 1 the second one had only passed the check of faces and edges, and an earlier version of this file said that the full check had passed. Stage 2 ran it (2.7 s, no issue). A test can change the lists before `build_tile` makes the complex.
