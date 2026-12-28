# Plan 8, stage 9b: faster updates of a document's block

## Result

- **Remedies A and B of [stage 9](stage-9-proof.md#remedies-for-the-block) are built.** On the tile of 2 km, medians of 5 runs of the measurement:

| | Before | After | Rough trial | Goal | Stop |
|---|---|---|---|---|---|
| First update | 2,504 ms | 2,374 ms | | | |
| Another limit for the noise | 622 ms | **391 ms** | 377 | 400 | 800 |
| Another shape of the oaks | 491 ms | **265 ms** | 255 | 400 | 800 |
| The road moved | 1,346 ms | **1,241 ms** | 1,210 | about 1.2 s is accepted | |

- **The noise meets its goal only just.** On a busy machine it takes longer: one of the five runs had 687 ms, and 888 ms with the old code.
- **The kept triangles take 9.5 MB** for this tile.
- No hash, id, draw key, kept text or drawn result changed.

## What is built

### A: a block keeps triangles

| File, in `source/ubertopo/` | What it has |
|---|---|
| `shape/draw/kept_triangles.h` | `KeptTriangles`: the bodies whose triangles are kept |
| `shape/draw/placed_mesh.h` | `build_placed_mesh` takes over triangles from there, and adds new ones if it succeeds |
| `dcc/proc/generators.h` | `Generators` has one `KeptTriangles` for its document. After an update it drops the bodies that no block shows |

- **What is kept:** the triangles of all faces, the numbers of the materials that the body uses, and its surfaces prepared for normals.
- **What isn't kept:** everything that depends on where and how a body is shown. That is its place, its size, whether it is mirrored, its material as a placed part, its names and whether it is a copy. This is worked out for every mesh as before, so no key has to contain it.
- **There is no setting for the quality of the triangles.** If one is added, it has to become part of what is compared.
- **"The same body" means the same object in memory.** A body never changes after it is made. The kept triangles hold a reference to it, so its memory can't be freed and used for another body.
- **An equal body that was made again counts as another one.** Its triangles are then made again, which is slower but never wrong. The hash of the content isn't used. The cache of the ops normally returns the same object, so it would rarely help.
- **From 2,000 triangles on.** Smaller bodies are made faster than it is worth keeping them. Bodies drawn as copies are never kept.
- **An update that fails adds nothing.** A failed block shows nothing, so its triangles are dropped, unless another block shows the same body. The next update that works makes them again.

### B: the road in parallel

- **Feet of the slopes** (`gen/road/fit/foot.cc`): the samples are looked at in chunks of 64. Each sample writes to its own place.
- **Which fault is reported:** the search for the first fault runs afterwards on one thread, as before. It goes along the right side first and then along the left.
- **Surfaces** (`shape/draw/surface_normals.cc`): all curved surfaces of a body are prepared side by side, and stored in the order in which the faces use them.
- **The way of running in parallel** is `topo::for_each_pulled`, which the project already has. If a worker of the pool calls it, it runs on that worker alone. So a parallel run inside another one can't wait for itself.

## What differs from the plan

- **One store for each document and not for each block.** Two blocks with the same body share its triangles.
- **The bodies are compared in memory and not by their hash.** The task allowed either.
- **Moving the road saves 105 ms and not the 130 of the rough trial.** `corridor.fit` takes 248 ms instead of 333, and the mesh with the copies 358 instead of 383.

## Times

Release, clang-cl, 16 threads. The old and the new program ran in turns. In ms.

### The block on 2 km

Medians of 5 runs, each of which has the median of 5 updates.

| | Run before | Run after | Mesh and copies before | After |
|---|---|---|---|---|
| Another limit for the noise | 242 | 241 | 376 | 149 |
| Another shape of the oaks | 116 | 115 | 372 | 147 |
| The road moved | 969 | 885 | 383 | 358 |

- For the noise and the oaks, the rest of "mesh and copies" goes to reading the rows and listing 39,744 copies.

### The terrain tile with a road (plan 7)

| `test_proc_terrain_proof`, medians of 5 runs | Before | After |
|---|---|---|
| The first run | 1,102 | 991 |
| A number of the road | 905 | 790 |
| The ground | 1,056 | 936 |

| `test_road_place_large`, one run each | Before | After |
|---|---|---|
| `corridor.fit`, smooth hills | 406 | 320 |
| Triangles and normals, smooth hills | 268 | 256 |
| `corridor.fit`, bumps | 809 | 714 |
| Triangles and normals, bumps | 992 | 942 |

### What mustn't get slower

| | Before | After |
|---|---|---|
| Facade, 1,000 walls, one width changed (2 runs) | 35.0 and 37.1 | 34.0 and 36.7 |
| Facade, 4 walls, one width changed (2 runs) | 0.96 and 0.96 | 0.92 and 0.97 |
| Building with 30 storeys in a document, a door moved (4 and 3 runs) | 31.7 to 36.6 | 32.7 to 37.2 |
| Power line of 40 km, first update without copies (3 runs) | 346 to 366 | 351 to 359 |
| 2,000 posts as copies (3 runs) | 8.1 to 9.3 | 8.7 to 9.9 |

- The differences are within what the machine varies by. Three runs that were clearly disturbed by other programs are left out: one of the new program for the building, and one of each program for the power line and the posts.

## The goals of section 7

- **The block:** the noise and the oaks are below the goal of 400 ms.
- **The moved road:** without `corridor.fit` (248 ms) and `corridor.place` (323 ms), about 670 ms are left. That is below the stop limit of 0.8 s, as the owner has defined it, but above the goal of 0.4 s.
  - About 145 ms are the stand's own ops, about 160 ms the time outside the ops, and 358 ms the mesh and the copies.
  - The body of the ground is a new one after such a change, so all of its triangles are made again. Remedy C would help there. It isn't built.
- **The graph alone:** the noise took 231 ms and the moved road 289 ms in stage 9 (goal 200). This stage changes nothing about that. Stage 9 says [why](stage-9-proof.md#the-time-outside-the-ops).

## Memory

| Tile | Triangles | Kept | Arrays of the mesh, for comparison |
|---|---|---|---|
| 2 km with its road | 323,762 | 9.5 MB | 8.3 MB |
| 200 m | 4,552 | 0.20 MB | 0.14 MB |

- **How long:** as long as a block of the document shows the body in its mesh. The `update` after which none does frees it.
- During an update after the road moved, the old and the new triangles exist at the same time.
- If nothing is shown any more, the memory is back at exactly the value from before.
- A body whose triangles are kept stays in memory too, even if the cache of the ops has dropped it. That isn't new: the block's mesh holds its bodies anyway.

## Tests

| Test, in `source/ubertopo/tests/` | What it checks |
|---|---|
| `test_shape_kept_triangles` (new) | Meshes with kept triangles against fresh ones, to the last bit, after random changes: bodies that go, come back and are freed, so that their addresses are used again; mirrored and resized ones; copies on and off; meshes that are too large; 1 to 12 threads. Also the memory |
| `dcc/test_dcc_proc_generated_ground` (new) | The same with documents, against a document that was saved and loaded: noise, oaks and road, undo and redo, a block that shows nothing for three different reasons, two blocks with one graph, blocks that are removed, random edits |
| `test_road_threads` (new) | 28 roads, 10 of them with a fault, on 1, 2 and 12 threads and inside another parallel run. Two roads with several faults have to report the same one as the old code |

- **Old code against new code:** 779 hashes of `corridor.fit`, 525 meshes and 70 error texts from 28 tests, from 540 random roads and from the tile of 2 km. All are equal.
  - The output of `test_dcc_proc_generated_kept` had the same lines with one of them in another place. The cause wasn't looked into.
- **Existing tests that ran with the final code,** all passed: `test_shape_curved`, `test_shape_curved_mesh`, `test_road_corridor`, `test_road_place`, `test_dcc_proc_facade`, `test_shape_placed_mesh`, `_body_kinds`, `_flat_kept`, `_wire_kept` and `_wire_list`, and `test_dcc_proc_generated` with `_kept`, `_copies`, `_sizes`, `_picking` and `_spaces`.
- **The other tests of roads, stands and blocks** ran with the new code before the last clean-up of comments and long lines, and passed. They are among the 28 tests above.

### Faults on purpose

| Fault | Found by |
|---|---|
| Kept triangles don't hold their body | `test_shape_kept_triangles`. The test with documents doesn't find it |
| Bodies that nobody shows are kept | Both tests of remedy A |
| `Generators` never drops anything | `_generated_ground` |
| The triangles of another body are returned | Both tests of remedy A |
| Bodies drawn as copies are kept too | `test_shape_kept_triangles`, after a check was added for it |
| All surfaces are prepared in one place | `test_shape_curved_mesh` |
| A chunk leaves out its last sample | `test_road_threads`, `test_road_corridor` |
| Feet are stored in the order in which threads finish | `test_road_threads`, `test_road_corridor` |
| The left side is searched for faults first | `test_road_threads`, `test_road_corridor` |
| All threads share one variable for the foot | **Not found.** The compiler kept its values in registers, so nothing went wrong in this build. The thread sanitizer should find such a fault |

## What wasn't checked

- **The sanitizers,** cl, gcc, Linux and debug builds. Only CI runs those.
- **Updates that are cancelled:** `Generators` has no way to cancel one. Updates that fail are tested.
- **Meshes built on several threads at the same time from the same bodies.** The count of references to a body is for one thread only, as before this stage. One `KeptTriangles` belongs to one thread too.
- forgedcc with this version. Nothing that it calls has changed.
