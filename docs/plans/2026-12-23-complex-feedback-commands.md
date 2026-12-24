# Feedback commands for complexes: thickness's "none", validation and the content hash

Status: **draft 2 (2026-12-23), pressure-tested and revised.** Two parts, each built by its own agent:

1. thickness, thicknessAt and clearance (Gap 1). **Built,** see "As built, part 1".
2. The new commands `validate` and `contentHash` (Gap 2). **Built,** see "As built, part 2".

- **Asked for by:** coredcc's strategy §10 (agents). An agent needs answers it can act on, UberTopo's
  validation, and its content hash.
- **Read at:** UberTopo master `9690290`.
- **Measured** with forgedcc's built addon, whose UberTopo is the same commit, through the commands.
  Everything marked "read" was only read in the code.
- **Overlap with other work:** none.
  - `origin/forgedcc/script-geometry` and `origin/delegated-undo` have no commits beyond master.
  - `origin/ci-clearance-infinite-bound` has one commit, whose patch is already in master. It touches only
    `test_clearance.cc`, which this plan leaves alone.

## Gap 1: thickness gives -1 for a solid 4×3×3 block

### What was measured

Method BALL, `cornerAngle` 120, about 2,000 samples. "Largest sample" is the largest `low` in
`sampleList`, corners included.

| Solid | min | max | ballDiameter | walls / samples | largest sample |
|---|---|---|---|---|---|
| box 4×3×3 | -1 | -1 | 0 | 0 / 2074 | 2.90 |
| box 3×3×3 | -1 | -1 | 0 | 0 / 1944 | 2.87 |
| box 4×3.02×3 | -1 | -1 | 0 | 0 / 1996 | 2.94 |
| box 4×3×2.9 | 2.89 | 2.89 | 2.90 | 12 / 1996 | 2.89 |
| box 4×3×2 | 2.00 | 2.00 | 2.00 | 156 / 2006 | 2.00 |
| box 4×3×1 | 1.00 | 1.00 | 1.00 | 588 / 1990 | 1.00 |
| plate 4×4×0.1 | 0.10 | 0.10 | 0.10 | 1800 / 2046 | 0.10 |
| square bar 10×1×1 | -1 | -1 | 0 | 0 / 2030 | 0.98 |
| 48-sided prism, radius 1, height 4 | -1 | -1 | 0 | 0 / 2086 | 1.91 |
| 48-sided prism, radius 1, height 1 | 1.00 | 1.00 | 1.00 | 240 / 2008 | 1.00 |
| hollow box 4×3×3, walls 0.5 | 0.50 | 0.61 | 0.61 | 1612 / 2066 | 0.61 |
| 3×3×3 block with a 0.2 fin | 0.20 | 0.21 | **0.21** | 434 / 2044 | **2.86** |

The same 4×3×3 block with other options:

| Options | min | max | ballDiameter | walls / samples |
|---|---|---|---|---|
| `cornerAngle` 60 or 89 | 0.09 | 2.99 | 3.00 | 7986 / 7986 |
| `cornerAngle` 91, 120 or 170 | -1 | -1 | 0 | 0 / 2074 |
| `cornersAsZero` | 0 | -1 | 0 | 0 / 2074 |
| `method` RAY | 3.00 | 4.00 | 0 | 2074 / 2074 |

- For the 4×3×1 box and the hollow box, 91 and 120 give the same result. At 60 and 89, `min` falls to
  0.001 and 0.055, because every sample near an edge then counts as a wall.
- **A thin pin is not reported as thin.** A 48-sided prism of diameter 0.05 and height 4, with `target` 0.5:
  - BALL: `min` -1, `thinFaces` empty;
  - RAY: `min` 0.0499, and all 48 sides in `thinFaces`.
- **Cost:** `thickness` with its default 10,000 samples took about 1.9 s on a six-face box on this machine.
- **0 walls depends on `targetSamples`** (found by the pressure test):
  - at 1,000 samples a 4×3.1×3 box has 0 walls, and a 4×3.3×3 box has 6;
  - a 10×1×1 bar has 0 walls at the default, but 184 walls and `min` 1 at `targetSamples` 1050.

### Is it a bug?

