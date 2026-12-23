# Feedback commands for complexes: thickness's "none", validation and the content hash

Status: **draft 1 (2026-12-23), not pressure-tested, not approved.**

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

### Is it a bug?

- **"No wall" for this block is intended.**
  - The [thickness plan](2026-12-22-clearance-overlap-thickness.md) defines a wall as a sample whose ball also
    touches a face more than `cornerAngle` away, seen from the ball's centre. It leaves corners out of the
    minimum on purpose.
  - On a 4×3×3 block the ball at nearly every point touches a neighbouring side first, at 90°. Only the exact
    centre line of a face reaches the opposite side.
  - A box has walls only where both larger sizes exceed the smallest one. Bars and rods have none on their long
    sides.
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
- **Say in the descriptions what BALL can't see,** and to use RAY for bars and pins. A pin attached to a large block
  is found only by RAY.

### The same fault in the other read-only commands

| Command | Found |
|---|---|
| `clearance` | Without a nearest pair: `distance` is Infinity and both points are (0,0,0). Measured with `maxDistance` 5 and with `threshold` 5, for boxes 46 apart. `distanceLow` is right (46). 8 of 10 inputs and all 9 outputs have no description. |
| `thicknessAt` | `opposite` is (0,0,0) without a contact (read). 3 of 4 inputs and all 9 outputs have no description. |
| `listColumns` | An empty string in `layouts` and `roles` is explained by the command's own description. The 7 outputs have none. |
| `readColumn` | No "none" value. The 3 outputs have no description. |
| `listLayouts` | `layouts` has no description. |

- **A refusal that can't be acted on.** After `setPositions`, `thickness` is refused with "object: its regions
  are dirty; rebuild them first" (measured). `clearance` shares that check (read). No command is named
  "rebuild". `setOccupancyAt` does rebuild them (measured), and so do `setOccupancy`, `extrude` and
  `cutHole` (read).
  - New sentence: "object: its regions are out of date, as after setPositions; run
    ubertopo.complex.setOccupancyAt at a point inside the solid, which rebuilds them".
- Commands that edit also have undescribed inputs and outputs. That is outside this plan.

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

- **Description:** "Checks a whole complex: links between elements, then the geometry of each element, then
  intersections and regions. Edits check only what they touch, so run this after building or editing. A later stage
  runs only if the earlier ones found nothing, so run it again after a fix. Changes nothing"

| Input / output | Type | Description |
|---|---|---|
| in `block` | pointer | "The complex to check" |
| `valid` | bool | "True if no fault was found. See regionsChecked for what may not have been checked" |
| `issueCount` | int | "How many faults were found, including those past the 256 that issues lists" |
| `issues` | list of struct | "The first 256 faults; empty if there are none" |
| `issues[].code` | string | "The fault's name, such as FaceIntersection" |
| `issues[].message` | string | "What is wrong, in words" |
| `issues[].domain` | string | "What key names: verts, edges or faces; empty if no element can be named" |
| `issues[].key` | string | "The key of the faulty element, 32 hex digits; empty if none can be named" |
| `issues[].face` | string | "The key of a second face involved, such as the other face of an intersection; empty if there is none" |
| `regionsChecked` | bool | "False if the regions are out of date, as after setPositions, so faults in them weren't looked for. ubertopo.complex.setOccupancyAt rebuilds them" |

- **From a row to a key:**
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
  appendix.

#### `ubertopo.complex.contentHash`

- **Description:** "Gives a hash of everything a complex stores, to tell whether two complexes, or one complex at two
  times, are identical. Changes nothing"

| Input / output | Type | Description |
|---|---|---|
| in `block` | pointer | "The complex to hash" |
| `hash` | string | "32 hex digits. Equal: the same elements with the same keys, in the same order, with the same positions, columns, UV layouts and occupancy. The object's place, its name and its materials aren't included. Different: something stored differs, which can be only the keys (they come from seed, by default the name), the order, or regions left out of date by setPositions; the shapes may still be the same" |

