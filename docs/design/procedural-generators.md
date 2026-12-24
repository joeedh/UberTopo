# Procedural generators: proposed minimum set

> **Scope:** the procedural system is general. It isn't exclusive to the outdoor environment generators that are
> built first; they are only its first users. Nodes, the evaluator and the placement record shouldn't assume
> outdoor environments.

Status: **draft**, 2026-12-20. The owner accepted the recommendations of §8 (PD-003 to PD-008 in
[procedural-decisions.md](../procedural-decisions.md)). The node lists and the rest are still proposals. This is
not an implementation plan.

Background: [procedural-core.md](procedural-core.md), [procedural-decisions.md](../procedural-decisions.md),
[procedural-tasklist.md](../plans/procedural-tasklist.md), DEC-025 and DEC-027 in
[decisions.md](../decisions.md). R-numbers are the requirements in §8 of the
[requirements matrix](../research/simulation-requirements/requirements-matrix.md). Code paths are under
`source/ubertopo/`. "Exists" was checked in the source on 2026-12-20; nothing was built or run.

## 1. Summary

| Order | Generator | What it adds to the system |
|---|---|---|
| G1 | Simple building | Extrusion, openings, named parts, regions, levels of detail |
| G2 | Barriers and power lines | Curves, sweeps, mirror, instancing, connectors |
| G3 | Terrain tile with a road | Curved surfaces, editing one generator's output from another |
| G4 | Vegetation stand | Scatter, fields, spatial queries, large instance counts |
| G5 | Small site (fenced compound) | Groups inside groups, seeds, moving assemblies, all the others together |