- **"No wall" for this block is intended.**
  - The [thickness plan](2026-12-22-clearance-overlap-thickness.md) defines a wall as a sample whose ball also
    touches a face more than `cornerAngle` away, seen from the ball's centre. It leaves corners out of the
    minimum on purpose.
  - On a 4×3×3 block the ball at nearly every point touches a neighbouring side first, at 90°. Only the exact
    centre line of a face reaches the opposite side.
  - A box has walls only where both larger sizes exceed the smallest one, so blocks and bars that are nearly square
    usually have none. A few samples near a centre line can still be walls, depending on `targetSamples`.
- **Three things are faults:**
  1. **The answer looks like a value.** `min` and `max` are -1, the points are (0,0,0) and
     `ballDiameter` is 0. No output has a description. A check like `min < target` calls a thick block too thin.
  2. **The largest ball is wrong.** `thickness.h` says it grows from the sample with the largest low. The code
     (`thickness_impl.h`, the loop that sets `imax`) considers only walls. So the block has no ball, and
     the block with a fin gets the fin's ball, 0.21, although one of its samples has a ball of 2.86.
  3. **The limits of the method aren't stated.** The empty `thinFaces` of the pin reads as "nothing is thin".

### Decision

- **Keep the classification and the default of 120°.** On the solids measured, 91° and 120° gave the same results. Below 90°
  every right-angled edge becomes a wall of nearly zero thickness, which hides the real minimum.
- **Leave an output out when there is no value for it,** in place of -1, 0 or (0,0,0). coredcc already allows this
  (`PropAccess::Optional`), and `minFace` and clearance's faces work that way: a script finds them missing (measured).
  forgedcc's headless plan gives a JSON client `null`.
  - A missing value is still not safe to compare: `undefined < target` is false, which would read as "thick enough".
    So the description and `wallCount` have to say it too.
  - No caller that relies on -1 was found in UberTopo, forgedcc or coredcc.
- **Add `wallCount`,** which the kernel already counts (`Thickness::walls`). 0 explains the missing values.
- **Grow the largest ball from the largest sample of any class.** `grow_ball` checks each step against certified
  distances (read), so a corner is a safe start. `ballDiameter` then answers "how thick is it" for a block, a bar
  or a pin that is on its own.
  - It climbs from one start to a local maximum, so the description says: the largest ball found; a larger one may
    exist.
- **Say in the descriptions what BALL can miss,** and to use RAY for bars and pins. A pin attached to a large block
  is reliably found only by RAY.
  - **It is enough to document this** (owner, 2026-12-23). A new definition of thickness for bars would need a plan of
    its own, because by the ball's angle a bar's side can't be told from the edge of a block.
  - The descriptions must not promise that a bar is never listed in `thinFaces`: at some values of `targetSamples` it is.

### The same fault in clearance and thicknessAt

| Command | Found |
|---|---|
| `clearance` | Without a nearest pair: `distance` is Infinity and both points are (0,0,0). Measured with `maxDistance` 5 and with `threshold` 5, for boxes 46 apart. `distanceLow` is right (46). 8 of 10 inputs and all 9 outputs have no description. |
| `thicknessAt` | `opposite` is (0,0,0) without a contact (read). 3 of 4 inputs and all 9 outputs have no description. |

- **A refusal that can't be acted on.** After `setPositions`, `thickness` is refused with "object: its regions
  are dirty; rebuild them first" (measured). `clearance` shares that check (read). No command is named
  "rebuild".
  - Draft 1 told the caller to run `setOccupancyAt`. That was wrong: it is refused on an open sheet and inside two
    crossing boxes, it adds an undo step, and it states a solid.
  - **Now:** when the regions are out of date and the shape is a solid, the commands rebuild them on a scratch copy
    of the complex, as `setOccupancyAt` does to find its point. The document's complex isn't changed.
- Commands that edit also have undescribed inputs and outputs, and so do the outputs of `listColumns`, `readColumn`
  and `listLayouts`. Those are separate changes, outside this plan.

## Gap 2: validation and the content hash

### What was found

- **Confirmed: neither is reachable** from a command in `dcc/` or a view in `dcc/ts/` (read).
- **It matters.** Edits check only what they touch. `make` accepted two crossing boxes in one complex without an
  error or a warning, and `setOccupancyAt` and `thickness` then ran on it (measured).

