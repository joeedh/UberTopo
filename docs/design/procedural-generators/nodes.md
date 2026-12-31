# Procedural generators: the nodes and their order

Part of [procedural-generators.md](../procedural-generators.md): its sections 3 and 4. All stages are built, except for the nodes that are
listed there as missing. "Exists" was checked in the source on 2026-12-20, and for each stage when it was built.

## 3. Helper nodes by stage

How to read the tables:
- **Types.** `Coll`: collection of records with ids and named columns (`coll` in a graph text), in the order in which its
  rows were made. A column that isn't part of a collection is a value of its own (`column`) and knows the ids of its rows. `Profile`: flat polygons with holes, or
  open polylines, in a frame. `Shape`: points, flat faces and tables of faces and spaces, from which a body is built. `Body`: a cell complex. `Proto`: a reusable part with connectors (`proto`). `Place`: a
  collection of placements. It isn't a type of its own but a `coll` with [agreed columns](../procedural-placements.md#the-agreed-columns). `Ref`: a wired
  persistent id.
- **Ids.** Every new element is `H128(parent id, node id, discriminator)`, as `derive_generator` in
  `ident/id.h` already does. The "Id discriminator" column gives the last part. "Kept" means no new ids.
- **Effort:** S, M or L, relative to each other.
- Every node takes whole collections, so one node handles one footprint or ten thousand.
- **Kind** says what a node becomes in the IR (proposed):
  - **Op:** an entry in the op table, with a version, typed inputs and outputs, an id rule and a C++ function.
  - **Structural:** part of the IR itself, because the evaluator has to understand it. `switch` runs only the
    chosen branch, and a group with a `row` input runs once for each row of a table.
  - **Group:** no op of its own. It is a graph of other nodes, shipped as a library group.
  - A node should be a group unless that would be slow or lose stable ids, because every op has a version to
    maintain.
- **What the groups need from the ops:** a layout and the arrays work as groups because `series.each` makes one
  series per element of a collection (rows, then columns in each row), and `column.vec3` makes points from columns.
  - The graph that [proves plan 3](../../plans/2026-12-23-evaluator-core/proof.md) has `layout.grid` as a group of 26 nodes.
    That was unwieldy, so plan 5 made it an op.
  - Columns can hold frames and prototypes ([plan 4](../../plans/2026-12-24-placement-record-outcome.md)). `column.frame` makes frames from
    points and directions, and `column.lookup` finds prototypes by name.
- **One mate op (PD-009):** fastening is `place.mate` with the type fastened. The
  moving types are an op of their own, `place.joint`, because `place.mate` is in saved graphs and can't get inputs (PD-017, PD-028).

### Stage 0. Graph basics (no geometry)

Built by the [bridge spike](../../plans/2026-12-23-bridge-spike-outcome.md), by [plan 3, the evaluator
core](../../plans/2026-12-23-evaluator-core-outcome.md), and by [plan 4, the placement record](../../plans/2026-12-24-placement-record-outcome.md).
[collections.md](../../plans/2026-12-23-evaluator-core/collections.md)
has the ops of plan 3 with their types, results and errors. Plan 4's are in [ops.md](../../plans/2026-12-24-placement-record/ops.md),
and [procedural-placements.md](../procedural-placements.md) says how to use them.