- **Why a string:** a script and a JSON client compare it with `==`. A 128-bit integer fits neither, and bytes
  arrive in a different form in each. `id_key()` already writes this form for keys.
- The member `version` can't replace it: it moves on every change, undo included, and only within one process.

## Descriptions for the existing commands

Descriptions that exist and aren't listed stay as they are. **Optional** marks an output that becomes optional.

#### `thickness`

- **Command,** added after its first sentence: "A wall is where the ball also touches a face on the far side. Blocks,
  bars and pins as wide as they are deep have none: read ballDiameter, or use method RAY."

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
| `min` **Optional** | "The smallest wall thickness found, in world units, never above the true one at that point with BALL. Absent if no sample is a wall (wallCount 0), which does not mean thin or thick: read ballDiameter, or use method RAY" |
| `minHigh` **Optional** | "The upper bound of the thickness at minPoint. Absent as min is" |
| `minPoint` **Optional** | "Where min was measured, in the world. Absent as min is" |
| `minOpposite` **Optional** | "The point on the far side of the wall at minPoint. Absent if there is none" |
| `minFace` | "The face minPoint is on. Absent as min is" |
| `max` **Optional** | "The largest wall thickness found. Absent if no sample is a wall" |
| `maxHigh` **Optional** | "The upper bound of the thickness at maxPoint. Absent as max is" |
| `maxPoint` **Optional** | "Where max was measured, in the world. Absent as max is" |
| `ballDiameter` **Optional** | "The diameter of the largest ball found inside the solid, walls or not: how thick its thickest part is. Absent with method RAY" |
| `ballCentre` **Optional** | "The centre of that ball, in the world. Absent as ballDiameter is" |
| `thinFaces` | "Faces with a wall thinner than target; empty without a target. With BALL, a thin bar or pin isn't listed, as it has no walls: use method RAY" |
| `sampleList` | "With samples, each sample: its face's row, its position in the world, its thickness between low and high, and whether it is a wall. Else empty" |
| `sampleCount` | "How many points were sampled" |
| `wallCount` **new** | "How many samples are walls. 0: min and max are absent" |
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

#### `listColumns`, `readColumn`, `listLayouts`

| Output | Description |
|---|---|
| `domains` | "Each column's domain: verts, edges, coedges, loops, faces or regions" |
| `names` | "Each column's name" |
| `types` | "Each column's type, such as f32x3" |
| `sizes` | "The bytes of one value" |
| `writable` | "Whether setColumn can write it" |
| `layouts` (listColumns) | "The UV layout it belongs to; empty for other columns" |
| `roles` | "What it holds in that layout; empty for other columns" |
| `version` | "The complex's version when it was read, for expectVersion" |
| `type` | "The column's type, such as f32x3" |
| `values` | "One value an element, little-endian, with no padding" |
| `layouts` (listLayouts) | "The layouts' names, in byte order" |

- The builder checks the wording of `domains` and `values` against what the code returns.

## Files to change

- `source/ubertopo/dcc/complex_validate.h`: **new**, both new commands.
- `source/ubertopo/dcc/complex_api.h`: registers them and lists them in its comment.
- `source/ubertopo/dcc/complex_thickness.h`, `complex_clearance.h`: optional outputs, `wallCount`,
  descriptions, the refusal's sentence, and the header comments that describe -1 and zero points.
- `source/ubertopo/dcc/complex_columns.h`, `complex_layouts.h`: descriptions.
- `source/ubertopo/topo/query/thickness_impl.h`, `thickness.h`: the ball's start.
- `source/ubertopo/topo/validate.h`, `validate.cc`, `validate_geom.cc`, `validate_grid.cc`: `other_face` and
  `validate_code_text`.