- **First generator: G1, the simple building.**
  - Buildings are the main reflectors and occluders for both acoustics and cameras.
  - It needs the fewest new nodes (10 beyond the evaluator's own) and no curves, instancing or terrain.
  - It tests what is most expensive to get wrong: ids that survive a change of storey count or window spacing.
  - Roads already exist as C++ for one fixed layout, so they would test the graph less. See question 1.
- **Keep the first version small:** flat roofs with parapets, plus pitched roofs on rectangular plans only.
  Roofs on arbitrary footprints need the straight skeleton, which is the first item after the minimum set.
- **Assemblies:** use Onshape's idea of one typed mate between two connectors, and require connectors to be
  declared and named. Place parts along a tree; report a closed loop as an error for now.
- **Houdini:** take copy-to-points with attributes, packed instances, named groups as attributes and stable
  scatter. Reject element numbers as identity, and references that bypass the wires.

## 2. The generators

### G1. Simple building
- **Input:** a collection of footprints (polygons, holes allowed) with storey count or height, roof type and
  seed.
- **Output per building:** storeys as regions, walls, floors, roof, parapet, windows and doors. Faces are
  tagged with a semantic class and a material name.
- **Levels of detail** come from switches on one graph: block, block with roof, block with openings. A wall
  keeps its id in all three (R7).
- **Why it is in the set:** "all building types" in [requirements.md](../requirements.md); R1, R2, R3 and R7.
- **Depends on:** stages 0 and 1.
- **Proves:** regions and their occupancy come out right, openings are real holes with a separate pane face,
  and adding a storey leaves the ids of the others alone.

### G2. Barriers and power lines
- **Output:** fences (sheets with a porosity attribute), noise and perimeter walls, rows of poles or simple
  towers, and catenary wires between them.
- **Why it is in the set:** R13 (wires) and R1 (sheets and wires beside solids). Wires endanger drones, and
  noise walls add diffracting edges. Poles are also places to mount sensors.
- **Depends on:** stages 0 to 2. Ground height is an optional column, so it works on flat ground before G3
  exists.
- **Proves:** instancing, the placement record, connectors, and sweep. It is the smallest generator that does.

### G3. Terrain tile with a road
- **Output:** a terrain sheet from height samples, with one road corridor: lanes, shoulders, cut and fill
  slopes.
- **Why it is in the set:** road networks are a stated requirement; R10 (terrain and ground cover) and R13.
- **Depends on:** stages 0 to 3.
- **Proves:** certified curved surfaces work inside a graph, and one generator can change another's output.
- **Limits:** one road that crosses the tile. No junctions, bridges or synthetic terrain shapes.

### G4. Vegetation stand
- **Output:** trees and shrubs as instances of a few prototypes per species, plus a stand record with height,
  stem density and leaf-area profile for the simulations that treat vegetation as a volume.
- **Why it is in the set:** forests, swamps and deserts are requirements; R9 is a "must" and asks for both
  forms.
- **Depends on:** stages 0 to 4.
- **Proves:** that scatter is stable: changing a density mask adds or removes trees and renames none. Also
  large instance counts, and region-keyed dependencies (a moved road recomputes only the trees near it).
- **Limits:** simple tree shapes (tapered trunk, crown hull). No branching growth model.

### G5. Small site
- **Output:** a fenced compound: perimeter, a gate that opens, two or three buildings, a camera mast that pans
  and tilts, lighting poles, a road to the gate and planting that keeps clear of all of it.
- **Why it is in the set:** vulnerability surveys are about sites (R17), and R18 wants one generator's
  parameters exposed through another.
- **Depends on:** stages 0 to 5 and G1 to G4.
- **Proves:** nested groups, per-instance seeds (PD-002), moving mates, and reuse of cached results.

### Left out, and why

| Left out | Reason | When |
|---|---|---|
| Roofs on any footprint | Need a robust straight skeleton, which is a project of its own | First after the minimum |
| Lakes and rivers | Shorelines need surface intersection queries, planned for P4d | Second after the minimum |
| Junctions, street networks, parcels | Junction surfaces are the hardest part of roads; parcels also want the skeleton | After water |
| Terrain synthesis | Plain noise gives wrong valleys ([terrain.md](../research/environment-generation/terrain.md) §3.1); imported heights do for now | After junctions |
| Interiors, stairs | Not needed until indoor scenes are confirmed as a goal | Open |
| Vehicles | A use of assemblies, so G5 covers the mechanism | With skeletal work |
| Industrial plants, airports | Site templates over the same nodes | After G5 |

## 3. Helper nodes by stage

How to read the tables:
- **Types.** `Coll`: keyed collection of records with named columns. `Profile`: flat polygons with holes, or
  open polylines, in a frame. `Body`: a cell complex. `Proto`: a reusable body with connectors. `Place`: a
  collection of placements. `Ref`: a wired persistent id.
- **Ids.** Every new element is `H128(parent id, node id, discriminator)`, as `derive_generator` in
  `ident/id.h` already does. The "Id discriminator" column gives the last part. "Kept" means no new ids.
- **Effort:** S, M or L, relative to each other.
- Every node takes whole collections, so one node handles one footprint or ten thousand.
- **Kind** says what a node becomes in the IR (proposed):
  - **Op:** an entry in the op table, with a version, typed inputs and outputs, an id rule and a C++ function.
  - **Structural:** part of the IR itself, because the evaluator has to understand it. `switch` runs only the
    chosen branch, and `group.map` runs a graph once per element.
  - **Group:** no op of its own. It is a graph of other nodes, shipped as a library group.
  - A node should be a group unless that would be slow or lose stable ids, because every op has a version to
    maintain.
- **What the groups need from the ops:** `layout.grid` and the arrays work as groups only if `series` can make
  one series per element of a collection (rows, then columns in each row), and `math` can build frames. If
  either turns out awkward, they become ops.
- **One mate op (PD-009):** fastening is `place.mate` with the type fastened. Stage 2 ships only that type, and
  stage 5 adds the moving ones to the same op.

### Stage 0. Graph basics (no geometry)

The [bridge spike](../plans/2026-12-23-bridge-spike-outcome.md) built `input`, `output` and `group`, not the others.

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Effort |
|---|---|---|---|---|---|---|
| `input`, `output` | Structural | name, type ↔ any | Named inputs and results of a run or group | Kept | all | S |
| `literal` | Structural | → number, vector, text, flag | Constants. Refuses `Ref` (DEC-025) | – | all | S |
| `math`, `compare`, `logic` | Op | scalars or columns → same | Arithmetic per element; a scalar applies to every element | Kept | all | M |
| `attr.set`, `attr.get` | Op | Coll, name, column ↔ Coll | Writes or reads a named, typed column | Kept | all | S |
| `attr.join` | Op | Coll, Ref column, Coll → Coll | Copies columns from the element each Ref names | Kept | G2–G5 | S |
| `filter` | Op | Coll, flag column → two Colls | Splits into matching and the rest | Kept | all | S |
| `select` | Op | flag column, a, b → column | Chooses per element | Kept | all | S |
| `switch` | Structural | choice, several values → one | Chooses a whole value; evaluates only that one | Kept | all | S |
| `merge` | Op | Colls → Coll | Union by key; equal keys from two inputs are an error | Kept | all | S |
| `series` | Op | first, count → Coll | Records numbered from an anchor (storey −1, 0, 1 …) | The number | G1–G3 | S |
| `aggregate` | Op | Coll, column, group key → Coll | Count, sum, min, max | Group key | G1, G4, G5 | S |
| `seed.derive` | Op | seed, name or id → seed | A separate seed per purpose or instance | – | all | S |
| `random.value`, `random.pick` | Op | Coll, seed, name, range or weights → column | Random number or weighted choice per element id | Kept | all | S |
| `resolve` | Op | external id or connector name → Ref, status | The only way for a name from outside to become a Ref | Kept | G2, G5 | M |
| `group` | Structural | definition, inputs, seed → outputs | Calls another graph | See §6.5 | G5 | M |

- The random generator under `random.*` exists (Philox `Stream`, litestl `util/rng.h`), and so does the id
  hash.
- There is no sort node, because collections are always in key order. Ranking by a column waits until
  something needs it.
- Work that isn't a node: op table, text form of the IR, cache, and the bridge from `GraphDef`. The spike has a
  first version of each.

### Stage 1. Buildings (completes G1)

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `profile.make` | Op | points or width and depth → Profile | Builds and checks polygons: winding, crossings, tiny edges | Corner key from the input; else index, flagged unstable | all | No (checks partly: `geom/predicates.h`) | M |
| `frame.fit` | Op | Profile → Profile, frame | Moves a footprint into its own axis-aligned frame | Kept | G1, G5 | No | S |
| `measure` | Op | Coll or Body → columns | Length, area, volume, normal, bounds | Kept | all | Partly: `topo/face_volume.h` | S |
| `extrude` | Op | Profile, levels, caps on or off → Body | Walls, floors and ceilings for a stack of levels; an open profile gives a sheet | (side, level), (cap, level) | G1, G2, G4 | Tests only: `tests/support/prisms.h` | M |
| `body.elements` | Op | Body, kind → Coll | Faces, edges or regions as records, to filter and tag; tags can be written back | Kept | all | No | S |
| `layout.grid` | Group | lengths, module, margins, anchor → Coll of rectangles | Bays and windows on a wall, as data only | (column, row) from the anchor | G1, G5 | No | S |
| `face.openings` | Op | Body, face Refs, rectangles, depth → Body | Rebuilds each wall with holes; adds reveals and panes | (rectangle key, pane or reveal side) | G1 | Partly: `Editor::make_face` with holes, `kill_face` | M |
| `roof.pitched` | Op | Body, kind, pitch → Body | Gable, hip or shed on a rectangular plan; refuses others | (eave edge key) | G1 | Tests only: `tests/support/csg_buildings.h` | S |
| `body.finish` | Op | Body, occupancy by tag → Body | Builds regions, states solid or empty, validates | Kept | all | Yes: `topo/regions.h`, `topo/occupancy.h` | S |
| `place.set` | Op | Body or Proto, transform, parent → Place | One placement record | Given key | all | No | S |

- **A parapet needs no node of its own.** It is one more extrusion level above the roof with its cap turned
  off, which gives a sheet standing on the roof's edge.
- **Openings are planned as rectangles first and cut last.** The layout can then be inspected, overridden or
  skipped at a coarse level of detail, without touching geometry.

### Stage 2. Curves, sweeps and instancing (completes G2)

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `curve.polyline` | Op | points → curve | Straight runs between points | Input keys | G2, G5 | Yes: `curves/polyline.h` | S |
| `curve.stations` | Op | curve, spacing, anchor → Coll of frames | Points at regular distances, at corners, and at given marks | (mark key) or station number from the anchor | G2, G3, G5 | Partly: evaluators in `curves/curve.h`; no general arc-length sampling node | M |
| `array.linear`, `array.radial` | Group | count, step → Coll of frames | Frames in a row, grid or ring | (i, j) | G2, G5 | No | S |
| `sweep` | Op | Profile, polyline, corner rule → Body | Straight prisms with mitred corners; upright or minimally twisting | (profile edge, path segment) | G2, G5 | No; a curved `Sweep` surface is planned for P4d | M |
| `revolve` | Op | Profile, segments → Body | Faceted turned shape: poles, trunks, tanks | (profile edge, segment) | G2, G4 | Tests only, on UV meshes: `tests/gen/uv_cases/shapes.h` | S |
| `body.mirror` | Op | Body, plane → Body | Adds the mirrored half; what lies on the plane is shared, not copied | ("mirror"), parent is the source element | G2 | No (Boolean operands can be mirrored: `csg/input.h`) | M |
| `proto.make` | Op | Body → Proto | Makes a shared part, named by its content | Content hash | G2, G4, G5 | Partly: `topo/freeze.h`, `content_hash` in `topo/io.h` | S |
| `connector.add` | Op | Proto, name, frame → Proto | Declares a named attachment frame | (name) | G2, G5 | No | S |
| `place.at` | Op | Coll of frames, Proto (or a choice column), parent → Place | One instance per frame; attributes carry over | Frame key | G2–G5 | No | M |
| `place.mate` (fastened) | Op | Place, connector, parent connector, offset → Place | Positions a part so that two connectors meet. The only mate type until stage 5 | Kept | G2, G5 | No | S |
| `place.connectors` | Op | Place, name → Coll of frames | Connectors of all instances in world space | (instance id, name) | G2, G5 | No | S |
| `wire.span` | Op | pairs of frames, sag → Body | Catenary wires with a radius attribute | (pair key, wire number) | G2 | Partly: `curves/catenary.h`, `Editor::make_edge`, `set_edge_curve` | S |
| `body.realize` | Op | Place → Body | Copies instances into one complex, for analysis that needs it | (instance id, element id) | G5, export | No | M |

- **Mirroring an instance** costs nothing: the placement record carries a mirrored flag. `body.mirror` is only
  for building one symmetric part, such as a tower's cross-arm.
- **Arrays make frames, not geometry.** `place.at` then decides what stands on them.

### Stage 3. Terrain and roads (completes G3)

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `terrain.grid` | Op | height samples, frame → terrain | Wraps a height grid as a smooth surface | – | G3–G5 | Yes: `curves/heightfield.h` | S |
| `terrain.body` | Op | terrain, block size → Body | The sheet, in blocks | (block i, j) | G3, G5 | Tests only: `tests/gen/daylit_road_place.h` | M |
| `ground.height` | Op | terrain, points → height, normal | Puts things on the ground | Kept | G2–G5 | Yes as evaluation: `curves/heightfield.h` | S |
| `curve.alignment` | Op | segments, height profile → curve | Lines, arcs and clothoids with a vertical profile | Segment key | G3, G5 | Yes: `curves/cesaro.h`, `curves/alignment.h` | S |
| `road.section` | Op | lane widths and crossfalls by station → section | Cross-section; each lane has a key and a material name | Lane key | G3, G5 | Yes: `curves/road_build.h` | S |
| `corridor.fit` | Op | alignment, section, terrain, slopes → corridor | Finds where cut and fill meet the ground | (side, station) | G3, G5 | Yes: `curves/daylight.h`, `daylight_build.h` | S |
| `corridor.place` | Op | terrain Body, corridor → Body | Removes the terrain blocks in the way, adds road and slopes, closes the gap | (lane or slope, station interval) | G3, G5 | Tests only, one fixed layout: `daylit_road_place.h` | L |

### Stage 4. Scatter (completes G4)

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `field.noise` | Op | points, seed, scale → column | Smooth noise for natural variation | Kept | G4 | No; litestl has none | S |
| `sample.lattice` | Op | area, spacing, seed → Coll of points | Jittered points on a fixed world grid | (cell, sub-index) | G4, G5 | No | S |
| `query.inside` | Op | points, Profiles → flag, Ref | Which area a point is in | Kept | G4, G5 | Partly: `point_in_poly_proj`, `geom/predicates.h` | S |
| `query.distance` | Op | points, curves, Profiles or Place → distance, Ref | Nearest thing, up to a limit | Kept | G4, G5 | No; the BVH answers segment and location queries | M |
| `prune.spacing` | Op | points, radius, priority → Coll | Enforces spacing; ties go by id, not by order | Kept | G4 | No | M |
| `stand.record` | Group | area, trees → Coll | Height, stem density and leaf-area profile per stand | Area key | G4 | No | S |

### Stage 5. Sites and moving parts (completes G5)

| Node | Kind | Inputs → outputs | What it does | Id discriminator | Used by | Exists | Effort |
|---|---|---|---|---|---|---|---|
| `place.mate` (moving types) | Op | Place, two connectors, type, values, limits → Place | Adds revolute and slider to the stage 2 op; the free values are inputs | Kept | G5 | No | M |
| `profile.inset` | Op | Profile, distance → Profile | Moves edges inward; refuses if an edge would vanish | (source edge) | G5 | No (`curves/offset.h` offsets road curves only) | M |
| `group.map` | Structural | definition, Coll, seed column → outputs | Calls a graph once per element | Element key | G5 | No; coredcc's foreach isn't available to this graph kind | M |

### After the minimum set
- **Straight skeleton**, then general roofs, full inset and parcels.
- **Boolean node** over `csg/`. The engine exists, so this is mostly a wrapper. No generator above needs it.
- **Curved sweep**, **loft**, **thicken**, **bevel**, and a general **split face**. None of G1 to G5 uses
  them.
- **Mate solver** for closed loops, **attribute transfer by distance**, and the script language.

## 4. Check of the order

Each generator was walked through its nodes.

| Generator | Path through the nodes | Latest stage |
|---|---|---|
| G1 | input → profile.make → frame.fit → series → extrude → roof.pitched → body.elements, filter, measure → layout.grid → random.pick → face.openings → attr.set → body.finish → place.set → output | 1 |
| G2 | curve.polyline → curve.stations; revolve, extrude, body.mirror → proto.make → connector.add; array.linear (insulators along a cross-arm) → place.at → resolve (connector names) → place.mate (fastened) → place.connectors → attr.join → wire.span; extrude (fence) and sweep (wall) → body.finish → output | 2 |
| G3 | input → terrain.grid → terrain.body; curve.alignment → curve.stations; road.section → corridor.fit → corridor.place → body.finish → output | 3 |
| G4 | sample.lattice → field.noise → query.inside, query.distance → filter → prune.spacing → random.pick → ground.height → place.at (revolve, extrude, proto.make for the trees); aggregate → stand.record → output | 4 |
| G5 | profile.inset → layout.grid → seed.derive → group.map (G1) → group (G2, G3, G4) → place.mate (gate, mast) → merge → output | 5 |

What the walk changed:
- **The placement record moved from stage 2 to stage 1.** G1 builds in its own frame, so it needs one to be
  put in the world.
- **Inset moved out of stage 1.** Parapets no longer need it.
- **Revolve moved from stage 4 to stage 2,** because poles need it before trees do.
- **G2 takes ground height as an optional column,** because `ground.height` arrives in stage 3.
- **Simple fastening is in stage 2** and typed mates in stage 5, since crossarms and wires need only the
  first.

Stages 0 and 1 can be built side by side. The stage 1 operators are plain functions with their own tests, and
need the evaluator only when they become nodes. G1 is finished when it runs from IR text without coredcc.

## 5. Assemblies

### Onshape and SolidWorks compared

| Topic | Onshape | SolidWorks | Better for generators |
|---|---|---|---|
| What a mate joins | Two mate connectors: frames on or between entities [1][2] | Usually the geometry itself: faces, edges, planes; also named mate references with up to three entities [6] | Frames |
| Mates per pair | Exactly one, whose type gives the free motion [1] | Often about three, each removing part of the motion, by Onshape's own account [3] | One typed mate |
| Types | Fastened, revolute, slider, cylindrical, planar, pin slot, ball, parallel; also tangent and width [1] | Geometric mates, limit mates, and mechanical ones such as hinge, gear, screw and slot (†, help search) | About equal in reach |
| Limits | Per free motion of the mate [1] | Limit distance and limit angle mates; the help advises using few, as they solve slowly [7] | Onshape's, as plain data |
| Coupled motion | Relations between mates: gear, rack and pinion, screw, linear [4] | Mechanical mates | Relations; not needed yet |
| Solving | Not verified | All mates at once, in any order; the help warns against loops and redundant mates [7][8] | Neither: directed placement first |
| Rigid sets | Group; it goes by part origins and ignores geometry changes [5] | Rigid subassemblies (unverified) | A subtree does this |
| A referenced face disappears | The connector loses its reference. The repair tool can't replace connectors [9] | The mate dangles and needs a new face; many can be fixed at once [10] | Neither |
| A part is replaced | Mates are reapplied. By a staff forum answer, that needs matching internal ids; explicit connectors are the usual workaround [11] | Mates can reattach by entity name [12] | Both work best with **names** |
| Editing in context | A saved context, updated only on command [13] | Updates while the assembly is open; references can be locked or broken [14] | Explicit update |

### Does "Onshape is better in some respects" hold?
- **Yes, for the model.** One typed mate per pair is less data, can't contradict itself within a pair, and
  states the free motion directly. That motion is what a joint needs.
- **Yes, for editing in context.** An explicit context fits DEC-025: a dependency is a wired input, never a
  hidden one.
- **No, for surviving changes.** Onshape's connectors still rest on faces and edges unless someone places them
  with care, and its repair tool leaves them out. SolidWorks has named references and broader tools for
  replacing them.
- **No, for closed loops.** One mate per pair doesn't remove loops through several parts. Those need a solver
  in either program.

### Recommendation
- Take Onshape's mate, and take naming from both. **Connectors are always declared and named by the graph that
  makes the part.** None is inferred from a face.
- A connector's frame is computed from the part's parameters. If the part changes, the frame follows, and the
  mate names the same connector.
- A missing name is an error that says which part and which connector. Nothing silently attaches to another
  one.

### Minimum version
- **One placement record:** id, parent, prototype, transform, mirrored flag, attributes. Instances, assemblies
  and joints all use it. Scattered objects use the same record in flat arrays, usually with one shared parent.
- **Mates:** fastened (stage 2), then revolute and slider with values and limits (stage 5). The other types
  differ only in which motions are free, so they can be added as data.
- **Directed:** each part has one parent. A value outside its limits is an error.
- **Loops are reported** with the path of parts, like untagged cycles in a graph.
- **Joint motion is an input of the run.** The skeletal system in coredcc (PD-001) or a simulation can supply
  it.

### What waits
- A solver for closed loops, relations such as gears, tangent and width mates.
- Attaching parts by searching for matching geometry, as Onshape's Replicate does. `place.connectors` covers
  the need with names.
- Editing one part against another in the editor.

## 6. Hard parts and risks

### 6.1 Slanted faces must be exactly flat
- The builder refuses a face whose points aren't exactly in one plane, unless the complex opts in to
  *projected* faces (`BuildPolicy::allow_projectable_faces`, `topo/builder.h`).
- A vertical wall is always exact. A window in a wall that isn't along an axis usually isn't: its corners get
  rounded off the plane. The same goes for pitched roofs on irregular plans, mitred sweeps and tapered poles.
- **Proposed:** build each building in its own axis-aligned frame (`frame.fit`), and opt in to projected faces
  for the rest.
- The builder refuses wires lying in a projected face, so imprinting an opening there is unlikely to work.
  That is why `face.openings` rebuilds the wall with its holes. I read this in the code and didn't test it.

### 6.2 Curved shapes and Booleans don't mix
- Booleans take `Lattice` operands only, refuse surfaced faces and wires, and place operands only by quarter
  turns and whole-quantum shifts ([08-booleans.md](core-data-model/08-booleans.md) §1).
- So a swept pipe with a true curved surface couldn't be cut by a Boolean. Early sweeps are faceted partly for
  this reason. Roads keep their own surface and their own way of cutting terrain.

### 6.3 Two ways to build geometry
- `CLAUDE.md` says a modeling operator is a function over `Editor<C>`. The data model says generators use the
  bulk builder ([01-cell-complex.md](core-data-model/01-cell-complex.md) §7). The editor checks and journals
  every step, which is wasted on a new body.
- The builder takes no curves or surfaces, so curved bodies need an editor pass afterwards, as the road tests
  do.
- **Accepted (PD-005):** each operator first computes its points, loops and ids with a shared function. Operators that
  make a new body write them through the builder; operators that change a body use the editor.

### 6.4 Mirror
- Mirroring reverses face winding and swaps front and back, so region hints and per-side attributes have to
  swap too.
- Copying everything and welding would let the smaller of two ids win. Sharing what lies on the plane avoids
  that.
- A face lying in the mirror plane would end up inside the result, so it should be refused or removed on
  request.
- It is exact only about axis-aligned planes at whole or half quanta.

### 6.5 Ids inside groups and instances
- Cached results can be shared between equal groups (PD-002) only if their ids don't contain the caller's
  path.
- **Proven by the spike, with a change:** ids are relative inside a group and completed at its border, but only
  those made in that group. Others keep theirs ([procedural-core §3.4](procedural-core.md)).
- Every value with ids carries the pairs (group node, inner id), not only a `Ref`. A placement can use the same
  pair: (instance id, id inside the prototype).

### 6.6 Other risks
- **The evaluator can't know geometry types.** `proc/` may link only litestl and `ident/`, so geometry
  operators and value types register from their own target. The spike does this, and it works.
- **Generalising the road** is the largest single item. The test code assumes one road and a fixed grid of
  blocks.
- **Instances don't touch the ground topologically.** A pole and its wire meet by position, not by a shared
  vertex, and a building isn't joined to the terrain. An analysis that needs contact must realize them first.
- **Read regions.** G4 is the first generator that needs queries to report what they read (OI-PC-7). It is
  still open.
- **Bevel** has no single meaning on an edge with three or more faces. When it comes, it should start with
  edges that have exactly two faces and refuse the rest.
- **Index-based corner keys.** A footprint without ids of its own gets numbered corners. Adding a corner then
  renames the walls after it, so the node reports such ids as unstable.

## 7. Houdini

| Idea | Verdict | Reason |
|---|---|---|
| Copy to Points with per-point attributes [15] | **Now** (`place.at`) | The best pattern for instancing. Its piece attribute matches variants by value, not position |
| Instance attributes: orientation, scale, pivot and others [16] | **Now, smaller** | Houdini has many overlapping ones with an order of precedence. We need one transform |
| Packed primitives [17] | **Now** (`Proto`, `Place`) | Shared geometry that can't be edited until unpacked, which is how `body.realize` works |
| Groups [18] | **Now, as flag columns** | Useful for passing on "the front faces". Element-number patterns are rejected |
| PolyExtrude's outputs for front, back and side [19] | **Now** | `extrude` tags its faces the same way |
| Scatter [20] | **Now, changed** | Its points can shift when the input changes. A world grid keeps them |
| Sweep [21] | **Now, smaller** | Take the frame rule and the per-station scale and twist later |
| Resample [22] | **Now** (`curve.stations`) | Even spacing along a curve, but with anchored station numbers |
| Switch, Merge | **Now** | Choice by value, union by key |
| Sort | **Reject** | Order carries no meaning here |
| For-Each over pieces [23] | **Later** (`group.map`, stage 5) | Most nodes already take whole collections. Its renumbering is rejected |
| Attribute Wrangle [24] | **Later** (the script language) | Until then: `math`, `select`, `attr.join`. Expect long graphs; G1 will show how long |
| Boolean [25] | **Later** | Ours exists. Its seam and inside/outside groups are worth copying |
| Attribute Transfer [26] | **Later** | Matches by distance. `attr.join` by Ref is exact and covers G1 to G5 |
| Heightfield masks and layers [27] | **Later** | Masks are a good model for terrain synthesis. G3 only imports heights |
| Digital assets: a network with a chosen interface | **Now** (`group`) | Already in the design. Version pinning is extra work in coredcc |
| Parameter expressions that read other nodes | **Reject** | Hidden dependencies, against DEC-025 |
| `@ptnum` and element numbers as identity | **Reject** | One insertion upstream changes everything after it |

**Without the script language,** the stage 0 nodes have to cover per-element formulas. If G1 needs more than
about ten math nodes in a row anywhere, that is a reason to bring a small expression node forward.

## 8. Questions for the owner

Answered on 2026-12-20: yes to every recommendation below (PD-003 to PD-008).

1. **Buildings or roads first?** Recommended: buildings. Roads would show curves and terrain sooner, but
   mostly repackage code that exists. G3 depends on G2 only for stations, so it can move up if you prefer.
2. **Is a building's inside empty or solid?** Recommended: empty, with one region per storey and walls as
   single faces carrying a thickness attribute. Opening a window then really joins the room to the outside.
   Solid blocks are simpler, but an open window would lead nowhere. It can't be left unstated (DEC-028).
3. **May operators that make a new body use the builder instead of the editor?** Recommended: yes. It changes
   the wording of the rule in `CLAUDE.md`. Operators that change a body stay on the editor.
4. **Is the straight skeleton part of the minimum?** Recommended: no, but first after it. Without it, pitched
   roofs work only on rectangles, and other footprints get flat roofs.
5. **Is water part of the minimum?** Recommended: no, second after it. It is in the requirements, so this is a
   real gap until then.
6. **Do generators build in `Lattice` coordinates?** Recommended: yes, for every body. It gives exact results
   and keeps Booleans possible later. `double` would avoid choosing a quantum per prototype.

## 9. Sources

Read directly on 2026-12-20, except where marked. † means read through a search summary only: SolidWorks help
pages didn't load, and the Onshape pages so marked weren't opened.

1. Onshape, Mates: https://cad.onshape.com/help/Content/Assembly/mates.htm
2. Onshape, Mate connector: https://cad.onshape.com/help/Content/mateconnector.htm
3. Onshape blog (marketing): https://www.onshape.com/en/blog/build-assemblies-faster-mate-connectors
4. Onshape, Relations: https://cad.onshape.com/help/Content/Assembly/relations.htm
5. Onshape, Group: https://cad.onshape.com/help/Content/Assembly/group.htm . Replicate (§5):
   https://cad.onshape.com/help/Content/Assembly/replicate.htm
6. † SolidWorks, Mate References: https://help.solidworks.com/2025/English/SolidWorks/sldworks/c_Mate_References_Overview_SWassy.htm
7. † SolidWorks, Best Practices for Mates: https://help.solidworks.com/2023/english/SolidWorks/sldworks/c_best_practices_for_mates_swassy.htm
8. † SolidWorks, Mates: https://help.solidworks.com/2021/English/SolidWorks/sldworks/c_Mates_Overview_Assemblies.htm
9. † Onshape, Repairing: https://cad.onshape.com/help/Content/Document/repairing.htm
10. † SolidWorks, Mates to Dangling Geometry: https://help.solidworks.com/2021/english/SolidWorks/sldworks/c_Example_Mates_to_Dangling_Geometry.htm
11. † Onshape, Replace instance: https://cad.onshape.com/help/Content/Assembly/replace_instance.htm ; forum:
    https://forum.onshape.com/discussion/15231/how-to-keep-the-mates-when-i-do-a-replace-instance
12. † SolidWorks, Replace: https://help.solidworks.com/2025/english/SolidWorks/sldworks/hidd_dve_replace_comps.htm
13. † Onshape, Modeling in context: https://cad.onshape.com/help/Content/Assembly/modeling_in_context.htm
14. † SolidWorks, Update Path:
    https://help.solidworks.com/2020/English/SolidWorks/sldworks/c_Understanding_the_Update_Path.htm ; locking and breaking: https://help.solidworks.com/2020/english/SolidWorks/sldworks/t_locking_and_breaking_external_references.htm

SideFX documentation, under https://www.sidefx.com/docs/houdini/ :
15 `nodes/sop/copytopoints.html`, 16 `copy/instanceattrs.html`, 17 `model/packed.html`, 18
`model/groups.html`, 19 `nodes/sop/polyextrude.html`, 20 `nodes/sop/scatter.html`, 21 `nodes/sop/sweep.html`, 22
`nodes/sop/resample.html`, 23 `nodes/sop/block_end.html`, 24 `nodes/sop/attribwrangle.html`, 25
`nodes/sop/boolean.html`, 26 `nodes/sop/attribtransfer.html`, 27 `heightfields/index.html`.