**Built.** "Kept" means the ids and draw keys of the input's rows.

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by |
|---|---|---|---|---|---|
| `input`, `output` | Structural | name, type ↔ any | Named inputs and results of a run or group | Kept | all |
| literal (`value` in the text) | Structural | → number, vector, text, flag, list | Not a node: any input can have a constant instead of a link. Refuses `Ref` (DEC-025) | – | all |
| `group` | Structural | definition, inputs → outputs | Calls another graph. A seed is an ordinary input (PD-002) | See [§6.5](../procedural-generators.md) | G5 |
| `switch.TYPE` | Op that the evaluator knows | choice: flag, no, yes → value | Chooses a whole value and evaluates only that side. More than two choices are a chain | Kept | all |
| `feedback.read.TYPE`, `feedback.write.TYPE` | Ops that the evaluator knows | initial → value; value → | A value from the previous run | Kept | – |
| `math.add`, `sub`, `mul`, `div` | Op | two numbers → number | Arithmetic on single numbers | – | all |
| `math.compare` | Op | two numbers → flag | Less, equal or greater | – | G1 |
| `vec.make2`, `vec.make3`, `vec.split3` | Op | numbers ↔ vector | | – | G2 |
| `NAME.add` | Op | list, a value per field → list | Adds one entry to a list of the type NAME. For entries with a linked field | – | G2, G3 |
| `NAME.rows` | Op | list → Coll | Makes a collection from a list, with a column per field | The entry's key, else its place | G1 |
| `series` | Op | first, count → Coll | Records numbered from an anchor (storey −1, 0, 1 …) | The number | G1–G3 |
| `series.each` | Op | Coll, first, column of counts → Coll | A series for each row, with a Ref to that row | (parent row, number) | G1 |
| `attr.get`, `attr.set` | Op | Coll, name ↔ column | Reads or writes a named column | Kept | all |
| `attr.remove` | Op | Coll, list of names → Coll | Takes columns out | Kept | all |
| `attr.join` | Op | Coll, name of a Ref column, Coll, prefix → Coll | Copies all columns of the rows that the Refs name, with a prefix before their names | Kept | G1–G5 |
| `attr.join_equal` | Op | two Colls, list of column pairs, prefix → match, rest | Adds the columns of the row that is equal in the named columns ([guide](../procedural-assembly-copies.md#wires-between-copies)) | Kept | Wires between copies |
| `column.math` | Op | column, column or number → column | + − × ÷, min and max, row by row | Kept | all |
| `column.floor` | Op | column → column of ints | Rounds down | Kept | G1 |
| `column.compare`, `column.is` | Op | column, column, number or text → column of flags | Compares numbers, or texts for equality | Kept | all |
| `logic` | Op | one or two columns of flags → column of flags | And, or, not | Kept | all |
| `select` | Op | column of flags; for no and for yes a column, a number or a text → column | Chooses row by row | Kept | all |
| `column.text` | Op | Coll, text → column | The same text in every row | Kept | G1 |
| `column.vec3` | Op | three columns → column of vectors | | Kept | G2 |
| `column.has_ref` | Op | column of Refs → column of flags | Whether a Ref is set. It doesn't look for the row | Kept | all |
| `frame.make`, `frame.split` | Op | point, directions x and z ↔ frame | A position and a turn. Without scale | – | all |
| `column.frame`, `column.split_frame` | Op | the same with columns | A direction can be a column or one value for all rows | Kept | all |
| `proto.make.TYPE` | Op | content, list of connectors (a parameter, a link or both) → Proto | A part that can be placed many times, with named places on it. The ids inside stay as they are in every group | – | G2 |
| `proto.entry` | Op | Coll or nothing, name, Proto → Coll | Adds one row to a table of prototypes by name | The name | – |
| `column.lookup` | Op | column of texts, Coll, names of two columns → column | Finds each text in one column of the table and gives the value of another | Kept | – |
| `place.set` | Op | Proto, frame, mirrored: flag, key: int → Coll | One placement, for a part that stands alone | None: the id is the node's. The key is only in the draw key | G1 |
| `place.at` | Op | Coll of frames, Proto (or a column of them), mirror: flag → Coll | One instance for each frame. Other columns are carried along. With `mirror` = false no instance is mirrored | (frame's id) | G2–G5 |
| `place.connectors` | Op | Coll of placements, name → Coll | The connectors of all instances as frames, one by name or all | (instance id, name) | G2, G5 |
| `place.mate` | Op | Coll of placements, Coll of parents, names of two connectors, type, offset (or a column of them) → Coll | Attaches each part to its parent, so that the two connectors meet. Without a name for the parent's connector it takes the one on which the part was placed. The only type is `fastened` | Kept | G2, G5 |
| `place.move` | Op | Coll with frames, frame, mirrored: flag → Coll | Mirrors all rows if asked to, and then moves them by one frame | Kept | G5 |
| `place.offset` | Op | Coll with frames, column of vectors, column of heights (both optional) → Coll | Shifts each row by its own vector, height or both | Kept | G2, G4 |
| `place.turn` | Op | Coll with frames, frame (or a column of them) → Coll | Turns each instance in its own frame. Refuses attached parts | Kept | G4, G5 |
| `place.twist`, `place.bend` | Op | Coll with frames, axis, angle, extent, bands → Coll, frame | Moves and turns the instances as `shape.twist` and `shape.bend` do the shape. Refuses attached parts ([guide](../procedural-buildings.md#parts-that-follow-a-twist-or-a-bend)) | Kept | – |
| `filter` | Op | Coll, column of flags → two Colls | Splits into matching and the rest | Kept | all |
| `merge` | Op | two Colls, common_only: flag → Coll | The rows of the first table, then those of the second. A row in both is an error, and so is a column that only one has, unless `common_only` leaves it out ([guide](../procedural-assembly-copies.md#putting-two-tables-together), [outcome](../../plans/2026-12-29-merge-tables/stage-1-op.md)) | Kept | Wires between copies |
| `random.pick` | Op | Coll, seed, name, choices with weights → column of texts | A weighted choice for each row, by the row's **draw key** and not by its id | Kept | G1, G4 |

**Not built yet**

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Plan | Effort |
|---|---|---|---|---|---|---|---|
| `resolve` | Op | external id → Ref, status | The only way for an id from outside to become a Ref. Connectors don't need it, because the ops find them by name | Kept | – | With overrides, which have no plan yet | M |
| `aggregate` | Op | Coll, column, group key → Coll | Count, sum, min, max | Group key | G1, G4, G5 | 8 | S |
| `random.value` | Op | Coll, seed, name, range → column | A random number for each row | Kept | G4 | 8 | S |
| `seed.derive` | Op | seed, name or id → seed | A separate seed per purpose or instance | – | all | 9 | S |

- **An op for numbers and another for columns.** A socket has one fixed type, so `math.*` doesn't take columns, and
  `column.math` does.
- **Columns are matched by the ids of their rows,** never by their place.
- **There is no sort node.** A collection keeps the order in which its rows were made, and that order is part of the value.
  - It isn't the order of the ids: those change when a value leaves a group, and rows sorted by id would then change their
    order.
  - No op may make an id from a row's place. Ranking by a column waits until something needs it.
- **Every row has a draw key** besides its id: a hash of what the row was made from, without the group's depth. So the same
  group with the same seed picks the same windows wherever it stands. An op that makes rows has to supply it.
- Work that isn't a node is built too: the op table, the text form, the checks, the cache with a limit, and the bridge from
  `GraphDef`.

### Stage 1. Buildings (completes G1)

**Built** by [plan 5](../../plans/2026-12-24-simple-building-outcome.md) (2026-12-24). The ops work on a light `shape`, and `body.finish` makes the `Body` at the end (PD-024).
[ops.md](../../plans/2026-12-24-simple-building/ops.md) has all in- and outputs and errors, and [procedural-buildings.md](../procedural-buildings.md) says how to make a building with them.

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by |
|---|---|---|---|---|---|
| `profile.make` | Op | list of corners with keys → Profile | Checks an outline with holes and turns its rings the right way: crossings, short sides, corners close to a side | The corner's key | all |
| `profile.rect` | Op | width, depth → Profile | A rectangle | The corner's key, `a` to `d` | G1 |
| `profile.pick` | Op | name, otherwise; list of corners of many outlines → Profile | The outline with this name, for buildings in a table ([guide](../procedural-buildings.md#buildings-in-a-table)). `outline_corner.add` makes the list inside a group | The corner's key | G5 |
| `frame.fit` | Op | Profile → Profile, frame | Moves a footprint into a frame of its own along its longest side | Kept | G1, G5 |
| `layout.grid` | Op | Coll of walls, spacing, margin, width, height, sill → Coll of openings | Evenly spread openings on each wall, as data only | (wall, bay) | G1, G5 |
| `extrude` | Op | Profile, Coll of storeys, base, parapet → Shape | Walls, floors and a roof for a stack of storeys, and a parapet if asked for | (corner, storey), (storey) | G1 |
| `shape.faces` | Op | Shape → Coll of faces | The faces with their measures: frame, length, height, area | Kept | G1 |
| `shape.set_faces` | Op | Shape, Coll of faces → Shape | Writes columns back, such as the material. The table may have only some of the faces | Kept | G1 |
| `shape.empty` | Op | → Shape | A shape without faces, for `switch.shape` | – | G1 |
| `face.openings` | Op | Shape, Coll of openings, depth → Shape | Cuts holes into walls and adds panes and reveals. Checks that nothing overlaps or meets | (opening), (opening, side) | G1 |
| `roof.pitched` | Op | Shape, kind, pitch → Shape | Gable or hip roof on any outline, or a shed roof on a rectangle, with an attic ([guide](../procedural-buildings.md#pitched-roofs)) | (corner where the eave starts) | G1 |
| `body.finish` | Op | Shape, occupancy inside; parameter: quick or full check → Body, number of bent faces | Builds the complex with its regions, states them empty or solid, and checks | Kept | all |
| `proto.make.body`, `switch.shape`, `switch.body` | Op | See stage 0 | The ops of stage 0 for the types `shape` and `body` | See stage 0 | all |

**Not built yet:**

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `measure` | Op | Body → columns | Volume, normals, bounds. `shape.faces` has length, height and area | Kept | – | Partly: `topo/face_volume.h` | S |
| `body.elements` | Op | Body, kind → Coll | Edges or regions as records. Faces have `shape.faces` | Kept | – | No | S |
| `place.set` | Op | See stage 0 | One placement record | None | all | Yes, in stage 0 | S |

- **A parapet needs no node of its own.** It is an input of `extrude`, and gives a sheet standing on the
  roof's edge.
- **Openings are planned as rectangles first and cut last.** The layout can then be inspected, overridden or
  skipped at a coarse level of detail, without touching geometry.

### Stage 2. Curves, sweeps and instancing (completes G2)

**Built** by [plan 6](../../plans/2026-12-24-barriers-and-power-lines-outcome.md) (2026-12-25), except for the arrays.
[ops.md](../../plans/2026-12-24-barriers-and-power-lines/ops.md) has all in- and outputs and errors, and [procedural-barriers.md](../procedural-barriers.md) says how to make fences, walls and power lines with them.

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `curve.polyline` | Op | points → curve | Straight runs between points, open or closed | Input keys | G2, G5 | Yes, in stage 1 of [plan 6](../../plans/2026-12-24-barriers-and-power-lines-outcome.md) | S |
| `curve.stations` | Op | curve, spacing, anchor, spread → Coll of frames with `number`, `next`, `is_last`, `distance`, `corner` | Points at regular distances, or at the corners with equal gaps between them. The wires of G2 need `next` and `is_last` | Station number from the anchor, or (corner key, number in the run) | G2, G3, G5 | Yes, for straight runs, in stage 1 of plan 6. Given marks and curved runs are missing | M |
| `curve.chords` | Op | curve, deviation, angle, from, to → curve | A path with bends and a profile, or a part of it, as short straight runs that `sweep` takes. A negative `to` counts from the end | (first point of the run, number in the run) | G3 | Yes ([guide](../procedural-barriers.md#a-crash-barrier)) | S |
| `array.linear`, `array.radial` | Group | count, step → Coll of frames | Frames in a row, grid or ring | (i, j) | G5 | No. Plan 9 put them off until a generator needs them | S |
| `section.make` | Op | list of corners with keys and classes, closed → section | Checks an outline for `sweep` or `revolve`, open or closed | – | G2, G5 | Yes, in stage 2 of plan 6 | S |
| `sweep` | Op | section, curve, material → shape | Straight prisms with mitred corners, upright | (path corner, section corner) | G2, G5 | Yes, in stage 2 of plan 6, for straight runs. A minimally twisting one is missing, and a curved `Sweep` surface is planned for P4d | M |
| `revolve` | Op | section, segments, material → shape | Faceted turned shape: poles, trunks, tanks | (section corner, segment) | G2, G4 | Yes, in stage 2 of plan 6 | S |
| `shape.mirror` | Op | shape, plane → shape | Adds the mirrored half; what lies on the plane is shared, not copied | ("mirror"), parent is the source element | G2 | Yes, in stage 2 of plan 6 | M |
| `shape.twist` | Op | shape, axis, angle, extent, bands → shape, frame | Turns a shape about an axis, more and more along it. Cuts the bands itself | (source face, corners of the piece) | – | Yes ([guide](../procedural-buildings.md#twisting-a-shape)) | M |
| `shape.bend` | Op | shape, axis, angle, extent, bands → shape, frame | Bends a shape along an arc. Cuts the bands itself | (source face, corners of the piece) | – | Yes ([guide](../procedural-buildings.md#bending-a-shape)) | M |
| `body.set_columns` | Op | body, Coll of faces, names → body | Writes numbers and flags to the faces of a body, such as `porosity` | – | G2 | Yes, in stage 2 of plan 6 | S |
| `proto.make` | Op | Body → Proto | Makes a shared part | – | G2, G4, G5 | Yes, as `proto.make.TYPE` in stage 0, and as `proto.make.body` in stage 1 | S |
| `connector.add` | Op | list, name, kind, point, directions → list | Adds a connector to the list that `proto.make` takes. Only for calculated numbers; constants are entries of a parameter | – | G2, G5 | Yes, a `NAME.add` of stage 0 | S |
| `place.at`, `place.connectors`, `place.mate` (fastened) | Op | See stage 0 | Put parts on frames, give their connectors as frames, and attach parts to them | See stage 0 | G2–G5 | Yes, in stage 0 | M |
| `wire.span` | Op | Coll with `frame` and `to_frame`, sag, radius, of_span, material → Coll of instances | A catenary wire for each row, as a body with one edge. Equal wires share a prototype | The row in the pairs | G2 | Yes, in stage 3 of plan 6 | S |
| `assembly.add` | Op | assembly before, name, Coll of instances → assembly | Adds a named table of placed parts to a list. `switch.assembly` chooses between two lists | – | G2 | Yes, in stage 4 of plan 6 | S |
| `body.realize` | Op | assembly → body, number of bent faces | Joins parts that touch with a union and copies the others into one body, for analysis that needs it. Refuses bodies with wires | (instance id, element id), or the union's names in a joined group | G2, G5, export | Yes, in stage 4 of plan 6 | M |

- **Mirroring an instance** costs nothing: the placement record carries a mirrored flag. `shape.mirror` is only
  for building one symmetric part, such as a tower's cross-arm.
- **Arrays make frames, not geometry.** `place.at` then decides what stands on them.
- **A fence is a swept line,** so an `extrude` for open outlines isn't needed.
- **No guessed ops are left in the tests.** The last ones, for G3, went with plan 7.

### Stage 3. Terrain and roads (completes G3)

All of these are built. `terrain.level`, `terrain.level_along`, `ground.drape` and `corridor.keep_clear` come from [plan 9](../../plans/2026-12-28-small-site.md), `road.mouth`, `terrain.level_mouth` and `corridor.apron` from a [plan of their own](../../plans/2026-12-30-drive-joins-road.md), and the others from [plan 7](../../plans/2026-12-25-terrain-and-road.md). [procedural-terrain.md](../procedural-terrain.md), [procedural-level-ground.md](../procedural-level-ground.md) and [procedural-drive-joins-road.md](../procedural-drive-joins-road.md) say how to use them.

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `terrain.grid` | Op | height samples, spacing, margin → terrain | Wraps a height grid as a smooth surface | – | G3–G5 | Yes, in stage 3 of plan 7 | S |
| `terrain.body` | Op | terrain, block size, depth, materials → body | A solid piece of ground, with a face for each block on top | (block row, column) | G3, G5 | Yes, in stage 3 of plan 7 | M |
| `ground.height` | Op | terrain, Coll with frames → height, normal | Puts things on the ground | Kept | G2–G5 | Yes, in stage 3 of plan 7 | S |
| `ground.follow` | Op | terrain, curve, spacing, above → curve | Gives a road's line the heights of the ground | – | G3, G5 | Yes, in stage 4 of plan 7 | S |
| `curve.alignment` | Op | list of corner points with radius and transition → curve | Straight parts, arcs and clothoids. `bend_point.add` makes the points inside a group | Point key | G3, G5 | Yes, in stage 4 of plan 7 | S |
| `curve.profile` | Op | curve, Coll with distances and heights → curve | Gives a line heights from a table | – | G3, G5 | Yes, in stage 4 of plan 7 | S |
| `road.lane` | Op | lanes before, key, side, widths, crossfall, class, material → lanes | Adds a lane or a shoulder on one side. `lane_width.add` makes widths inside a group. It was planned as `road.section` | Lane key | G3, G5 | Yes, in stage 5 of plan 7 | S |
| `road.mouth` | Op | lanes, road, drive, width, radii, depth, length of the apron, lane → lanes, mouth, line, drive | Makes a lane wider where a drive joins the road | – | G5 | Yes, in stage 1 of the [plan for it](../../plans/2026-12-30-drive-joins-road.md) | M |
| `terrain.level_mouth` | Op | terrain, mouth, line of the drive, depth below → terrain | Shapes the ground below the piece between a drive and the road | – | G5 | Yes, in stage 2 of the same plan | S |
| `corridor.apron` | Op | corridor, mouth, line of the drive, thickness, material → shape | Makes the piece that closes the gap between a drive and the road | (part, row, column) | G5 | Yes, in stage 2 of the same plan | M |
| `corridor.fit` | Op | terrain, curve, lanes, slopes → corridor, deepest cut, highest fill | Finds where cut and fill meet the ground | (last bend, number) for each station | G3, G5 | Yes, in stage 5 of plan 7 | S |
| `corridor.place` | Op | ground body, corridor → body, Coll of faces | Removes the terrain blocks in the way, adds road and slopes, closes the gap | (station, lane or side) | G3, G5 | Yes, in stage 6 of plan 7 | L |
| `terrain.level` | Op | terrain, Coll with frames, widths, depths, slope → terrain, deepest cut, highest fill | Makes the ground level under rectangles | – | G5 | Yes, in stage 2 of plan 9 | M |
| `terrain.level_along` | Op | terrain, curve, width, slope, above, places to keep → terrain, deepest cut, highest fill | Gives a line a bed that is level across | – | G5 | Yes, in stage 2 of plan 9 | M |
| `corridor.keep_clear` | Op | corridor, places, widths, depths, distance → corridor | Gives the road back, or an error if it covers a level place | – | G5 | Yes, in stage 5b of plan 9 | S |
| `ground.drape` | Op | terrain, curve, step, above → curve | Lays a line of straight pieces on the ground | (corner, number) for each added point | G5 | Yes, in stage 2 of plan 9 | S |
| `water.lake` | Op | terrain, water before, places, levels, closed → water, areas, volumes, depths | Fills hollows up to a level | Row of the place | – | Yes, in stage 1 of [plan 11](../../plans/2026-12-30-water.md) | M |
| `water.at` | Op | water, terrain, places, farthest → depth, distance, surface | How deep water is, and how far the shore is | Kept | – | Yes, in the same stage | M |
| `water.body` | Op | terrain, water, steps, material → body | Makes the body of the water: a level surface, a bed and sides that the bank hides | (lake, block, part) for faces, places in the grid for sides | – | Yes, in [stage 2](../../plans/2026-12-30-water/stage-2-body.md) of the same plan | L |
| `water.river` | Op | terrain, water before, curve, reach → water, width | Fills a river's bed | River | – | Yes, in [stage 3](../../plans/2026-12-30-water/stage-3-rivers.md) | L |
| `water.cover` | Op | terrain, water → terrain | Ground with the water on top, for roads | – | – | Stage 3 | S |
| `terrain.basin`, `terrain.channel` | Op | terrain, area or curve, sizes → terrain | Dig a hollow, or a river's bed | – | – | Stages 3, 4b | S |
| `ground.descend` | Op | terrain, curve, … → curve | A line that always falls, down to `lowest` | – | – | Stage 3 | M |

### Stage 4. Scatter (completes G4)

All of these are built, by [plan 8](../../plans/2026-12-27-vegetation-stand.md). [procedural-vegetation.md](../procedural-vegetation.md) says how to use them.

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `sample.lattice` | Op | area, spacing, seed → Coll of points | One random point in each cell of a fixed world grid | (cell, spacing) | G4, G5 | Yes, in stage 5 of plan 8 | S |
| `field.noise` | Op | points, seed, size, octaves → column | Smooth noise for natural variation | Kept | G4 | Yes, in stage 5 of plan 8 | S |
| `random.value`, `random.turn` | Op | Coll, seed, name → column | A random number, or a random turn about the upright axis, for each row | Kept | G4 | Yes, in stage 5 of plan 8 | S |
| `column.by_text` | Op | texts, list of texts with numbers → column | A number for each species. `text_number.add` makes the list inside a group | Kept | G4 | Yes, in stage 5 of plan 8 | S |
| `column.join_text` | Op | two columns, text between → column | Names such as `oak 2` | Kept | G4 | Yes, in stage 5 of plan 8 | S |
| `prune.spacing` | Op | Coll, radius, priority, seed → those that stay, the rest | Enforces spacing. Ties go by draw key and id, not by order | Kept | G4 | Yes, in stage 6 of plan 8 | M |
| `query.inside` | Op | points, Profile → column of flags | Whether a point is in an area | Kept | G4, G5 | Yes, in stage 7 of plan 8 | S |
| `query.distance` | Op | points, curve, Profile or Place → column | Level distance to the nearest of them, up to a limit | Kept | G4, G5 | Yes, in stage 7 of plan 8 | M |
| `corridor.clearance` | Op | points, corridor → column | Level distance to a road with its slopes | Kept | G4, G5 | Yes, in stage 7 of plan 8 | M |
| `aggregate` | Op | Coll, columns, name of a column to group by → Coll | Count, sum, least, greatest, mean and deviation for each group | (value of the group) | G4 | Yes, in stage 8 of plan 8 | S |
| `stand.measure` | Op | Place → Place | Height and crown of each plant, from its body | Kept | G4 | Yes, in stage 8 of plan 8 | S |
| `stand.layers` | Op | Place, area, layer, leaves → Coll | Crowns and leaves in each layer of height | (number of the layer) | G4 | Yes, in stage 8 of plan 8 | M |
| `profile.area` | Op | Profile → number | The area of an outline | – | G4 | Yes, in stage 5 of plan 8 | S |
| `stand.record` | Group | plants, area → three Colls | Heights, stem density and leaf area of a stand | – | G4 | Yes, as a definition in `stand.graph.txt` | S |

### Stage 5. Sites and moving parts (completes G5)

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `assembly.place` | Op | assembly, Coll of frames, list of poses → assembly | Copies a finished assembly to each frame. Columns of the frames can give each copy its own joint values. `pose.add` makes the list inside a group | (frame's id, part's id) | G5 | Yes, in [stage 4 of plan 9](../../plans/2026-12-28-small-site-outcome/stage-4-copies.md) | M |
| `assembly.table` | Op | assembly, name → Coll | Gives one table of an assembly as it is | Kept | Wires between copies | Yes, with `attr.join_equal` ([outcome](../../plans/2026-12-29-wires-between-copies/stage-1-ops.md)) | S |
| `assembly.merge` | Op | two assemblies, prefix → assembly | The tables of the first, then those of the second with `prefix` before their names | Kept | One object for a whole line | Yes ([guide](../procedural-assembly-copies.md#the-whole-line-as-one-object), [outcome](../../plans/2026-12-29-one-line-object/stage-1-op.md)) | S |
| `place.joint` | Op | As `place.mate`, with another `type`, and with value, limits and name, each also as a column → Coll | Attaches parts that turn (`revolute`) or slide (`slider`). Another value makes no body again | Kept | G5 | Yes, in [stage 3 of plan 9](../../plans/2026-12-28-small-site-outcome/stage-3-joints.md) | M |
| `profile.inset` | Op | Profile, distance → Profile | Moves all sides inwards, or outwards below 0. Sides may vanish. Refuses if the outline falls apart or nothing is left | (side, its piece) | Terraces, kerbs | Yes, in [stage 1 of plan 10](../../plans/2026-12-30-other-outlines/stage-1-insets.md) ([guide](../procedural-buildings.md#moving-an-outline)) | M |
| a group with a `row` input (`group.map` in older documents) | Structural | Coll, other inputs → a column for each output | Runs the group once for each row. A rule for groups, not an op | The table's ids | G5 | Yes, in [stage 1 of plan 9](../../plans/2026-12-28-small-site-outcome/stage-1-rows.md) | M |
| `row.number` | Op | row, name → number | A number from a column of the row | – | G5 | Yes, in stage 1 of plan 9 | S |
| `row.text` | Op | row, name → text | A text from a column of the row, such as its `key` | – | G5 | Yes, in [stage 3 of plan 10](../../plans/2026-12-30-other-outlines/stage-3-table.md) | S |
| `row.seed` | Op | row, seed, name → seed | A seed for each row, from its draw key | – | G5 | Yes, in stage 1 of plan 9 | S |
| `place.points` | Op | list of places → Coll | Frames from a list that a user types: key, x, y and direction. `place_point.add` makes the list inside a group | The entry's key, else its place | G5 | Yes, in stage 1 of plan 9 | S |

### After the minimum set
- **Straight skeleton**: built in plan 10, with `profile.inset` and roofs on any outline. Parcels need streets first.
- **Boolean node** over `csg/`. The engine exists, so this is mostly a wrapper. No generator above needs it.
- **Curved sweep**, **loft**, **thicken**, **bevel**, and a general **split face**. None of G1 to G5 uses
  them.
- **Mate solver** for closed loops, **attribute transfer by distance**, and the script language.

## 4. Check of the order

Each generator was walked through its nodes.

| Generator | Path through the nodes | Latest stage |
|---|---|---|
| G1 | input → profile.make → frame.fit → series → extrude → roof.pitched → shape.faces, filter → layout.grid → random.pick → face.openings → attr.set, shape.set_faces → body.finish → proto.make.body → place.set → output | 1 |
| G2 | section.make → revolve, and extrude → shape.mirror → body.finish → proto.make.body with connector.add (pole, insulator, cross-arm); curve.polyline → curve.stations → place.offset (ground heights) → place.at (poles) → place.connectors → place.at → place.mate (cross-arms) → place.connectors → filter (by the connector's kind) → place.at → place.mate (insulators) → place.connectors → filter, attr.join → wire.span; for one body: assembly.add → body.realize; section.make → sweep (fence, wall) → body.finish → body.set_columns (porosity) → proto.make.body → place.set → output | 2 |
| G3 | input → terrain.grid → terrain.body; curve.alignment → curve.stations; road.section → corridor.fit → corridor.place → body.finish → output | 3 |
| G4 | sample.lattice → random.pick, random.value, column.by_text → prune.spacing → query.inside, query.distance, corridor.clearance, field.noise → logic, filter → ground.height, place.offset, random.turn, place.turn → random.pick, column.join_text, column.lookup → place.at (section.make → revolve → body.finish → proto.make.body for the plants) → stand.measure, aggregate, stand.layers → output | 4 |
| G5 | input → terrain.grid → ground.follow, terrain.level_along (beside the road) → place.points, column.by_text, attr.set → ground.height, place.offset → terrain.level → ground.drape, terrain.level_along (drive) → a group for each row (G1, with `row.number` and `row.seed`) → place.at → groups for fence, gate, mast and lamp (G2) → place.joint (gate, camera) → assembly.add → assembly.place (masts, lamps) → corridor.fit → corridor.keep_clear → corridor.place → G4 for the plants → output | 5 |

**G2's whole path is proven:** plan 6 ran it from texts without coredcc, as a line of placed parts, as a line of joined poles, and as a fence with a noise wall
([stage 5](../../plans/2026-12-24-barriers-and-power-lines-outcome/stage-5-proof.md)). The insulators sit on connectors of the cross-arm, so no array is needed.

**G3's whole path is proven:** plan 7 ran it from texts without coredcc, as a tile with a road, and with G2's power line and G1's building beside the road
([stage 7](../../plans/2026-12-25-terrain-and-road-outcome/stage-7-proof.md)).

**G4's whole path is proven:** plan 8 ran it from texts without coredcc, as a wood of 2 km × 2 km with a road, a clearing and a power line
([stage 9](../../plans/2026-12-27-vegetation-stand-outcome/stage-9-proof.md)). The spacing comes before the masks, and not after them as this table had it: a mask
then takes plants out and moves no other one.

**G5's whole path is proven:** plan 9 ran it from texts without coredcc, as a compound with a road and a wood on 18 different sites
([stage 5](../../plans/2026-12-28-small-site-outcome/stage-5-site.md)). It needed neither `profile.inset`, which came later, nor `merge`.

**G1's whole path is proven:** plan 5 ran it from a text without coredcc, once with a flat roof and once with `roof.pitched`, with a `switch` for the level of
detail before the materials ([stage 5](../../plans/2026-12-24-simple-building-outcome/stage-5-proof.md)).

What the walk changed:
- **The placement record moved from stage 2 to stage 1.** G1 builds in its own frame, so it needs one to be
  put in the world.
- **Inset moved out of stage 1.** Parapets no longer need it.
- **Revolve moved from stage 4 to stage 2,** because poles need it before trees do.
- **G2 takes ground height as an optional column,** because `ground.height` arrives in stage 3. The column has to be made from the line's own
  stations, since a column fits rows only by their ids. So the group for the line takes the stations as an input.
- **Simple fastening is in stage 2** and typed mates in stage 5, since crossarms and wires need only the
  first.

Stages 0 and 1 can be built side by side. The stage 1 operators are plain functions with their own tests, and
need the evaluator only when they become nodes. G1 was to be finished when it runs from IR text without coredcc, which it does since plan 5.