**Validation** (`topo/validate.h`, read)

- `validate(k, Global)` runs three layers: links between elements; geometry of each element; intersections and
  regions. A later layer runs only if the earlier ones found nothing.
- It reports a code (52 of them), an element kind and a row, up to 256 issues, and the total.
- Three gaps for an agent:
  - Rows aren't keys, and coedges, loops, face sides, shells and regions have no keys.
  - `FaceIntersection` names only one of the two faces, and `WireCrossesFace` only the wire.
  - Region checks are skipped, without saying so, while the regions are out of date.
- **Its memory isn't bounded** (found by the pressure test, by calculation).
  - `validate_geom.cc`, about lines 414 to 427, files each face in every cell of its bounding box. The cells have the
    mean size of a face.
  - Two sloped 100 m faces that rise 10 m, with 6,000 faces of 0.1 m, need about 2.8e8 cells, roughly 28 GB.
- **Cost:** `docs/debugging/topology.md` records about 515 ms for a road on a terrain and 48 ms for the terrain
  alone. Not measured here.

**Content hash** (`topo::content_hash`, 128 bits)

- **It covers** (read) every stored column of every element: positions, keys, custom columns, UV layouts and
  occupancy. It also covers curve and surface geometry, the coordinate type, the frame's origin, and the flag that
  says whether regions are out of date.
- **It leaves out** object transforms, names, materials (they are on the object) and caches.
- **It depends on** row order and keys, so the same shape built in another way can differ (read).
- Measured, reading the hash that each saved complex ends with:

| Case, against a box 1×2×3 named "A" | Same hash? |
|---|---|
| made again in a new document, and in a new process | yes |
| made with `makeComplex` from the box's arrays | yes |
| saved and loaded, also after stating occupancy | yes |
| undo of an extrude, a move, an added column | yes |
| the object placed elsewhere | yes |
| named "B" | no: keys come from `seed`, which is the name by default |
| named "B" with `seed` "A" | yes |
| another `origin` | no |
| a column added, or occupancy stated | no |
| vertices moved away and back with `setPositions` | no: only the out-of-date flag differs |
| the same, then `setOccupancyAt` on both | yes |
| a box moved inside another and back, then occupancy stated again | no |
| `SOLID` stated, then `UNKNOWN` | no |
| -0 written for 0 | no |

The last three were found by the pressure test. Free rows and slot generations are hashed too, so the hash also depends on
the history of the edits.

- **Across platforms:** meant to be stable (`docs/decisions.md`), and tests pin hashes that CI checks on several
  platforms (read). Only Windows was run. Geometry computed with platform maths functions could still differ.
- **Cost:** not measured alone. Saving a grid of 90,000 faces, hash included, took 1.8 s on a busy machine, which is
  an upper bound.

### Decision: two commands

- One is a check that can take a second and returns a list. The other is a value to compare, used often. Joining them
  would make every comparison pay for a validation.
- Both take only `block`, as `listColumns` does. Both are `NoUndo`, and `block` is `NotRemembered`.
- No input for the level: a partial check would need explaining, and nobody has asked for one.

#### `ubertopo.complex.validate`

- **Description:** "Checks a whole complex: links between elements, some region links and the geometry of each element
  first, then intersections and whether the regions match the faces. Edits check only what they touch, so run this after
  building or editing. A later stage runs only if the earlier ones found nothing, so run it again after a fix. Changes nothing"

| Input / output | Type | Description |
|---|---|---|
| in `block` | pointer | "The complex to check" |
| `valid` | bool | "True if no fault was found" |
| `issueCount` | int | "How many faults were found, including those past the 256 that issues lists" |
| `issues` | list of struct | "The first 256 faults, an intersection once for each pair of faces; empty if there are none" |
| `issues[].code` | string | "The fault's name, such as FaceIntersection" |
| `issues[].message` | string | "What is wrong and what to do, in words, for faults an edit can cause; empty for the others" |
| `issues[].domain` | string | "What key names: verts, edges or faces; empty if no element can be named" |
| `issues[].key` | string | "The key of the faulty element, 32 hex digits; empty if none can be named" |
| `issues[].face` | string | "The key of a second face involved, such as the other face of an intersection; empty if there is none" |

