# Marking a space by a point in it

Status: **v2** (2026-12-20), after a pressure test (see "Pressure test"), built the same day (see "As built"). The owner chose (a) for solids
that cross on 2026-12-20: "Go with (a)."

- **Builds on** the [occupancy command](2026-12-20-occupancy-command.md) and
  [region occupancy](2026-12-19-region-occupancy.md) (DEC-028).
- **Read at:** UberTopo `a94828c`, coredcc `a1b0e39` (the pin).

## Why

- forgedcc asked for it on 2026-12-20 (forgedcc `docs/plans/2026-12-20-cut-view-open-rooms.md`, "Second
  request: mark a space by a point in it", commit `baeb77f` on branch `open-rooms`).
- `setOccupancy` names a space by a face and a side. From inside a room, a camera sees through the room's
  walls where their back faces aren't drawn, so `faceAt` names a face of something behind. forgedcc's first
  test marked the neighbouring room that way, and nothing reported an error.
- A script can easily give a point in a room.

**What forgedcc asks:**
- The same marking, with a point in place of a face and a side.
- The description says whether the point is in the complex's coordinates or the world's. Scripts mostly
  have world positions.
- Refused, with nothing changed: a point in the outside, on a face, or too near one to tell.
- A point that several spaces claim (solids that cross) is refused, with a message that says so.
- The answer says which space was marked: one face is enough. forgedcc said the volume is a bonus, to be
  skipped if it costs anything, so it is left out.
- Each refusal says which of these it was, so a script can tell its user what to move.

## The command

`ubertopo.complex.setOccupancyAt`, in `dcc/complex_occupancy.h` beside `setOccupancy`, sharing its column
check, its rebuild and its transaction.

| Input | Kind | Default |
|---|---|---|
| `object` | pointer to a scene object whose data is a `ubertopo.Complex` block | none: required |
| `point` | vec3, **in world coordinates** | none: required |
| `value` | enum `UNKNOWN` 0, `SOLID` 1, `EMPTY` 2 | none: required |

| Output | Kind |
|---|---|
| `face` | pointer to `ubertopo.Face`: a face of the marked space, the one with the smallest persistent id |
| `side` | enum `FRONT` 0, `BACK` 1: the side of `face` that the space is on |

- **World coordinates through an object,** because that is what scripts have. The point is taken to the
  complex's own frame by the inverse of the object's world matrix, at the scene's time (coredcc's
  `computeState(lib, h, time)->world`, as `worldMatrix` in `bind/scene_facades.cc` does), inverted with
  litestl's `tryInverse`. The object's data block comes through `Transformable`, as `core.stroke.apply`
  does (coredcc `tool/stroke_command.cc`). `computeState` is Busy while the scene evaluates, so the command
  can be refused then.
- **The frame origin** is in the matrix for objects made by `ubertopo.complex.newObject`. A host that makes
  the object with `core.object.new` must put it there itself (`complex_object.h`). The description says so.
- **Mirroring:** `side` is relative to the face's normal in the complex. Under a mirroring object matrix,
  the side that looks like the front in the world is the back. The description says so.
- **Curved faces** are answered by their triangulation T(f), as regions are, so a point within the
  skeleton tolerance of a curved face is placed by its triangles.
- A matrix that can't be inverted, or a point that isn't finite, is refused.
- **Not remembered** between runs, as `setOccupancy`'s inputs.
- **The output `face` and `side`** can be passed straight to `setOccupancy` or read with `occupancyFront`
  and `occupancyBack`.

## What it does

