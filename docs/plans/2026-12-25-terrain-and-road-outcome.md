# Procedural plan 7, a terrain tile with a road: outcome

- **Status:** stages 1 to 4 of 7 are built (2026-12-26), on the branch `procedural/terrain-road-plan`. It isn't merged.
- The plan is [2026-12-25-terrain-and-road.md](2026-12-25-terrain-and-road.md).

## Stage 1: curves and surfaces are prepared once (2026-12-26)

**The goal is met.** The 2 km tile with a road builds in 0.4 s instead of 6.3 s, and the plan allowed 1 s. No result changed.

### What is built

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

### Why it is safe

- **Lifetime:** a prepared curve or surface can point into the complex's geometry store, which the next edit may move. So it lives only until the function that made it returns. Edits, undo and the journal can't meet one.
- **Threads:** the threads only compute points. One thread then numbers them, in the order of the rows. So the ids don't depend on the number of threads.
- **Faults:** a curve or surface that is missing or of the wrong kind gives no points, as before. Validation reports it, in code that this stage didn't touch.
- **After `freeze()`,** `prepare_face_points` stops the program if a face is missing, as `face_points` does.

### What differs from the plan

- **Nothing in the result.** The prototype kept every curve until the end. The built version keeps only shared ones.
- **The tile isn't the prototype's.** It has 1,810 faces, 3,796 edges and 393,016 triangles, where the prototype had about 1,800 faces and 387,000 triangles. The times before the change agree with the plan's.

### Times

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

### What is tested

- **`test_skeleton_warm`** (6.5 s) compares positions, ids, owners and failed edges, bit for bit, with a skeleton that is read one edge and one face at a time, at 1, 2 and 8 threads. It also compares the triangles with `FaceTess`, and the spaces at 1 and 8 threads.
  - Shapes: a solid tile and a sheet of 400 m, a road's sheet, a sheet on a heightfield, a strip and wires with arcs in all three kinds of coordinates.
  - Wrong inputs: a missing surface, a missing curve, a curve as a surface, a surface as a curve, an empty range. The issues of the full check are written down in the test.
  - An edit of all curves and surfaces, its undo and its redo, each against a cache built from nothing.
- **Once, by hand:** an earlier form of this test was also built with the old library. A digest over all points, ids, triangles, spaces and issues was the same. So were the benchmark's digests for the tiles of 400 m and 2 km.
- **Once, by hand:** the full check of the 2 km tile finds no issue. It takes 45 s.
- **15 programs pass,** in 39 s: `test_skeleton_warm`, `test_face_skeleton`, `test_face_tess`, `test_face_interior`, `test_tess_cache`, `test_tess_cache_small`, `test_tess_refresh`, `test_topo_regions`, `test_region_nesting`, `test_region_precheck`, `test_validate_heightfield`, `test_validate_surfaces`, `test_edit_surfaces`, `test_edit_curves`, `test_containers`.

### What isn't tested

- **The long tests** `test_road_terrain`, `test_daylit_road` and `test_tess_cache_road`. They bear on this change and run in CI.
- **Other compilers and the sanitizers,** also the one that looks for races. CI does that.
- **Memory** wasn't measured.

### For stage 2

- **`warm()` first.** Code that reads many faces of a curved body should call `Skeleton::warm()`, or `flatten_all` and `prepare_face_points` for some of them. `face_points` and `interior` by themselves still prepare a curve or surface at each call.
- **The full check still does that,** and so does `dcc/complex_spatial.h` for its edges. Both could use the new functions. The plan accepts the full check's time.
- **A body for tests:** `plan_tile` with `blocks = 8` gives a small solid tile that passes the full check, with the default wave of 7 m each 520 m and also with `wave = 3, wave_length = 260`. In stage 1 the second one had only passed the check of faces and edges, and an earlier version of this file said that the full check had passed. Stage 2 ran it (2.7 s, no issue). A test can change the lists before `build_tile` makes the complex.

## Stage 2: curved faces in `body` (2026-12-26)

**The goal is met.** The type `body` holds curved faces, and a solid tile of 2 km loads in 0.45 s. The plan's goal was 0.7 s. Bodies without curved faces keep their bytes, their hashes and their triangles with normals.

### What is built