- **Bound the memory first.** Either of these; the builder chooses and says why:
  - run the existing `validate_global_grid` with a filter that lists every face, if it finds the same faults.
    `validate_global` already builds its grid when it is given a filter without one;
  - cap the cells a face is filed in, and test the faces over the cap against all others.
  - The sloped case above becomes a test.
- **Out-of-date regions:** rebuild them on a scratch copy and validate the copy, as thickness and clearance do ("As
  built, part 1"). Then `regionsChecked` isn't needed, and it was dropped from the outputs. If the rebuild fails, report
  that as a fault or a refusal, with `regions_why`'s sentence; don't skip the region checks in silence.
- **From a row to a key** (reuse `issue_of` in `ops/op_support.h`, line 89, and `edit_status_at` in `dcc/edit_command.h`,
  which already do this for live vertices, edges and faces):
  - vertex, edge, face: its own key;
  - coedge: its edge, with its face in `face`;
  - loop and face side: their face;
  - shell and region: a face on them, if one is found.
  - Every link is checked for range and liveness first, because the complex may be broken. If a link is bad, the
    strings are empty.
- **A small kernel change:** `ValidationIssue` gets `uint32_t other_face = NONE`, set where
  `FaceIntersection` and `WireCrossesFace` are added (two places in `validate_geom.cc`, two in
  `validate_grid.cc`).
- **A new function** `validate_code_text(ValidateCode)` beside `validate_code_name`, with the texts in the
  appendix. Only the faults an agent can cause (geometry and intersections) have a text; for the others the code's name
  is enough.

#### `ubertopo.complex.contentHash`

- **Description:** "Gives a hash of everything a complex stores, to tell whether anything in it changed. It isn't a test for
  equal shapes: the same shape reached by other edits can have another hash. Changes nothing"

| Input / output | Type | Description |
|---|---|---|
| in `block` | pointer | "The complex to hash" |
| `hash` | string | "32 hex digits. Equal: the same elements with the same keys, in the same order, with the same positions, columns, UV layouts and occupancy. The object's place, its name and its materials aren't included. Different: something stored differs, which can be only the keys (they come from seed, by default the name), the order, regions left out of date by setPositions, or what earlier edits left behind; the shapes may still be the same" |

- **Why a string:** a script and a JSON client compare it with `==`. A 128-bit integer fits neither, and bytes
  arrive in a different form in each. `id_key()` already writes this form for keys.
- The member `version` can't replace it: it moves on every change, undo included, and only within one process.

## Descriptions for the existing commands

Descriptions that exist and aren't listed stay as they are. **Optional** marks an output that becomes optional.

#### `thickness`

- **Command,** added after its first sentence: "A wall is where the ball also touches a face on the far side. Blocks, bars
  and pins nearly as wide as they are deep usually have none, which can depend on targetSamples: read ballDiameter, or use
  method RAY."

| Input | Description |
|---|---|
| `object` | "An object that shows a complex; its transform may turn, mirror, move and scale uniformly" |
| `side` | "The side of face the solid is on: FRONT is where its normal points. Not used without face" |
| `method` | "BALL: the largest ball inside the solid that touches the sample point. RAY: the distance straight through to the first face, which also measures bars and pins, but isn't certified" |
| `targetSamples` | "About how many points to sample, spread over the surface" |
| `cornersAsZero` | "Count a corner as thickness 0 in min, in place of leaving it out" |
| `samples` | "Also give every sample in sampleList" |

| Output | Description |
|---|---|
| `min` **Optional** | "The smallest wall thickness found, in world units, never above the true one at that point with BALL. If no sample is a wall (wallCount 0) it is absent, or 0 with cornersAsZero, which means neither thin nor thick: read ballDiameter, or use method RAY" |
| `minHigh` **Optional** | "The upper bound of the thickness at minPoint. Absent as min is" |
| `minPoint` **Optional** | "Where min was measured, in the world. Absent as min is" |
| `minOpposite` **Optional** | "The point on the far side of the wall at minPoint. Absent if there is none" |
| `minFace` | "The face minPoint is on. Absent as min is" |
| `max` **Optional** | "The largest wall thickness found. Absent if no sample is a wall" |
| `maxHigh` **Optional** | "The upper bound of the thickness at maxPoint. Absent as max is" |
| `maxPoint` **Optional** | "Where max was measured, in the world. Absent as max is" |
| `ballDiameter` **Optional** | "The diameter of the largest ball found inside the solid, walls or not; a larger one may exist. Absent with method RAY" |
| `ballCentre` **Optional** | "The centre of the ball of ballDiameter, in the world. Absent as ballDiameter is" |
| `thinFaces` | "Faces with a wall thinner than target; empty without a target. BALL can miss thin bars and pins, which have few walls or none: use method RAY for them" |
| `sampleList` | "With samples, each sample: its face's row, its position in the world, its thickness between low and high, and whether it is a wall. Else empty" |
| `sampleCount` | "How many points were sampled" |
| `wallCount` **new** | "How many samples are walls. 0: max is absent, and min too without cornersAsZero" |
| `unconverged` | "How many samples have a loose upper bound, or whose ray hit nothing" |
| `spacing` | "The distance between samples, in world units: a thin spot smaller than this can be missed" |
| `gapKnown` | "False if a curved face's distance from its triangles isn't known, so the results hold for the triangles only" |

#### `thicknessAt`

- Inputs `object` and `side`: as above. `point`: "A point in the world; the nearest point of the solid's boundary, or of face, is measured".

| Output | Description |
|---|---|
| `diameterLow` | "The thickness there, in world units, at least this" |
| `diameterHigh` | "The thickness there, at most this" |
| `point` | "The boundary point that was measured, in the world" |
| `centre` | "The centre of the ball, in the world" |
| `opposite` **Optional** | "Where the ball touches another face. Absent if no contact was found" |
| `oppositeFace` | "The face it touches there. Absent as opposite is" |
| `class` | "WALL: the ball touches the far side, so the diameter is the wall's thickness. CORNER: it touches a neighbouring face first, so the diameter falls to 0 towards the edge and isn't a wall's thickness" |
| `converged` | "False if diameterHigh is only a loose bound" |
| `moved` | "True if the point was on an edge or a corner and was moved a little inside a face" |

#### `clearance` (A shown; B is the same)

| Input / output | Description |
|---|---|
| in `objectA` | "An object that shows a complex" |
| in `faceA` | "With solidA, names the solid: the region on sideA of this face. Else measures this face alone. Absent: the whole complex, or with solidA every region stated Solid" |
| in `sideA` | "The side of faceA the solid is on: FRONT is where its normal points. Used only with faceA and solidA" |
| in `solidA` | "Measure a solid, so that a shape inside it is found (INSIDE)" |
| `status` | "APART: a gap. MEETING: the surfaces meet. CONTACT: a gap of 0 can't be ruled out. INSIDE: one is inside the other, a solid; distance is between their surfaces. BEYOND: farther than maxDistance. UNDER, NOT_UNDER, STRADDLES: closer than threshold, not closer, or too near it to tell" |
| `distance` **Optional** | "The distance between pointA and pointB. Absent if the search stopped without a nearest pair, as BEYOND and NOT_UNDER can: then only distanceLow is known" |
| `distanceLow` | "The distance is at least this" |
| `distanceHigh` | "The distance is at most this; Infinity if no nearest pair was found" |
| `pointA` **Optional** | "The nearest point on A, in the world. Absent as distance is" |
| `faceA` | "The face pointA is on. Absent as distance is" |
| `gapKnown` | "False if a curved face's distance from its triangles isn't known, so the result holds for the triangles only" |

## Files to change

Part 1:

- `source/ubertopo/dcc/complex_thickness.h`, `complex_clearance.h`: optional outputs, `wallCount`, descriptions, the
  rebuild on a scratch copy, and the header comments that describe -1 and zero points.
- `source/ubertopo/dcc/complex_occupancy.h`: `regions_why`, the sentence for regions that can't be rebuilt.
- `source/ubertopo/topo/query/thickness_impl.h`, `thickness.h`: the ball's start.
- Tests, below.

Part 2:

- `source/ubertopo/dcc/complex_validate.h`: **new**, both new commands.
- `source/ubertopo/dcc/complex_api.h`: registers them and lists them in its comment.
- `source/ubertopo/topo/validate.h`, `validate.cc`, `validate_geom.cc`, `validate_grid.cc`: bounded memory, `other_face`
  and `validate_code_text`.
- Tests and `source/ubertopo/tests/CMakeLists.txt`, below.

Both:

- [2026-12-22-clearance-overlap-thickness.md](2026-12-22-clearance-overlap-thickness.md): its refusal of
  out-of-date regions.
- No change in litestl or coredcc. forgedcc sees all of this when it moves its pin and generates its bindings again.

## Tests

- Tests that expect 0 walls fix `targetSamples`.
- **`test_thickness.cc`** (kernel)
  - 4×3×3 box: no minimum, 0 walls, a ball between 2.9 and 3.
  - Square bar: a ball near 1. A block with a fin: a ball near the block's size, not the fin's.
  - The ball is inside the solid in each case, checked by distance to every triangle.
- **`dcc/test_dcc_thickness.cc`**
  - 4×3×3 box: `min`, `max` and their points are Undefined, `wallCount` is 0, `ballDiameter` is set.
  - With `cornersAsZero`: `min` is 0 and `max` is Undefined. With RAY: `min` is 3 and `ballDiameter` is Undefined.
  - A pin under the target: listed in `thinFaces` with RAY, not with BALL.
  - After `setPositions`, both commands answer as they do on a rebuilt complex, and nothing changes: the hash, the
    history and the journal stay, and the regions stay out of date.
  - A solid moved into another, so that what was stated is lost: refused with a sentence that says what to do.
  - Regions that can't be rebuilt: refused, with the reason's name.
- **`dcc/test_dcc_clearance.cc`**
  - BEYOND without a pair: `distance` and the points are Undefined, and `distanceLow` is right. The test's helper
    read them unconditionally, so it changes too.
  - Out-of-date regions on one side and on both.
- **`dcc/test_dcc_validate.cc`** (new)
  - A valid box: `valid` and no issues.
  - Two crossing boxes from `make`: `FaceIntersection`, with two different live faces, one from each box.
  - A wire through a face: its edge and that face. A bent face: `NonPlanarFace` and its key.
  - Out-of-date regions: a fault in them is found on the scratch copy, and the complex keeps its flag.
  - The sloped case ("Its memory isn't bounded"): it ends quickly and in little memory.
  - More than 256 faults: the list stops and the count goes on.
  - Broken links, written directly in a test complex: no crash, and empty strings where no key can be named.
  - `contentHash` equals `id_key(content_hash(k))`. It is the same after undo and after save and load, and differs
    after a column is added.
  - Neither command changes the history, the journal or the hash.
- **One check over the registry:** every input and output of the commands named in this plan has a description
  (`described` in `tests/dcc/command_checks.h`; part 2 calls it for its commands).
- **`test_topo_validate.cc`:** `other_face` is set in both intersection cases, and every code in the
  appendix has a text.

## Running them locally on Windows

- UberTopo alone can build its `dcc/` tests (`docs/building.md`, "coredcc"). forgedcc's build isn't needed. From
  UberTopo's root, with `LITESTL_TEST_NO_BREAK=1` set so that a failed assert opens no dialog:

  ```
  node source/litestl/configureEnv.mjs cmake --preset clang-cl-rel -B build/dcc-clang-cl-rel -DUBERTOPO_COREDCC=ON -DUT_TESTS_SHARED=OFF -DUT_BUILD_FULL_TIER=OFF
  node source/litestl/configureEnv.mjs cmake --build build/dcc-clang-cl-rel -j 4 --target test_thickness test_dcc_thickness test_dcc_clearance
  ```

  - Without `UBERTOPO_COREDCC_DIR`, CMake clones coredcc at UberTopo's pinned tag, which is what CI tests.
- **Part 1:** `test_thickness`, `test_dcc_thickness`, `test_dcc_clearance`.
- **Part 2:** `test_dcc_validate`, `test_topo_validate`, and the three above only if they change.
- **Leave to CI:** the rest of `-L dcc`, and the long tests that `docs/building.md` lists for validation
  (`daylit|tess_cache_road|road_terrain`). `validate.h` is included widely, so a full build is slow.

## As built, part 1

Built as planned. `test_thickness`, `test_dcc_thickness` and `test_dcc_clearance` pass (Windows, clang-cl Release).

**The scratch copy**

- `resolve_shape` (`dcc/complex_clearance.h`) copies the complex and runs `build_regions` on the copy, in `exec` only.
  `canRun` leaves out the checks that need the regions, so that a run rebuilds once; `exec` makes all of them.
- Only the choice of face sides comes from the copy. The set then points at the block's own complex: rows, triangles and
  the tree are the same, and `clearance` still sees that two inputs are one complex. A test fails without this.
- **What it costs,** on a box whose top is a grid, in ms:

| Faces | Copy | Rebuild | `thickness` | `thicknessAt`, clean / out of date | `clearance` of a solid, clean / out of date |
|---|---|---|---|---|---|
| 905 | under 0.1 | 0.6 | 50 | 0.3 / 1.2 | 0.4 / 1.1 |
| 10,005 | under 0.1 | 5 | 180 | 1.4 / 6.6 | 2.6 / 8.2 |
| 90,005 | 0.15 | 66 | 1,500 | 14 / 87 | 30 / 102 |

  - For `thickness` the difference is within the noise. Every call pays again, so many `thicknessAt` calls on a large
    complex are cheaper after an edit that rebuilds the regions, such as `setOccupancy`.
- **What was stated Solid can be lost,** which the plan hadn't seen. If a solid moves into another, the rebuild makes the
  region around it Unknown, because the moved faces' outer sides were outside before (`region_write_impl.h`). "Every
  region stated Solid" would then measure the inner solid only, without a word. The commands refuse this (`lost_solid`)
  and say to state it again or to name one solid by face and side.
  - A real rebuild loses it in the same way, and afterwards nothing tells. That isn't changed here.
- Regions that can't be rebuilt are refused with "the complex's regions are out of date and can't be rebuilt" and the
  reason's name (`occupancy_detail::regions_why`).

**Other differences**

- The refusal for "no region stated Solid" now says what to do: name the solid by face and side, or state it.
- With `cornersAsZero`, `min` is 0 where no sample is a wall. Its description says so.
- **The largest ball can be well below the true one.** The search stops where two faces are equally near, because a step
  away from one doesn't gain on the other. On a 4×4×320 pin at 2,000 samples it found 3.19 in place of 4; on the block and
  the bars tested it was within 4%. The description covers this ("a larger one may exist"). A better climb is a
  possible later change.

## As built, part 2

Built as planned, in `dcc/complex_validate.h`, except as below.

**The memory bound: a box tree, neither of the plan's two ways**

- `validate_global` now finds the faces near each other in a `spatial::BoxTree` over the faces' boxes. Its memory is
  linear in the faces, and it stores no pairs. Every fault and their order are the same as before.
- `validate_global_grid` doesn't bound the memory: `FaceGrid` files a large face by its triangles' boxes, and the box
  of a sloped triangle is as full of cells. It is also what the unfiltered check is compared with in tests.
- Capping the cells and testing the large faces against all others takes quadratic time when many faces are large.
- Measured on one machine (clang-cl Release), `validate_global` alone; the sloped case is the plan's, with its two large
  faces made smaller for the old code. "Memory" is the peak of the process, which needs about 18 MB for the model.

| Model | Faces | Before | After |
|---|---|---|---|
| sloped faces of 10 m | 6,002 | 0.46 s, 89 MB | 0.02 s, 18 MB |
| of 20 m | 6,002 | 2.8 s, 534 MB | 0.02 s, 18 MB |
| of 30 m | 6,002 | 8.4 s, 1,574 MB | 0.02 s, 18 MB |
| of 100 m | 6,002 | not run | 0.02 s, 18 MB |
| rooms with windows | 5,380 | 1.02 s, 15 MB | 1.03 s, 15 MB |
| terrain of triangles | 80,000 | 3.5 s, 118 MB | 3.2 s, 104 MB |

- **The editor's grid still has the problem.** `FaceGrid::build` on the sloped case took 23, 37 and 180 MB for faces of 5, 10
  and 20 m, so 100 m would need about 20 GB (by calculation). An edit on such a complex builds it. Not changed here;
  fixed since by [2026-12-23-face-grid-levels.md](2026-12-23-face-grid-levels.md).

**`validate`**

- The whole check takes about 4 s for the 80,000 triangles, and 1.1 s for the rooms.
- **Out-of-date regions:** the links are checked first, because the rebuild needs sound ones. Then the regions are rebuilt on
  a scratch copy, and the copy is checked.
- **Regions that can't be rebuilt** are a fault, not a refusal: the first in the list, with the code `RegionsStale` and
  `regions_why`'s sentence. The block's own complex is checked without its regions, so the other faults are listed too.
- **`RegionsStale` has no key.** It is about all regions, so naming a face would mislead.
- A coedge whose edge link is bad is named by its face, if that one is sound. The strings are empty only if both are bad.
- `setPositions` and the operators already refuse to make two faces cross; `make` doesn't check.

**`contentHash` hashes the complex as it is,** also when its regions are out of date:

- It answers "did anything change": `setPositions` did change the complex, and a rebuild would hide that the regions have to
  be made again.
- It is the hash a save writes, and it can't fail. A rebuild can.
- It costs 35 ms for the 80,000 triangles.
- The price is known: vertices moved away and back give another hash. The description says so.

**Tests:** `dcc/test_dcc_validate.cc` is new. The sloped case is in `test_topo_validate.cc`, at full size.

## Pressure test

Done on 2026-12-23 by a fresh agent.

**Claims that survived**

- `grow_ball` is safe when it starts from a corner sample.
- An optional output may be left out: coredcc allows it.
- No caller relies on -1.

**Claims that broke, and what changed**

| Claim in draft 1 | Finding | Change |
|---|---|---|
| `ballDiameter` is how thick the thickest part is | the search stops at a local maximum | the description says a larger ball may exist |
| Only shapes as wide as they are deep have no walls, and bars have none | false both ways, and it depends on `targetSamples` | "usually", no promise in `thinFaces`, tests fix `targetSamples` |
| `setOccupancyAt` is the way out after `setPositions` | refused on an open sheet and inside two crossing boxes; adds an undo step; states a solid | the commands rebuild on a scratch copy |
| `validate` can run on any complex | its memory isn't bounded | bounded before the command is added |
| Region checks run in the last stage only | some run in the first; an intersection is reported once for each pair | the description says so |
| A different hash means other elements, keys, order or values | it can also mean only another edit history | recommended for "did anything change", not for "is the shape the same" |
| `FaceIntersection` means crossing faces | touching solids count too. `make` accepts two stacked boxes that touch without shared faces, and extruding one is then refused | its text says so, and what to do |

**Still to check:** how `Infinity` in `distanceHigh` reaches a JSON client; forgedcc has to. That a row maps to a key without
following a bad link is tested by `test_dcc_validate.cc`, with links broken by hand.

## Appendix: texts for `validate_code_text`

Only for faults that an agent's own building or editing can cause. These are the texts as built, checked against the code
that reports each.

| Code | Text |
|---|---|
| NonPlanarFace | "the face isn't flat: its corners must all lie exactly in one plane. Move them into one, or split the face into triangles" |
| NotProjectable | "the face overlaps itself seen along its projection axis. Split it into smaller faces" |
| HoleWinding | "a hole in the face runs the same way round as its outline. Reverse the order of the hole's corners" |
| LoopIntersection | "the face's outline crosses or touches itself or a hole" |
| HoleOutside | "a hole isn't inside the face's outline" |
| ContainerGeometry | "it lies outside the face or region that is said to contain it" |
| FaceIntersection | "two faces cross or touch where they share no edge or vertex; solids that only touch count too. Put them in separate complexes, leave a gap, or make them share faces" |
| WireCrossesFace | "a loose edge meets a face away from a shared vertex. Move it away, or join the two at a vertex" |
| SkeletonDegenerate | "a curved edge touches another edge of its face, or can't be turned into straight segments" |
| RegionsStale | "the stored regions aren't what the faces enclose" |