Everything that can be refused is refused before the first commit, as in `setOccupancy` (a commit drops the
journal's redo history).

1. **Resolve** `object`, require its data to be a live double complex block, and check the column
   (`check_column`).
2. **Take the point to the complex's frame** (above).
3. **Find a clean complex to ask:** the block's own, if its regions aren't dirty; otherwise a scratch copy
   with `build_regions` (a failure is refused as in `setOccupancy`).
4. **Locate** the point with `FaceQuery::locate` over a face BVH of that complex: the block's
   `face_bvh()`. For the scratch copy it is tried first too: `build_regions` writes no column the tree's
   stamps read, so the copy should be current. Only if `FaceQuery` says `Stale` is a tree built over the
   scratch copy (`FaceBvh::build`, no editor needed). By its status:
   - `OnBoundary` → refused: "the point lies on a face".
   - `InRegion` in region 0 → refused: "the point is outside every space, where it is always empty".
   - `Inconsistent` → refused: "more than one space claims the point, or the spaces are wrong here".
   - `Incomplete` → refused: "a face near the point can't be triangulated".
   - `OutOfRange`, `Stale` → refused with the status's name. `Stale` would be a bug.
5. **Too near a face:** refused if a face's T(f) comes within `eps` of the point: "the point is too near a
   face to tell which side it is on". See "Near a face".
6. **Claimed by several spaces:** `locate`'s `Inconsistent` (step 4). See "Solids that cross".
7. **Name the space:** the near side of the first crossing that `locate`'s segment makes into the found
   region, kept from the walk (a small change to `locate`, or the same walk with `ordered_hits`). Not the
   smallest face id of the region: that walks every side, and the air of a city is one region. A face side,
   not a region row, is carried over steps 8 and 9, because rebuilding keeps every face's row and id
   (checked for `setOccupancy`), while region rows are renumbered. If the face is a sheet's, both sides
   are in the region, and the side the segment reached is output.
8. Then as `setOccupancy` steps 4 to 7: rebuild through the session if the regions are dirty; stop if the
   region already has the value; add the column; set the value in a transaction.
9. **Write the outputs:** the face, as a `StableRef` of the form the rig passes to `setOccupancy`
   (owner the block, key `faces` and the face's id, type `ubertopo.Face`), written with
   `PropValue::ofPointer`, and the side. They are written also when nothing changed.

- **One undo step,** as `setOccupancy`.
- **`canRun`** does steps 1 and 2. It doesn't locate: that can need a rebuild.
- **`target()`** is the object's data block.

## Near a face

The point a script gives is rounded twice before it is located: by the script and by the world-to-local
transform. A point within that error of a face may be put on the wrong side.

- **`eps` = 2^-40 · max(1, |w|∞, |y|∞) · max(1, ‖A⁻¹‖∞)**, where w is the world point, y the local point,
  A⁻¹ the 3×3 part of the inverse and ‖·‖∞ its largest row sum. That is far below any wall a model has: a
  model in metres 4 km from its origin, unscaled, gets about 4 nm.
- **Measured, not proved:** the pressure test compared a pivoting 4×4 inverse with an exact rational solve,
  for scales from 1e-6 to 1e9, shears and translations up to 1e5. The worst error was 1.4e-3 · eps, a
  margin of at least 700. A test repeats this at random against an exact solve.
- **The test** is a new query `FaceQuery::any_within(p, eps)`: does any T(f) triangle meet the cube of
  half-width `eps` about p. It walks the face BVH by box (the blocks' boxes are exact), then tests each
  triangle against the cube with the separating-axis test. Each axis's margin is an absolute bound from
  the coordinate magnitudes (|v − p| and, for the cross-product axes, |e|·|a|), not a fraction of eps, so
  axes that round to almost nothing are still safe and the test errs toward "near". It goes in
  `topo/query/`, run part, with no coredcc.
- **A face without T(f)** whose box meets the cube makes it answer "near", so the point is refused as too
  near rather than guessed.

## Solids that cross

A valid complex has no faces that cross, and then a point lies in one region. forgedcc's models can have
solids that cross in one complex. Nesting then asks one point of a shell which solid holds it
(`regions/region_nesting_impl.h`), so a room that only crosses an L-shaped solid can become a hole in the L.

**What `locate` already does:** for each region, its sum is the winding of that region's sides about the
point, and every region's sides are closed, also when nested wrongly. It answers `Inconsistent` unless
exactly one bounded region winds once (or none). So two solids that cross without being nested are
refused. v1's extra winding check repeated this condition and is dropped.

**What no check at one point can see** (pressure test's example): L = [0,3]²×[0,1] without the notch
[1,3]², and a room R = [0.5,2]²×[0.25,0.75] whose cavity was nested into L.
- A point in both L and R: **R is marked**, with no refusal, although two solids hold the point.
- A point in R outside L (in the notch): **refused** as `Inconsistent`, although one space holds it.
- A point in L outside R: L is marked.

The windings there are those of a valid room inside thick walls. What differs is that R's faces cross L's,
which only a face intersection test sees.

**The choice** (the owner chose (a), 2026-12-20):
- **(a) Accept and document it** (recommended). Faces that cross make a complex invalid (validate reports
  `FaceIntersection`); the command refuses where `locate` sees the error and otherwise trusts the regions.
  The description and forgedcc are told plainly. **Chosen.**
- **(b) Add a check:** intersect the faces of the shells around the point (the found region's shells and
  the outer shells that wind about it), as validate does, and refuse on any crossing. No shell boxes are
  stored, so they would be computed per call; this costs more in time and code, and still doesn't fix the
  nesting.

## Not in this plan

- Fixing the nesting of shells that cross.
- The volume of the marked space.
- A point in the complex's own coordinates. A script without an object can make one with
  `ubertopo.complex.newObject`, or this can be an input later.
- Lattice and float complexes: the adapter registers only the double complex.
- Several points in one call.

## Tests

In `tests/dcc/test_dcc_occupancy.cc`, on the dcc rig:
- A box inside a box (a room with walls): mark the room and the walls by points in them. The output face
  and side name the space, and `occupancyFront` or `occupancyBack` reads the value there.
- An object moved, turned and scaled (also mirrored): the same points in world coordinates mark the same
  spaces.
- One undo step each; undo and redo restore the content hashes, as for `setOccupancy`.
- Refused, with the hash unchanged, each with its own message: outside; on a face; within `eps` of a face
  and just outside it (accepted); a face without T(f) near the point; a matrix that can't be inverted; a
  point that isn't finite; an object without a complex; a missing input.
- On dirty regions: located on the scratch copy, the mark is the same as after a rebuild, and a refusal
  keeps the redo history.
- **Solids that cross:** two boxes that cross in one complex, not nested: a point in both is refused, a
  point in each alone is marked. Then the L and room above, as a fixture, pinning what (a) gives: a point
  in both marks the room, a point in the notch is refused, a point in the L alone marks the L.
- A mirroring object; a sheet face as the output face; Busy while the scene evaluates.
- `any_within` against brute force over all triangles, at random points and at points on and near faces, in
  `tests/topo/` (no coredcc).
- `test_dcc_random` gets the command as one more operation. The rig has no scene or objects today
  (its "moves" are a test command), so the rig gains a scene and an object per complex, as
  `pick_fixtures.h` has; the occupancy tests' `Room` too.
- Each rule above is broken once on purpose, to see that a test fails.

## Pressure test

A fresh agent read v1 against the code (UberTopo `a94828c`, coredcc `a1b0e39`), 2026-12-20, and measured
the transform's rounding with throwaway scripts. It changed no file.

| Claim of v1 | Result |
|---|---|
| Every refusal comes before the first commit, also on dirty regions | Survived |
| A face BVH and a `FaceQuery` can be made over a scratch copy without an editor | Survived |
| A face side carried across the real rebuild names the located region | Survived |
| A winding check per region catches a wrong region from `locate` | **Broke:** it is `locate`'s own condition |
| A wrong nesting leads to a refusal, not a wrong mark | **Broke:** the L and room example |
| Region boxes are stored | **Broke:** only the builder has shell boxes |
| Crossing solids that aren't nested are refused | Survived |
| `eps` covers the transform's rounding | Survived as measured (margin ≥ 700); the formula was ambiguous |
| A separating-axis test with a margin errs toward "near" | Plausible, with margins from the magnitudes |
| A command can get the world matrix and data block, write a face pointer output, take a vec3 input | Survived |
| The frame origin is in the matrix | Only for objects made by `newObject` |
| The random rig takes the command as one more operation | Underestimated: the rig has no objects |

**What changed in v2:**
- The winding check and region boxes are gone. "Solids that cross" says what happens; the owner chose to
  accept and document it.
- The scratch copy uses the block's tree first.
- The output face is the first crossing's, not the smallest id's.
- `eps` and the separating-axis margins are written exactly.
- The description notes objects not made by `newObject`, mirroring and curved faces.
- The rig work is budgeted.

## As built

Built 2026-12-20 on UberTopo `0993fae` with coredcc `d4f718a` (the pin then).

**Where:**
- `dcc/complex_occupancy_at.h`: the command. Registered by `register_complex` (`complex_api.h`).
- `dcc/complex_occupancy.h`: the column check, the rebuild error and the steps after the side is known
  (`occupancy_detail::apply_occupancy`) are shared by both commands now.
- `topo/query/near.cc`, declared in `face_query.h`: `FaceQuery::any_within` and `NearStatus`.
- `dcc/complex_block.h`: `id_key` and `parse_id_key` moved here from `complex_api.h`, beside
  `kFaceStruct`, so the new header can name a face.
- Tests: `tests/test_near.cc`, `tests/dcc/test_dcc_occupancy_at.cc`; the rig gained an object per
  complex, made on first use (`Rig::object_for`, `run_occupancy_at`), and `test_dcc_random` marks
  by points half the times it marks.

**Differences from v2:**
- **The output face** is the first hit of `ordered_hits` from the point to the exit point beyond the
  tree's box, with `start` the located region. A result that isn't `Ok`, or whose first hit doesn't
  come from that region, is refused as claimed by several spaces.
- **Not finite:** coredcc refuses NaN in a vec3 input when it is set, so the command never sees it.
  Infinity reaches the command and is refused there, and so is a world point that overflows on the
  way into the complex.
- **The test's coverage check of partial faults** counts over all four seeds now. Such a fault is
  rare (0 to 5 in a seed's 10,000 steps), and the new operation moved seed 2's random stream to 0.

**Checks run** (clang-cl Release, `build/rel` in a sibling worktree):
- All 137 push-tier tests pass (`ctest -LE long`; `test_blend_mesh` skipped for want of data);
  `test_dcc_random` (full tier) passes all four seeds: 202 marks by point, 50 of them on dirty
  regions, and 1,211 refusals, 17 of them on dirty regions with edits to redo. No point that the
  oracle put inside one region, off every face, was refused for anything but nearness.
- `test_near`: a random city, random tetrahedra (every slant) and grid points, for the three
  coordinate types, against the Euclidean distance to every triangle.
- **Rules broken on purpose: 22, of which 18 are caught.** The four that aren't:
  - `Inconsistent` passed on: still refused, with the same message. The region is then NONE, and
    `ordered_hits` answers `WrongStart`.
  - The block's tree not checked for currency over the scratch copy: it always is, because a rebuild
    writes no column the tree's stamps read. A test pins that, and the fallback build stays for the
    day it doesn't hold.
  - The separating-axis margins removed, or made a fraction of eps: they cover rounding, which
    no test here reaches. They stand on the bound in near.cc's comment, not on a test.

**Not run:** gcc and clang on Linux, and the sanitizer builds. The new tests take under a second in
Release, so they stay in the push tier.