- **`curves/deviation.cc`:** the proof for a straight edge on a road looks at each side of a joint by itself. The commit is `fd34055`, and `test_curves_deviation` tests it, also with edges that have to be refused.
- **`BodyParts`** (`shape/body.h`) states these things, and `build_body` writes them into the complex:
  - the surface of a face, and whether the front of the face is the back of the surface
  - the curve of an edge with its range, and a tolerance, which a straight edge can have too
  - for each corner of a face the line on its surface, for surfaces that need one. A `road3` needs them, a heightfield doesn't
  - `geometry`, the store with the curves and surfaces
  - the two tolerances for the whole body, `skeleton_tolerance` and `edge_tolerance`. 0 means the default
- **`shape/body_curves.*`,** new: the way of all this into the complex and out of it, and `check_body`, the full check. It says what is wrong in a sentence, and gives the ids of the faces.
- **Renaming:** when an edge changes its direction, its range and its lines on surfaces are turned too.
- **Refused by `build_body`,** each with its own message: wires and curved faces in one body, a missing line, a line of the wrong kind, a tolerance that is too large or isn't a number, an edge that is stated twice or that no face has.
- **A failed build** of a body with curved faces gives the reason of `build_regions`, such as `TouchingShell`. It doesn't name the faces, since only the full check could find them.
- **`body_bytes`** counts samples, roads and curves. The estimate for the 2 km tile is 4.9 MB, 2% above what is allocated.
- **`PlacedMesh`** has a normal for each vertex, `normals`, and is at version 2. `ubertopo.Generated` passes them on. In a flat face every corner has the face's normal. In a face with a surface it is the mean of the normals of the face's triangles around the corner, weighted by area.
- **`face_facts`** (`area` and `normal` of a face for hosts) uses the drawn triangles if the face is curved.
- **`body.realize`** refuses a body with curved faces or edges, or with a tolerance, and says why. No other op reads the faces of a body: `body.set_columns`, `switch.body` and `proto.make.body` keep the curves, and all ops that change faces take a `shape`, which can't have curves.

### What differs from the plan

- **`placed_part.cc` has no refusal.** Only `body.realize` uses it, and that refuses earlier.
- **`face_facts`** wasn't in the plan. It took the area from the corners, which is wrong for a curved face.
- **`build_body` asks for the kind of each surface once.** The question makes all curves of a road, which takes about 4 ms, and each of the 288 faces of the road asked it. Without this the tile loaded in 1.4 s.

### Old bodies and documents

- **How it was checked:** `test_shape_flat_kept` has the hashes, the saved bytes and the meshes of six kinds of bodies, printed with the code from before the change. The normals are part of the mesh's hash, bit for bit, also turned and mirrored.
- The kept texts and the kept documents pass without a change.
- **Nothing pins version 1 of `PlacedMesh`.** The version is only part of the key by which meshes are shared while the program runs. A saved document has no mesh, so it sees no difference.

### For forgedcc

- **It needs no change** [read]. `render/extract/read_mesh.cc` takes the attribute `normal` for each vertex. This wasn't tried, since no op makes a curved body yet.

### Times

`test_shape_curved --times` and `--check`, solid tiles, RelWithDebInfo with clang on the owner's machine.

| 2 km tile, 1,810 faces | |
|---|---|
| `build_body` | 0.39 s |
| Saved | 0.02 s, 2.45 MB |
| **Loaded** (built again, and the bytes compared) | **0.43 to 0.45 s** |
| `build_placed_mesh` | 0.43 s, 393,016 triangles, 11.2 MB |
| `check_body` | 46 s, no issue |

### What is tested

- **`test_shape_curved`** (2 s): a block of ground, solid ground, a road with a bend between two faces of ground, and a road cut at a slant across a joint. Each is built, renamed and named back, saved and loaded, checked in full, and made in groups at two depths. Their hashes and bytes are written down in the test, so CI compares the compilers.
  - Wrong bodies: 17 that `build_body` refuses with a message, three with wrong spaces, one whose spaces can't be found, five that only `check_body` refuses, and six damaged files.
- **`test_shape_curved_mesh`** (1 s): the same bodies and a solid tile of 400 m, placed plainly, turned and mirrored. Normals on the road are within 0.001 rad of the exact ones, and on the tile's ground within 0.02 rad. A solid body's triangles leave no gap. It also has the refusal of `body.realize`, and `body.set_columns`.

### What isn't tested

