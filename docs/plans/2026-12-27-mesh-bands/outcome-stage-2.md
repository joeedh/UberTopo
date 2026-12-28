# Outcome of stage 2: the command that cuts bands

- **The plan:** [2026-12-27-mesh-bands.md](../2026-12-27-mesh-bands.md).
- **Built:** 2026-12-27.
- **Where:**
  - `ops/bands.h` is the operator. `ops/bands_planes.h` works out the places of the cuts, and `ops/bands_find.h` finds the cuts in one face. Neither of these two needs an editor, so the graph can use them later.
  - `Editor::split_edges` (`topo/edit/editor_impl_fractions.h`) is the new primitive.
  - `dcc/complex_cut_bands.h` is the command.
- **How it was measured:** Release builds with clang-cl on Windows, in `double`, while other programs were running.

## What works now

- **`ubertopo.complex.cutBands`** divides every face that a cut crosses, all or nothing, in one undo step. The shape doesn't change. The same call again changes nothing and adds no undo step.
- **Inputs:** `along` with `count` (and `from` and `to`), or `along` with `at`. `keys` or `ids` limit it to some faces. `expectVersion` is as in the other commands.
- **Outputs:** `cuts`, `reach`, `faceIds` with `sourceIds`, `vertIds` and `version`.
  - The pieces of one face are listed next to each other, from the lowest band to the highest.
- **Everything in the plan's table of cases** works or is refused as it says there, also what broke in the pressure test: the sheet closed with `addFace`, turned blocks of rooms, and solids with touched holes.
- **Bent after cutting,** a box and a plate 0.2 thick have the plan's volumes: 0.9936, 0.9996 and 1.0000 of the right one with 4, 16 and 64 bands, twisted by 45°.
  A wall with two windows, bent to a quarter of a circle with 80 bands, keeps its volume to 0.02 %.

## Where the built code differs from the plan

- **The faces are given as `keys` or `ids`,** as in `triangulate`, and not as `elements`.
- **The primitive splits many edges in one call,** each at many fractions. The plan had one edge at a time.
  - All faces round all edges are settled once, before any edge is sorted. With one edge at a time, a face with many crossed edges is looked at again for each of them.
  - The journal keeps the keys that were given, as planned, so replaying doesn't search for free keys again.