- Tests and `source/ubertopo/tests/CMakeLists.txt`, below.
- [2026-12-22-clearance-overlap-thickness.md](2026-12-22-clearance-overlap-thickness.md): its "As built" lines
  about -1.
- No change in litestl or coredcc. forgedcc sees all of this when it moves its pin and generates its bindings again.

## Tests

- **`test_thickness.cc`** (kernel)
  - 4×3×3 box: no minimum, 0 walls, a ball between 2.9 and 3.
  - Square bar: a ball near 1. A block with a fin: a ball near the block's size, not the fin's.
  - The ball is inside the solid in each case, checked by distance to every triangle.
- **`dcc/test_dcc_thickness.cc`**
  - 4×3×3 box: `min`, `max` and their points are Undefined, `wallCount` is 0, `ballDiameter` is set.
  - With `cornersAsZero`: `min` is 0 and `max` is Undefined. With RAY: `min` is 3 and `ballDiameter` is Undefined.
  - A pin under the target: listed in `thinFaces` with RAY, not with BALL.
  - After `setPositions`, the refusal names `setOccupancyAt`, and running it makes the command work.
- **`dcc/test_dcc_clearance.cc`**
  - BEYOND without a pair: `distance` and the points are Undefined, and `distanceLow` is right. The test's helper now
    reads them unconditionally, so it changes too.
- **`dcc/test_dcc_validate.cc`** (new)
  - A valid box: `valid`, no issues, regions checked.
  - Two crossing boxes from `make`: `FaceIntersection`, with two different live faces, one from each box.
  - A wire through a face: its edge and that face. A bent face: `NonPlanarFace` and its key.
  - Out-of-date regions: `regionsChecked` is false.
  - More than 256 faults: the list stops and the count goes on.
  - Broken links, written directly in a test complex: no crash, and empty strings where no key can be named.
  - `contentHash` equals `id_key(content_hash(k))`. It is the same after undo and after save and load, and differs
    after a column is added.
  - Neither command changes the history, the journal or the hash.
- **One check over the registry:** every input and output of the commands named in this plan has a description.
- **`test_topo_validate.cc`:** `other_face` is set in both intersection cases, and every code has a text.

## Running them locally on Windows

- UberTopo alone can build its `dcc/` tests (`docs/building.md`, "coredcc"). forgedcc's build isn't needed:

  ```
  node source/litestl/configureEnv.mjs cmake --preset clang-cl-rel -B build/dcc-clang-cl-rel -DUBERTOPO_COREDCC=ON
  ```

  - Without `UBERTOPO_COREDCC_DIR`, CMake clones coredcc at UberTopo's pinned tag, which is what CI tests.
  - Use a small `-j` and build only the targets below. This build was not tried for this plan.
- **Build and run:** `test_dcc_validate`, `test_dcc_thickness`, `test_dcc_clearance`, `test_dcc_columns`, `test_dcc_layouts`, `test_thickness`, `test_topo_validate`.
- **Leave to CI:** the rest of `-L dcc`, and the long tests that `docs/building.md` lists for validation
  (`daylit|tess_cache_road|road_terrain`). `validate.h` is included widely, so a full build is slow.

## Question for the owner

1. **Is it enough to document that BALL doesn't report thin bars and pins?**
   - **Recommended: yes.** The new `ballDiameter` catches a bar on its own, and RAY finds one attached to a block.
   - The other choice is a new definition for bars. That needs a plan of its own, because by the ball's
     angle a bar's side can't be told from the edge of a block.

## Claims for the pressure test to try first

- `grow_ball` is safe when it starts from a corner sample.
- No caller relies on -1, on 0 or on zero points.
- An optional output reaches scripts as `undefined` for numbers and vectors too, not only for pointers.
- Every `ElemKind` can be mapped to a key without following a bad link.
- `Infinity` in `distanceHigh` reaches a JSON client in a usable form.

## Pressure test

Not done yet.

## Appendix: texts for `validate_code_text`