- **`ubertopo.Generated` with a curved body.** It copies the normals of the mesh. Its tests only have flat faces until stage 3 brings an op that makes ground.
- **Other compilers and the sanitizers.** CI does that.
- **The long tests** `test_road_terrain` and `test_daylit_road`, which bear on the change in `deviation.cc`. They run in CI.
- **A faint line between blocks of ground:** each face has its own normals, so two blocks can differ a little at their border. Nobody has seen a picture yet.

### For stages 3 to 6

- **To make a body:** fill `BodyParts` and call `build_body`. `tests/support/shape_curved.h` shows it: `tile_parts` turns the test tile into `BodyParts`, and `CurvedMaker` makes small bodies.
  - Set `skeleton_tolerance` to 2⁻⁶ m and `edge_tolerance` to 2⁻⁴ m, in steps, as the tests do. The stated tolerance of an edge can't be larger than the second.
  - Call `curves::register_pools(parts.geometry)` first, and make all curves and surfaces of the body in this store.
  - An edge that two faces share is stated once, in either direction. A straight edge without a tolerance isn't stated.
  - A line on a surface is stated for each corner, for the edge that starts there. A straight one (`Segment2`) runs in the direction of the loop.
- **Solid ground:** state one space on the back of all faces, and in `inside` that it is solid.
- **The full check:** `check_body` only if the parameter `check` is `full`. The quick check is `build_body` itself. **It doesn't notice an edge that is off its surface,** or a tolerance that is too small.
- **Messages:** `BodyFault` and `BodyIssue` give the numbers or ids of faces. The op has to add their names.

## Stage 3: ground (2026-12-26)

