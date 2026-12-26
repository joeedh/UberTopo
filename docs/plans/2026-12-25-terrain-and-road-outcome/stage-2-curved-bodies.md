# Plan 7, Stage 2: curved faces in `body` (2026-12-26)

Part of [the outcome](../2026-12-25-terrain-and-road-outcome.md).

**The goal is met.** The type `body` holds curved faces, and a solid tile of 2 km loads in 0.45 s. The plan's goal was 0.7 s. Bodies without curved faces keep their bytes, their hashes and their triangles with normals.

## What is built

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

## What differs from the plan

- **`placed_part.cc` has no refusal.** Only `body.realize` uses it, and that refuses earlier.
- **`face_facts`** wasn't in the plan. It took the area from the corners, which is wrong for a curved face.
- **`build_body` asks for the kind of each surface once.** The question makes all curves of a road, which takes about 4 ms, and each of the 288 faces of the road asked it. Without this the tile loaded in 1.4 s.

## Old bodies and documents

- **How it was checked:** `test_shape_flat_kept` has the hashes, the saved bytes and the meshes of six kinds of bodies, printed with the code from before the change. The normals are part of the mesh's hash, bit for bit, also turned and mirrored.
- The kept texts and the kept documents pass without a change.
- **Nothing pins version 1 of `PlacedMesh`.** The version is only part of the key by which meshes are shared while the program runs. A saved document has no mesh, so it sees no difference.

## For forgedcc

- **It needs no change** [read]. `render/extract/read_mesh.cc` takes the attribute `normal` for each vertex. This wasn't tried, since no op makes a curved body yet.

## Times

`test_shape_curved --times` and `--check`, solid tiles, RelWithDebInfo with clang on the owner's machine.

| 2 km tile, 1,810 faces | |
|---|---|
| `build_body` | 0.39 s |
| Saved | 0.02 s, 2.45 MB |
| **Loaded** (built again, and the bytes compared) | **0.43 to 0.45 s** |
| `build_placed_mesh` | 0.43 s, 393,016 triangles, 11.2 MB |
| `check_body` | 46 s, no issue |

## What is tested

- **`test_shape_curved`** (2 s): a block of ground, solid ground, a road with a bend between two faces of ground, and a road cut at a slant across a joint. Each is built, renamed and named back, saved and loaded, checked in full, and made in groups at two depths. Their hashes and bytes are written down in the test, so CI compares the compilers.
  - Wrong bodies: 17 that `build_body` refuses with a message, three with wrong spaces, one whose spaces can't be found, five that only `check_body` refuses, and six damaged files.
- **`test_shape_curved_mesh`** (1 s): the same bodies and a solid tile of 400 m, placed plainly, turned and mirrored. Normals on the road are within 0.001 rad of the exact ones, and on the tile's ground within 0.02 rad. A solid body's triangles leave no gap. It also has the refusal of `body.realize`, and `body.set_columns`.

## What isn't tested

- **`ubertopo.Generated` with a curved body.** It copies the normals of the mesh. Its tests only have flat faces until stage 3 brings an op that makes ground.
- **Other compilers and the sanitizers.** CI does that.
- **The long tests** `test_road_terrain` and `test_daylit_road`, which bear on the change in `deviation.cc`. They run in CI.
- **A faint line between blocks of ground:** each face has its own normals, so two blocks can differ a little at their border. Nobody has seen a picture yet.

## For stages 3 to 6

- **To make a body:** fill `BodyParts` and call `build_body`. `tests/support/shape_curved.h` shows it: `tile_parts` turns the test tile into `BodyParts`, and `CurvedMaker` makes small bodies.
  - Set `skeleton_tolerance` to 2⁻⁶ m and `edge_tolerance` to 2⁻⁴ m, in steps, as the tests do. The stated tolerance of an edge can't be larger than the second.
  - Call `curves::register_pools(parts.geometry)` first, and make all curves and surfaces of the body in this store.
  - An edge that two faces share is stated once, in either direction. A straight edge without a tolerance isn't stated.
  - A line on a surface is stated for each corner, for the edge that starts there. A straight one (`Segment2`) runs in the direction of the loop.
- **Solid ground:** state one space on the back of all faces, and in `inside` that it is solid.
- **The full check:** `check_body` only if the parameter `check` is `full`. The quick check is `build_body` itself. **It doesn't notice an edge that is off its surface,** or a tolerance that is too small.
- **Messages:** `BodyFault` and `BodyIssue` give the numbers or ids of faces. The op has to add their names.