| Code | Text |
|---|---|
| DeadReference | "refers to an element that no longer exists" |
| EdgeEndpoints | "the edge lacks an end vertex, or both ends are the same vertex" |
| CoedgeNextPrev | "the next and previous links around the loop disagree" |
| CoedgeChain | "the edge doesn't end where the loop's next edge starts" |
| CoedgeStartVertex | "the loop's start vertex for this edge isn't the edge's own" |
| LoopNotClosed | "the face's loop doesn't close" |
| LoopSize | "the loop's stored size isn't its number of edges" |
| LoopFace | "the face and its loop don't refer to each other" |
| LooplessFace | "the face is flat and has no loop" |
| FaceEdgeTwice | "the face uses one edge twice" |
| RadialNotClosed | "the list of faces around the edge is broken" |
| RadialMembership | "the list of faces around the edge has a wrong face or misses one" |
| EdgeCoedge | "the edge's link to its faces is missing or shouldn't be there" |
| DiskNotClosed | "the list of edges around the vertex is broken" |
| DiskInverse | "the list of edges around the vertex differs when read backwards" |
| DiskMembership | "the list of edges around the vertex has a wrong count" |
| VertexEdge | "edges use the vertex, but it links to none" |
| ContainerInvalid | "it is said to lie inside an element that doesn't exist or can't hold it" |
| ContainerOnFaceVertex | "the vertex is a corner of a face, yet is said to lie inside another element" |
| DuplicateId | "two elements have this key" |
| WedgeInvariant | "two neighbouring faces around the edge disagree on the region between them" |
| ShellPartition | "a side of the face is in no shell, in two, or in the wrong one" |
| ShellRegion | "a side of the face and its shell are in different regions" |
| UnboundedRegion | "there isn't exactly one outside region" |
| VertexLink | "the faces around the vertex don't fit together" |
| NonPlanarFace | "the face isn't flat" |
| SpuriousProjection | "the face is marked as not flat but is flat, or its projection axis is invalid" |
| ProjectionNotAllowed | "the face isn't flat, and this complex doesn't allow that" |
| NotProjectable | "the face overlaps itself seen along its projection axis" |
| HoleWinding | "a hole in the face runs the same way as its outline" |
| RadialOrder | "the faces around the edge are stored in the wrong order" |
| ContainerGeometry | "it lies outside the element that is said to contain it" |
| CurveKind | "the edge's curve is missing or of a kind that edges can't have" |
| CurveRange | "the edge's range on its curve is invalid" |
| CurveEndpoint | "an end of the edge isn't on its curve" |
| GeometryUnsupported | "the edge uses a kind of geometry that isn't supported" |
| LoopIntersection | "the face's outline crosses or touches itself or a hole" |
| HoleOutside | "a hole isn't inside the face's outline" |
| FaceIntersection | "two faces meet where they share no edge or vertex" |
| WireCrossesFace | "a loose edge meets a face away from a shared vertex" |
| RegionsStale | "the stored regions aren't what the faces enclose" |
| SkeletonDegenerate | "the curved edge touches another edge of its face, or can't be flattened" |
| SurfaceKind | "the face's surface is missing or of a kind that faces can't have" |
| PcurveKind | "the edge's curve on the face's surface is missing, or of the wrong kind" |
| PcurveRange | "the edge's curve on the surface doesn't cover the edge, or leaves the surface" |
| PcurveVertex | "the edge's curve on the surface misses the edge's end vertex" |
| PcurveDeviation | "the edge leaves the face's surface by more than the tolerance" |
| SurfaceLink | "no single piece of the surface holds all of the face" |
| SurfaceOrientation | "the face and its surface point in opposite ways" |
| EdgeTol | "the edge's tolerance is invalid or over the complex's limit" |
| HeightfieldFace | "the height-field face isn't projected along z, or leaves its grid" |
| SurfaceGap | "the face's edge or vertex is off its height field" |

- The builder checks each text against the code that reports it.