- **All faces are halved before any is quartered.** The first version finished one face before it started the next. On a turned box that was very slow (see [Times](#times)).
- **A cut that touches a hole at one corner** divides the face once more, by a diagonal from another corner of the hole. The diagonal can end at another hole or at the outline, whichever is found first.
- **In `float` and quantized meshes** a cut moves to the nearest place that the coordinates can hold. With `count`, the bands can therefore differ in width by a rounding step.
- **Cuts exactly at the two ends of the faces** aren't counted in `cuts`, because nothing is there to cut. If `at` has only such places, the call is refused with "no cut meets these faces".
- **A mesh far from its origin** is refused with "after the cuts it can't be told which side of the mesh is solid", and what to do.
  - Ten turned boxes were tried at each distance. At 6,400 times the box's size none was refused, at 64,000 times 3 were, and at 640,000 times all were. A refused mesh is unchanged.

## Changed after it was built

- **Edges and faces that are off by a rounding step** (2026-12-28). Two comparisons mistook the order of points for their order along a line, and calls were refused that should work:
  - `split_edges` refused new corners on an edge that leans by a rounding step or a few (`NotOnEdge`). Such edges come up when a plate with a round hole is cut in one direction and then in the other.
  - The way round a hole could go through a corner of another hole on a face whose corners are off its plane by a rounding step. The cut was then refused with `NotProjectable` or `HoleOnChord`.
  - The cuts and keys of calls that worked before are the same. The [debugging guide](../../debugging/numerics.md#cutbands-refuses-a-side-that-looks-upright) has the causes.
- **No empty undo step** (2026-12-28). The same call again used to leave a step that changed nothing, and what could be redone was lost. `ubertopo.complex.triangulate` did the same on a mesh of triangles.
  - coredcc now lets a command say that it changed nothing (its `docs/embedding.md`, "Runs that changed nothing"). Such a call succeeds and returns its outputs, and the history stays as it was.
  - The two commands say it only if the call added no transaction to the journal and the complex still has the version it had (`EditSession::changed_nothing`, `dcc/edit_command.h`). Empty lists in the outputs aren't the test.

## Times

| What, in one call | Cut | Of that, the check at the end | Redo |
|---|---|---|---|
| Box, 15 cuts | 0.02 s | | |
| Face with 20 × 20 square holes on both ends of a block, 100 cuts, 5,204 pieces | 4.4 s | 3.1 s | 1.7 s |
| The same with diamond holes that 40 cuts touch at their corners | 2.0 s | 1.0 s | 1.1 s |
| Plate of 20,400 faces, 150 cuts, 50,500 pieces | 28 s | 22.5 s | 7.5 s |
| Bar with 200 sides, 100 cuts, 20,200 pieces | 8.1 s | 4.8 s | 4.4 s |
| A hole with 1,000 corners, 100 cuts | 0.7 s | | |
| Box of 4 × 4 × 10, 1,000 cuts | 5.3 s | 4.7 s | 0.8 s |
| Box of 100 × 100 × 1, 1,000 cuts | 8.7 s | 8.0 s | 0.9 s |
| The same, turned | 15.9 s | 5.7 s | 10.4 s |

- **Undo** took less than 0.35 s everywhere, and the same call again at most 0.1 s.
- **Most of the time is the check for crossing faces,** as the plan expected. Skipping it for faces that are exactly flat would help most, and is still left for later.
- **Turned meshes were much slower to cut** when this was measured, because their faces are flat only except for rounding. A split then sorted all edges of both halves again and triangulated the faces beside them.
  - Since then the edges are sorted once, after all cuts. The [plan for it](../2026-12-27-turned-cuts.md#times) has the new times: most turned meshes take about 1.1 to 2.5 times as long as before the turn, and the worst one 4.5 times, because of the check for crossing faces.
  - One face after another: 100 cuts through a turned box took 2.5 s and 200 cuts 16.9 s, almost seven times as long. More weren't tried.
  - All faces halved together: 0.36 s for 100, 1.0 s for 200, 3.1 s for 400 and 15.9 s for 1,000.

## Tests

| Test | What it covers |
|---|---|
| `test_edit_fractions` | the primitive: points, values, keys that are taken, undo, redo and refusals |
| `test_ops_bands` | the table of cases, 30 random prisms with holes, 20 × 20 holes with 100 cuts, touched holes, blocks of rooms, a sheet that was closed again |
| `test_ops_bands_long` (label `long`) | the same with 200 random prisms |
| `test_ops_bands_bend` | twist and bend with their volumes, all kinds of values, solid and empty marks, `float` and quantized meshes, things in the way of a cut, wrong calls |
| `test_dcc_cut_bands` | the command: every input and output, one undo step, none for a call with nothing to cut, wrong calls and their messages, a twist with `setPositions` and `split`, saving, loading and cutting again, meshes far from their origin |

- Each accepted cut in `test_ops_bands` is checked for: a valid mesh, the same volume and the same area of each face, no face across a cut, the same keys for faces given in another order, exact undo and redo, and no change by a second call.

- **Run on one machine only,** with clang-cl: these tests and those of the editor, the splitting and the commands that share code with them. All other tests were compiled there, and CI runs them.
- **The long run** passed before the random prisms were divided into a short and a long run. The code of the operator hasn't changed since.

## Not tested

- Pictures, drags and objects that refer to a cut face, which need forgedcc.
- The same keys on Linux and Windows were not compared. Every sort has a rule for equal elements, and no unordered map decides an order.
- Times on other machines, and of `float` and quantized meshes.

## For stage 3 (forgedcc)

- The command takes numbers only. Turning a point `[x, y, z]` in `from`, `to` or `at` into a distance is the helper's work: the point's scalar product with the direction, divided by the direction's length.
- `count` and `at` are optional and aren't remembered between calls.
- The guide should say: holes first, then bands, then one `setPositions` with `split`.