**The goal is met on smooth ground.** A graph makes a solid tile of 2 km from a grid of heights in a document, and `ubertopo.Generated` shows it. `terrain.body` takes 0.31 s, and the goal was 0.4 s. **On rough ground it takes 0.9 s,** see [the times](#times-of-stage-3). [procedural-terrain.md](../design/procedural-terrain.md) is the start of a guide.

### What is built

- **`gen/terrain/`,** the target `ubertopo_terrain`, without coredcc: the type `terrain` and the ops `terrain.grid`, `terrain.body` and `ground.height`. The surface is made once, and the ops share it.
- **`gen/all_ops.h`:** `generators::add_all_ops` adds the ops of `shape/` and these. The kit and the tests use it. `shape::add_all_ops` stays for hosts without generators.
- **The block `ubertopo.Heights`** (`dcc/proc/height_block.*`) with the commands `ubertopo.heights.new` and `ubertopo.heights.set`. Its payload has version 1. coredcc lacked nothing.
- **When a graph runs again:** `ubertopo.Generated` now remembers the stamps of the heights that its graph used. Before, only a change of a graph made it run again.
- **Normals from the surface** (`shape/placed_mesh.cc`), so `PlacedMesh` is at version 3. The first pictures showed a line at every border of two blocks. Faces on a `road3` still have the mean of their triangles' normals.
- **Ground that is steeper than 45°:** the full check refused a block whose larger part was steeper. A face with a heightfield is now always projected along z (`Builder::prefer_axis`). This is a small change in `topo/`. Bodies without curved faces don't use it.

### What the pictures show

Tiles of 400 m and 2 km, drawn with `forgedcc.node`:

- **Lines between blocks:** none any more, also close by and in light from 7° above the horizon. The same tile with one single block looks the same: before the change 40,564 of a million pixels differed from it by more than 2 of 255 steps when seen from above, and now 3,059.
- **The cut view** shows solid earth below the ground, as one closed area. There are no warnings.
- **Dark marks on the ground in `inspect` pictures:** forgedcc draws outlines on slopes inside the blocks. The likely reason [read]: `lines.slang` takes the flat triangles of 5 m with their smooth normals for steps in depth. `studio` pictures don't have them. This is for forgedcc.

### What differs from the plan

- **The class of the space:** `terrain.body` can't store `earth` as a class, because a body keeps only an id and "solid" for a space. The id is made from that name.
- **More is refused:** ground that goes below the bottom, or above 8,192 m, *between* the samples. This happens only where neighbouring samples differ by many metres.
- **The samples are shared** between the document's grid and the run, and between the ops. A body has its own copy, 1.4 MB for 2 km, because its geometry store owns what it holds.
- **The guessed ops for G3** in the tests keep their names. They are in a table of their own, so nothing collides.

### Times of stage 3

`test_terrain --times` and `test_dcc_proc_heights --times`, RelWithDebInfo with clang on the owner's machine. The tile is 2 km with 421 x 421 samples.

| | Goal | Smooth hills | Bumps of up to 0.6 m between neighbours |
|---|---|---|---|
| `terrain.grid` and `terrain.body` | 0.4 s | **0.31 s** | **0.93 to 0.96 s** |
| Triangles and normals | 0.5 s | **0.31 to 0.34 s** | **1.27 s** |
| The body, loaded | 0.7 s | 0.27 s | not measured |
| The body, saved | 2.7 MB | 2.2 MB | not measured |

- **Rough ground misses the goals** because edges and faces need more points. The heights in the pictures, with hills from 40 m to 900 m wide, took 0.39 s and 0.42 s.
- **In the document:** the block takes 1.7 MB and 3 ms, a changed sample 2 ms and 368 bytes of undo, all samples 6 ms and 2.8 MB. An update without a change takes less than 1 µs. Saving takes 77 ms and 1.4 MB, loading 8 ms.

### What is tested

- **`test_terrain`** (2 s): bodies of three sizes with hashes and bytes, the full check, closed borders, ids when heights and block sizes change, steep ground, all refusals of `terrain.body`, saving, damaged files, `find_ground_faces`.
- **`test_terrain_ops`** (1 s): heights and normals against a second formula, refusals of the three ops, sharing between ops, groups, and a power line of G2 on the ground with `ground.height` and `place.offset`.
- **`test_dcc_proc_heights`** (1.4 s): the commands and what they refuse, undo, two graphs with one grid, a deleted grid, saving and loading, damaged files, copies, and the same hash as without coredcc.
- **`test_shape_curved_mesh`** now asks that blocks have the same normals where they meet, within 0.002 rad of the exact ones. It was 0.02 to 0.3 rad before.

### What isn't tested

- **Other compilers and the sanitizers.** CI does that.
- **Full check of the 2 km tile** from `terrain.body`. The full check ran on small tiles.
- **Pictures** aren't compared by a permanent test. forgedcc could have one.
- **Real height data.** All heights came from formulas.

### For stages 4 to 6

- **`ground.follow` (4):** read `Terrain::field()` with `curves::HeightfieldView`. It is in steps, and so are its heights. `Terrain::spacing()` is in metres. `terrain_ops.cc` shows how `ground.height` names a row whose place is outside.
- **`corridor.fit` (5)** gets the same field without a copy.
- **`corridor.place` (6):**
  - `shape::parts_of` and then `find_ground_faces(parts, terrain, faces, why)` give the blocks, sides, bottom, corners, surface and space. It refuses a body that isn't of `terrain.body`, has a road, or is of another terrain. Its reason goes on after the name of the input.
  - `append_side` makes the corners of a side again.
  - The surface is already in `parts.geometry`, so use `faces.surface` and don't add another one.
- **Normals on roads:** two pieces of lane or slope can show a line where they meet, as blocks did. `bent_normals` in `placed_mesh.cc` is the place for that. It needs the place of a corner on the `road3`. Look at the first pictures in low light.
- **Ground that a road cuts** is no problem for normals, since they depend only on x and y.

## Stage 4: the road's line (2026-12-26)

**The goal is met.** The type `curve` can have bends and a height profile, and stations stand along them. Straight paths keep their bytes, their hashes and their stations. The [guide](../design/procedural-terrain.md#the-line-of-a-road) says how to use it.

### What is built

- **Bends** (`shape/bends.*`, `shape/path.*`): the kind of run `Bend` = 2, which is a transition, an arc and a second transition. The path has a point at the start and at the end of each bend, `KEY/in` and `KEY/out`. Between them it follows the exact curve.
- **`curve.alignment`, `curve.profile`** (`shape/alignment_ops.cc`, `shape/heights.*`) and **`ground.follow`** (`gen/terrain/follow.*`), with all refusals of [ops.md](2026-12-25-terrain-and-road/ops.md#the-roads-line).
- **`curve.stations`** works along bends with all its options. Its own code is the same: `shape/measured.h`, from which it takes places and directions, now knows bends and profiles.
- **`find_crossing`** says where a path enters the tile and where it leaves. It refuses a path that is closed, begins or ends inside, never enters, enters more than once, or runs along the edge for more than 1 m where it should cross it. Less than 8 mm on either side counts as on the edge. A path may touch the edge from inside, go through a corner, and begin or end exactly on the edge.
- **`make_road_line`** (`shape/road_line.*`) gives the line in the form that `curves::build_road` takes, for stage 5.

### Who reads a path

| Op | What it does with a bend or a profile |
|---|---|
| `curve.stations` | Follows both |
| `sweep` | Refuses both: `the path has a bend, "b", and only a path of straight runs can have a shape along it` |
| `curve.profile`, `ground.follow` | Take bends, and replace a profile that is there |
| `switch.curve` | Passes the curve on |
| `wire.span`, `place.*` | Get rows with frames and never a path. Tests: posts beside a curved line, and the poles and wires of G2 along an S-curve |

### What differs from the plan

- **A third column, `turn`,** besides `radius` and `transition`. Without it the angle would have to be calculated from the points, with rounding.
- **The profile isn't a column of the points.** Its rows have their own distances, so the path has them as a table of its own, behind its points in the saved form.
- **`sweep` refuses a profile too,** as it would build straight tops between the points.
- **Two bends that overlap by less than a step** (0.12 mm) also share a point. Otherwise rounding would decide whether a line with touching bends is refused.
- **A transition shorter than a step** counts as 0.
- **At the first and the last point** the radius and the transition don't matter, as there is no bend.
- **A profile** has to begin and end with the curve to 0.5 mm, and its rows have to be at least 1 cm apart.
- **`ground.follow`** needs a `spacing` of at least 1 m, and at least 1 m of the curve inside the tile. It also refuses ground on which the line would be steeper than 25%.

### Do straight paths keep every bit

Yes. `test_shape_path_kept` has the hashes of paths, their saved bytes and their stations, from every way of making them. The test was written and committed before the change (`1ec7193`), and passes since without an edit. The kept texts and the kept documents pass without a change too.

### Found on the way

- **A damaged file could stop the program for 20 s,** and so could such a number from a user: with a transition of less than about 10⁻³⁰⁶ m, `Cesaro2::make` takes that long to give up. This is why a transition is 0 or at least a step ([debugging guide](../debugging/numerics.md#reading-a-damaged-path-takes-20-seconds)). `curves/` itself isn't changed.

### What is tested

- **`test_shape_bends`** (0.3 s): places, directions and lengths against a numerical integration of the curvature, to 0.1 µm. Where bends touch, the bound is 0.5 mm, as up to a step is left out there.
  - 300 random lines with radii from 7 to 1,000 m and turns to 155°: 207 are made, 185 of them with bends that touch. 93 are refused, each for a reason that the second calculation gives too.
  - The curvature has no jumps where there is a transition. All options of the stations. Refusals, saved forms, damaged files, renaming, groups at two depths.
- **`test_shape_lines`** (0.1 s): profiles without corners, a changed height that changes two gaps on each side, `make_road_line` with `build_road`, `sweep`, posts, and the power line.
- **`test_terrain_follow`** (0.1 s): crossings on, along and through the edge and the corners, 500 random straight lines against an exact cut, and the op.
- **`test_dcc_proc_lines`** (0.1 s): ground, line, heights and stations in a document have the hashes of the run without coredcc, also after saving and loading.
- Five hashes are written down, so CI compares the compilers.

### What isn't tested

- **Other compilers and the sanitizers.** CI does that.
- **Random curved lines across a tile.** The random test of `find_crossing` has straight lines only. Curved ones are tested by hand-made cases.
- **A line that crosses itself** isn't refused. `corridor.fit` has to do that.

### For stage 5

- **First `find_crossing(terrain, Measured(path), crossing, why)`,** then `make_road_line(path, beyond, 0x1p13, line, why)`. Both reasons are written for the user, so `corridor.fit` only adds its name.
- **`RoadLine`** has `plan` and `heights` for `build_road`, in steps. A distance d along the path, in steps, is at `begin` + d. `bends` has the key and the middle of each arc.
- **`beyond`** is in metres, on both sides. The curvature of a bend at an end falls to 0 over 24 m, and the grade goes on.
- **A path from `curve.polyline`** works if it is straight. One with a corner is refused, with the key of the point.
- **`half_tile`** gives half of the tile's size in metres.

### For stage 6

- **Names of stations** depend only on their number or on the point before them, as on straight paths. A changed bend leaves the ids and the bits of the stations before it.
- **Beside the road:** `place.offset` shifts along the axes of the whole table. For a shift to the side of the line, use `place.turn` with a frame that has the shift.
