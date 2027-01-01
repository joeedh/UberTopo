# Chamfers, stage 4: the command and the query

Status: **draft 1 (2026-12-31), not reviewed.** Nothing in it is built.

Stage 4 of [the chamfer plan](../2026-12-30-chamfers.md). The operator `ops::chamfer` is finished
([stage 2](stage-2.md), [corner styles](corner-styles-as-built.md), [remaining corners](remaining-corners-as-built.md)).
This stage makes it usable from coredcc, scripts and tools.

Each statement about existing code or measurements is marked:

- **[run]**: tried with a throwaway program or a build.
- **[read]**: read in the code or a document.
- **[assumed]**: neither. The reviewer should start with these.

Statements without a mark are decisions of this plan.

## In short

- **The command** `ubertopo.complex.chamfer` reads its inputs, calls `ops::chamfer`, and reports what was made.
- **The query** `ubertopo.complex.chamferCorners` lists the shapes that each corner can have. It changes nothing.
- **The operator gets one addition:** a function that plans without editing, for the query.
- **UV seams:** the command keeps the islands of each UV layout as they were. This is for the owner to decide
  ([question 1](#questions-for-the-owner)).
- **Dragging a distance** works by running the last command again, which coredcc can already do. The command isn't interactive
  ([question 2](#questions-for-the-owner)).
- **Five steps,** each for one agent.

## The command

`ubertopo.complex.chamfer`, UI name "Chamfer", label `ubertopo.complex.chamfer`, in `dcc/complex_chamfer.h`.
It is registered for `double` only, like all other commands [read].

### Inputs

All inputs are `NotRemembered`, as in `cutBands` [read], and all but `block` are optional.

| Name | Type | Meaning |
|---|---|---|
| `block` | pointer | The complex |
| `keys` or `ids` | list of string, or bytes | The edges, by the shared `add_element_inputs()`. Exactly one of the two |
| `distance` | float | The distance for all edges, on both sides |
| `distanceB` | float | The distance on side B, if it differs. Only with `distance`, which then counts for side A |
| `distances` | list of float | Instead of `distance`: two numbers for each edge, A then B, in the order of the edges |
| `sideKeys` or `sideIds` | list of string, or bytes | Side A of each edge: a face, in the order of the edges. An empty string or 16 zero bytes lets the operator choose |
| `style` | enum | `AUTOMATIC` (default), `POINT`, `FLAT`, `SQUARE` |
| `material` | enum | `AUTOMATIC` (default), `SIDE_A`, `SIDE_B`, `CUSTOM` |
| `materialColumn` | string | The face column that holds the material |
| `materialValue` | bytes | For `CUSTOM`: one element of that column |
| `edgeMaterials` | list of struct | For single edges: `key`, `material`, `materialValue` (optional) |
| `corners` | list of struct | For single corners: `key` (a vertex), and the optional `style`, `way`, `material`, `materialValue` |
| `seed` | string | For the new ids, as in `extrude` and `cutHole` |
| `expectVersion` | int | By the shared `add_version_input()` |

- **Exactly one of `distance` and `distances`** must be given.
- **`materialValue`** has the encoding of `setColumn`: little-endian, and a bool is one byte, 0 or 1 [read]. It is checked with the
  same helper (`check_bools`).
- **Without `sideKeys`** the operator chooses side A: the face on the left, walking along the edge from the end with the smaller id, seen from
  outside [read]. The face isn't easy to guess for a user, so a tool that offers two distances should always give the sides. The
  input's description says so.
- **Edges in one straight line share side A.** The operator takes it from the chamfered edge with the smallest id that names one [read].
- **Structs are used for exceptions only.** Whole lists of edges stay in the parallel form of the other commands, because that is
  shorter in scripts and faster with many edges.
  - Lists of structs are used for outputs by `thickness`, `validate` and `overlaps` [read]. This is the first command here that takes one as input.
    coredcc's TypeScript side turns a plain object into a struct [read].
  - Optional fields of a struct in an input list are allowed by coredcc [read], but no UberTopo test covers them.

### Units

- **Distances are in the units of the mesh's own vertex positions.** `cutBands`, `extrude` and `setPositions` do the same [read].
  An object's matrix isn't applied, so on an object scaled by 2 a distance of 1 looks like 2.
- **On the lattice** the operator counts in lattice steps, and with `float` in the units of the coordinates [read]. No command reaches
  those types, so the command converts nothing.
- **A distance is measured on the face, from the edge to the contact line.** It isn't the width of the chamfer. On a square edge
  with two distances of 1 the chamfer is 1.41 wide. The description says so.

### How a way travels

A way is named by pairs of planes that meet in a new edge. Each plane is an id and a kind (`CornerPlanePair`) [read].

- **The value is bytes:** one byte for the format, 1, then 34 bytes for each pair.
  - A pair is its two planes, each 16 bytes of id, in the byte order of `ids`, and one byte for the kind.
  - The kinds are 0 face, 1 chamfer, 2 end face like a face, 3 end face against a face, 4 end face along an edge, 5 end face against an
    edge, 7 rim. The numbers are fixed by a table in the command's code, not by the C++ enum, as scripts may store them.
  - 6 is a patch. It never occurs in a name, so it is refused.
- **The first byte is needed** because a name can be empty: then all planes meet in one point [read]. An empty name is the one byte 1. Empty
  bytes are refused.
- **A tool hands the bytes back unchanged.** The reader checks size, format and kinds, and sorts the pairs, so a name that a script puts together
  itself also works.
- **Rejected:** a readable string. It would be about 70 characters for each pair, and nobody types ids.

### What the command does

1. `canRun` checks the inputs that don't need planning: the block, a frozen complex, the version, the edges, faces and vertices, sizes, numbers, enums and ways.
2. `exec` notes the islands of each UV layout ([below](#uv-seams)).
3. It calls `ops::chamfer(s.editor(), input, result)` and takes the transaction over with `s.adopt(id)`, as `unwrap` does [read]. The id is
   `Editor::top_id()` after the call; it was seen to change with a chamfer [run].
4. If `regions_dirty`, it calls `s.rebuild_regions()`.
5. It marks the seams that are needed, as a second transaction that it also adopts.
6. It sets the outputs.

- **`s.txn()` must not be used around the operator,** though `extrude` and the others do that.
  - The operator validates at its own commit. Inside an open transaction that moves to the outer commit.
  - Then `chamfer()` says Ok, and the outer commit refuses. The result names no face, and the second attempts of the operator
    (flat corners, if rounding bends a face) never happen [run for the first two, read for the third].
- **If a later step fails,** `EditCommand` undoes the adopted transactions [read]. The mesh is then as before.
- **One undo step** covers all of it. Undo and redo need no code here.
- **Regions and occupancy:** the operator carries the regions over with `set_side_regions` [read], so a rebuild should be rare. If it is needed, it is a
  barrier in the same undo step. Materials and occupancy of regions aren't touched by the command.
- **"Changed nothing" can't happen.** No edges is a refusal, and every chamfer changes the mesh. So the command never calls `setChangedNothing()`.
- **Planning stays out of `canRun`.** A tool's button calls `canRun` often, and planning would run twice for each chamfer. So
  a corner that can't be chamfered is refused by `exec`. Nothing was edited then, and the version stays the same [run].

### Outputs

| Name | Type | Meaning |
|---|---|---|
| `faceIds` | bytes | The chamfers, in the order of the edges |
| `sourceIds` | bytes | The edge that each came from. These edges are gone |
| `followIds` | bytes | The old face that each follows in material and UVs |
| `closingIds` | bytes | All end faces and patches, corner by corner |
| `corners` | list of struct | See below |
| `fellBack` | int | How many corners didn't get what was asked for |
| `flatForRounding` | bool | All automatic corners are flat, because pointed ones would have bent a face by rounding |
| `seams` | int | How many edges were marked as seams, over all layouts |
| `version` | int | After the command |

`corners` has one entry for each fan of faces at a vertex, so a vertex can occur more than once. The fields:

- `key`: the vertex. `vertexStays` says whether it still exists.
- `vertIds`: the new corners (bytes).
- `style`: `POINT`, `FLAT` or `SQUARE`, what was made.
- `way`: the way that was used. Left out for other styles than `POINT`.
- `closingIds`, `closingFollowIds`: this corner's end faces and patch faces, and the face that each follows (bytes). `patch` is true if they are a
  patch. An end face and a patch can't occur at one corner [read].
- `fellBack`: the corner isn't what was asked for.
- `why`: why a style didn't fit: `NONE`, `FACES_CROSS`, `FACE_NOT_SIMPLE`, `PATCH_CROSSES`, `NO_FAN`. If `fellBack` is true and `why` is `NONE`, the
  chosen way doesn't exist any more.

Not in the outputs:

- **The other ways of a corner.** The query lists them, with lines to draw.
- **New edges.** The operator doesn't report them, and they can be read from the new faces.
- **The largest distance that fits,** when the distance was too long. A refused command has no outputs. The message has the scale as
  text, and the query returns it as a number.

### Refusals

- **Form:** `ubertopo.complex.chamfer: <name> at <edge|face|vertex> <key>: <the operator's sentence>`, with the name from
  `chamfer_refusal_name()`. Without an element, ` at …` is left out. The operator's sentences contain no keys [read].
- **The second element** (`ChamferResult::other`) follows as `, with face <key>`.
- **`TooLong`** ends with "All distances times 0.42 fit." The factor is rounded down to 3 digits, so that it really fits.
- **`ops::chamfer` rolls back before it names an element,** so a key in a message is always one that the caller knows [read].

| Refusal | Status | Names |
|---|---|---|
| `NoEdges`, `CustomWithoutColumn`, `ValueSize` | InvalidArgument | nothing, or the edge or vertex with the wrong value |
| `EdgeTwice` | InvalidArgument | the edge |
| `BadDistance`, `NotASide` | InvalidArgument | the edge |
| `BadChoice`, `BadOverride` | InvalidArgument | the vertex or edge |
| `DeadEdge`, `NoColumn` | NotFound | nothing |
| `ColumnGroup`, `BadColumn` | FailedPrecondition | nothing; the command adds the column's name |
| `CurvedEdge`, `WireEdge`, `ManyFaces`, `OpenEdge`, `TooLong` | FailedPrecondition | the edge |
| `SurfacedFace`, `BentFace`, `VirtualFace` | FailedPrecondition | the face |
| `EdgesInLine`, `NoWay`, `TooManyPlanes`, `BadCorner` | FailedPrecondition | the vertex |
| `FlatEdge`, `FoldedFaces`, `FacesCross` | FailedPrecondition | a face or edge at the corner, else the vertex |
| `IdTaken` | FailedPrecondition | the edge or vertex; "use another seed" |
| `Edit` | FailedPrecondition | what the editor refused, and the second face if two cross |

- **The shared readers refuse first** in some cases: an unknown key is NotFound, a malformed one or one given twice is InvalidArgument, an
  old version is FailedPrecondition [read]. So `DeadEdge` and `EdgeTwice` from the operator can't be reached by the command.
- **The mapping is a `switch` without `default`,** so a new refusal gives a compiler warning.
- **Crossing faces:** the general advice of `crossing_text.h` says how to allow crossing for sheets. That is wrong advice for a distance that is too
  long. So the command uses the operator's own sentence, "a chamfer would make two faces cross or touch" [run], and adds "Use a smaller distance."

## The query

`ubertopo.complex.chamferCorners`, in `dcc/complex_chamfer_corners.h`. It is a plain struct with `CommandFlags::NoUndo`, like `thickness`
and `overlaps` [read].

### What it takes and gives

- **It takes the same inputs as the command,** by the same function `add_chamfer_inputs()`. What fits at a corner depends on all
  edges that are selected there and on their distances. So a tool sends the query what it would send the command.
- **One more input,** `vertexKeys` (optional): return only these corners. All corners are still solved.
- **Outputs:** `corners`, `scale`, `tooLongKey`, `version`.
  - `scale`: the distances fit if multiplied by this. 1 or more means that they fit as they are.
  - `tooLongKey`: the edge that limits it. Left out if `scale` is 1 or more.
- **Each entry of `corners`** is a fan, in the same order as in the command:
  - `key`: the vertex. `faceKeys`: the faces around it, so that a tool can tell two fans apart.
  - `choice`: which of the options the command would make now.
  - `fellBack`, `why`: as in the command.
  - `options`: a list of structs, one for each shape that the corner can have.
- **Each option** has:
  - `style`, and `way` for `POINT`. A tool puts both into the command's `corners` unchanged.
  - `fits`, and `why` if it doesn't fit. Only `FLAT` and `SQUARE` can be listed without fitting, so that a tool can show them
    greyed out.
  - `segments`: the new edges at the corner as bytes, six little-endian doubles for each (two points, in the mesh's own coordinates). With these a tool can
    draw each option before the user picks one.
  - `endFace`: whether an end face is made.
- **Order:** the ways of `POINT`, best first, then `FLAT`, then `SQUARE`. With one selected edge at a corner all styles are the
  same [read], so only `POINT` is listed.
- **Two fans at one vertex** share one entry in the command's `corners`, since the operator takes one choice for each vertex. A way goes to the fan that
  has its faces [read]. So choosing ways for both fans isn't possible. That is a limit of the operator, and this stage keeps it.

### What it can't tell

The query plans, but doesn't edit. So these are only found by the command, and the description says so:

- faces that cross somewhere away from the corner
- corners that become flat because of rounding (`flatForRounding`)
- ids that are taken already, as the query leaves that check out

### If planning is refused

- **A refusal of the inputs, a face or a corner** makes the query fail, with the command's status and text under the query's name.
- **Distances that are too long don't make it fail,** since a tool wants the scale then. This is also the way to find the largest distance for a
  slider. The scale is exact only if the corners stay the same at the smaller distance [assumed]. So a tool should ask again with the scaled distances.

### The addition to the operator

`make_plan()` plans without editing [read], and it leaves the version alone [run]. It can't serve the query as it is:

- It is internal (`chamfer_detail`), takes an `Editor<C> &` that isn't const, and stops at the first refusal.
- At a corner with a patch it doesn't look for the ways of `POINT`, and it never tries the other styles [read].
- A style that doesn't fit is logged. A query that tries all styles would fill the log with corners that nobody asked for.

So there is one new public function, in `ops/chamfer/chamfer_corners.h` and `.cc`:

```cpp
struct ChamferCorners {
  struct Option {
    ChamferCornerStyle style; /* not Automatic */
    CornerMisfit misfit;      /* None: it fits */
    CornerWay way;            /* empty if it doesn't fit */
  };
  struct Corner {
    ident::PersistentId vertex;
    litestl::util::Vector<ident::PersistentId> faces;
    litestl::util::Vector<Option> options;
    uint32_t chosen;
    bool fell_back;
    CornerMisfit why;
  };
  litestl::util::Vector<Corner> corners;
  double scale;
  ident::PersistentId too_long;
  ChamferResult refused; /* only its refusal, issue, other and message */
};

template <geom::CoordType C>
topo::EditCode chamfer_corners(const topo::Editor<C> &ed, const ChamferInput &input, ChamferCorners &out);
```

- **It uses the same `Planner`.** All its steps before the ids run as for a chamfer, so `chosen` is what the command would make. Then it asks
  `solve_corner()` and `solve_corner_style()` for what is missing at each corner.
- **The step `check_lengths()` has to run too.** If a straight edge is too short, it solves the corners in that line again in another way [read]. So `chosen` is only known
  after it. Its refusal `TooLong` isn't passed on. It sets the scale only then, so otherwise the scale comes from `shortest()` [read].
- **`make_plan()` and `Planner` take a `const Editor<C> &`.** They only use `complex()` and `find_id()`, which are const [read].
- **The log** isn't written for styles that only the query tries. `solve_corner_style()` itself doesn't log [read]. `solve_corner()` does, if a corner has no
  way. That is wanted for `POINT` at a corner that has a patch too, because those corners are the ones we want to know about.
- **If `POINT` has no way** at a corner with a patch, its options are only `FLAT` and `SQUARE`. That isn't a refusal.
- **`chamfer_plan.cc` has 35.9 KB** of the 40 KB allowed. `solve()` and what belongs to it move to a new `chamfer_solve.cc` first, as a commit without
  other changes.
- **Times:** planning took 0.3 to 0.8 ms on bodies with 1 to 21 chamfers, where the whole chamfer took 1.5 to 7 ms [run]. Solving all styles at all corners may take
  about three times as long [assumed].

## UV seams

### What happens today [run]

Measured on a box, a box on a slab, a house and a pyramid, with all edges chamfered:

- **A chamfer's UVs continue those of the face it follows.** Towards the other face the layout is cut, and the edge isn't
  marked as a seam unless the old edge was one. Edges between two chamfers are always cut.
- **About 40% of the new edges are cut but not marked** if the layout has few seams: 20 of 48 on the box. With a seam at every old edge it is 8 of 48.
- **Rendering is right either way,** since UVs are stored for each corner of a face [assumed].
- **The next unwrap by seams is what differs.** It joins what no seam divides. Usually that is good: the chamfer is then laid out between
  its two faces without a cut.
- **But seams can get gaps.** Where four or more edges meet, a new edge between two islands can be left unmarked. On the pyramid, 3 islands became 1.
  This is the limit that [the corner styles](corner-styles-as-built.md) describe.

### Options

Islands are counted here as an unwrap with `SEAMS` finds them, before the chamfer and after it [run]:

| Body and layout | Before | A: mark nothing | B: mark every cut | C: keep the islands |
|---|---|---|---|---|
| Box, few seams | 2 | 2 | 6 | 2 |
| Box on a slab, few seams | 2 | 2 | 12 | 2 |
| House, few seams | 2 | 2 | 7 | 2 |
| Pyramid, few seams | 3 | **1** | 6 | 3 |
| Box, a seam at each edge | 6 | 6 | 6 | 6 |
| Box on a slab, automatic layout | 9 | 9 | 12 | 9 |
| House, automatic layout | 4 | 4 | 7 | 4 |
| Pyramid, automatic layout | 3 | **2** | 6 | 3 |

- **A: mark nothing.** No work. Islands can run together at some corners.
- **B: mark every new edge where the UVs are cut.** Seams then describe the layout exactly as it is now. Each chamfer splits an
  island, and the user has to remove those seams by hand.
- **C: mark only what keeps the islands apart (recommended).** A new edge becomes a seam if its two faces belong to different islands, where a new face
  belongs to the island of the face it follows. The pyramid needs 2 marks, the other bodies none.
  - With C the layout still has cuts without seams, until the next unwrap. That is the same as today.

### How C is built

- **By the command, not by the operator.** `ubertopo_ops` doesn't link `ubertopo_uv`, and it shouldn't know about layouts.
- **The work is a function in the run part,** `uv/keep_islands.h` and `.cc`, so that generators can use it without coredcc:
  - `uv::Islands islands_of(const Complex &, layout)`, before the edit: an island number for each face id. It uses `ChartSet` in its mode `Seams`,
    so there is only one rule for what an island is.
  - `uv::keep_islands(Editor &, const Islands &, faces, verts, &txn, &marked)`, after the edit. `faces` are pairs of a new face and the face it follows, `verts`
    the vertices whose edges are looked at. The command passes `corners[].verts`, as every new edge has an end there [assumed: follows from how the plan makes its edges].
- **For which layouts:** each one on the complex (`uv::layouts()`), not only the active one.
- **In which column:** `uv.<name>.seam`, one bool for each edge [read].
- **A missing seam column** reads as "no seams" [read]. Then a connected mesh is one island, and no edge has to be marked. So the command never adds a
  column, and there is no barrier. Layouts made by `unwrap` always have the column [read].
- **If the old edge was a seam already,** the operator copies the mark to the contact line on the side that isn't followed [read]. The other contact line stays unmarked, so the
  chamfer goes on belonging to its face. C only adds marks and never clears one.
- **Edges with more than two faces** always divide islands in an unwrap [read]. They are skipped.
- **A seam that ends inside an island** (a dart) can still get a gap at a corner. The islands stay the same. Only the next unwrap may be a little more distorted there.
- **Cost:** it visits all faces of the mesh once for each layout before the chamfer. Meshes without layouts pay nothing.
  Step 4 measures it on a mesh of 100,000 faces.

## Dragging a distance

- **coredcc can already do it.** `CommandExecutor::rerunHead()`, in TypeScript `rerunLast(ctx, {distance})`, undoes the last command and runs it again with the
  changed inputs [read].
  - Inputs that aren't given keep their last values. The step stays one step in the history.
  - If the new run is refused, the old result is put back and stays [read]. So a distance that is too long leaves the last good chamfer on screen.
  - The same seed and edges give the same ids [read], so a selection of new faces stays valid while dragging.
- **A tool must leave out `expectVersion`** in the first call, because an undo moves the version on [read]. The description says so.
- **Each step costs** an undo and a full chamfer: 1.3 ms for one edge of a box, and 93 ms for 225 edges [run, in stage 2]. So a few dozen edges can be dragged smoothly,
  and hundreds can't.
- **What other commands do:** `ComplexDrag` moves objects in a collection and never changes topology. `EditCommand` has an interactive
  mode, but it validates differently during a drag, and it can't rebuild regions after the commit [read]. Chamfers would need changes to `edit_command.h`, which has 36.2 KB of its 40 KB.
- **Recommendation:** stage 4 has no interactive command. It has a test that `rerunHead()` works with a changed distance, a refused one, and a changed style.
- **Changing a chamfer that isn't the last command** needs the records of stage 5.

## Steps

Each step is one agent's work and ends with a commit, tests, and an entry in `stage-4-as-built.md`.
Steps 1 and 4a don't need coredcc.

| Step | Files | Size |
|---|---|---|
| 1. Plan without editing | New `ops/chamfer/chamfer_solve.cc` (moved code), `chamfer_corners.{h,cc}`. Changed `chamfer_plan.{h,cc}`, `chamfer_planner.h` | 10 KB moved, 12 KB new |
| 2. The command | New `dcc/chamfer_inputs.h` (inputs, ways, refusals) and `dcc/complex_chamfer.h`. Changed `complex_api.h` | 18 KB and 14 KB |
| 3. The query | New `dcc/complex_chamfer_corners.h`. Changed `complex_api.h` | 10 KB |
| 4. Seams: (a) the function, (b) its use in the command | New `uv/keep_islands.{h,cc}`. Changed `complex_chamfer.h` | 8 KB |
| 5. Documents | See below | |

- **Order:** 1 and 2 can be built at the same time by two agents. 3 needs both. 4 needs 2 and the owner's answer to question 1.
- **If the owner picks A,** step 4 is dropped, and with it the output `seams`. If B, the function compares UVs on both sides of each edge instead, and needs no numbers from before the edit.
- **`complex_api.h`** has 19.9 KB. Its file comment lists all commands and gets the two new ones [read].
- **Registration:** `register_complex_chamfer(rt)` and `register_complex_chamfer_corners(rt)` are called by `register_complex()`. Nothing else has to be registered.
- **TypeScript:** UberTopo has no list of commands for it. coredcc runs any registered command by its name [read]. forgedcc has hand-written helpers for
  scripts (`ts/geometry.ts`) [read]. A helper `chamfer()` there is a change in forgedcc, after its UberTopo pointer moves, and isn't part of this stage.

Step 5 updates these:

- `docs/design/core-data-model/07-topology-api.md`, where commands are described
- `docs/design/uv.md`, for the islands
- `docs/building.md`, the table of areas and tests: `ops/chamfer/` also needs the dcc test
- the main plan's status, and `docs/index.md`

## Tests

| Test | What it checks | Time |
|---|---|---|
| `test_ops_chamfer_options.cc` (new, step 1) | For the bodies of `chamfer_bodies.h`: `chosen` is what `ops::chamfer()` then makes, in all styles and types. Each option that fits can be made by choosing it, and has its segments as edges afterwards. The complex, its version and its history stay as they were. The scale: times 0.999 fits, times 1.01 doesn't. Too long isn't a refusal. Styles that are only tried aren't logged | under 10 s |
| Existing chamfer tests (step 1) | The moved code gives the same results. The long sweep runs once in full (`-DUT_WHOLE_SWEEPS=ON`, about 20 minutes in Release [read]) | |
| `test_dcc_chamfer.cc` (new, step 2) | See below | under 5 s |
| `test_dcc_chamfer_refuse.cc` (new, step 2) | Status, text and named element of each refusal that can be reached by a command. After each: the same hash and undo history. The version stays too if planning refused, but not if the commit did | under 5 s |
| `test_dcc_chamfer_corners.cc` (new, step 3) | The query's options given back to the command unchanged, for all options of a mixed corner, a corner with several ways, a rim and two fans. Nothing changes, and no undo step is made. Scale and limiting edge | under 5 s |
| `test_uv_keep_islands.cc` (new, step 4) | The islands of the table above, and random bodies with random seams: an unwrap by seams finds as many islands as before. No layout, no seam column, two layouts, edges with three faces | under 10 s |

`test_dcc_chamfer.cc` covers:

- the area and volume of a box with one edge, all edges, two distances with sides swapped, and a distance for each edge
- each style, a material from each side and a custom one, overrides for edges and corners
- ways: writing and reading, the empty name, wrong sizes, formats and kinds, pairs in another order
- outputs against the mesh: each face exists, follows an old face, and replaces its edge
- one undo step, and the same hash after undo and redo, also with seams marked
- `rerunHead()` with another distance, with one that is refused, and with another style
- occupancy of a solid with an inner void, before and after, without a rebuild of the regions
- a transaction that fails after the chamfer: the mesh is as before. This needs a seam column that can't be written; if none can be made, step 4 says so
- descriptions of all inputs, outputs and fields (`described()` in `command_checks.h`)
- saving and loading, and a body far from the origin

The times are guesses based on the size of similar tests [assumed]. The budget of 4 minutes for a push job decides what becomes `long`.

### Where the dcc tests run

- **Locally, on this machine, it works.** Configuring with `-DUBERTOPO_COREDCC=ON` in the preset `clang-cl-rel` took 11 s, and building
  `ut_tests_dcc` from nothing took 3 min 48 s with 12 jobs, without errors [run]. The tests in it weren't run.

  ```sh
  node source/litestl/configureEnv.mjs cmake --preset clang-cl-rel -B <folder> -DUBERTOPO_COREDCC=ON
  node source/litestl/configureEnv.mjs cmake --build <folder> --target ut_tests_dcc -j 12
  ```

- **coredcc is cloned from GitHub** at the commit that UberTopo pins, so the first configuration needs the network. The checkout next to UberTopo can't stand in
  for it: cloning that failed, because it can't supply the pinned commit [run].
- **On GitHub** `gcc-dcc` runs these tests for each push, and `gcc-dcc-full` in the full tier [read].
- **New tests** are registered with `ut_test(dcc/<name>.cc dcc ubertopo_dcc)` in `tests/CMakeLists.txt`. The label `dcc` is added by itself [read].

## Risks

- **`chosen` and the command could disagree,** if the query plans differently from the operator. That is why both use one `Planner`, and why the test compares them.
- **The operator called without `s.txn()`.** `unwrap` is the only other command that adopts transactions [read]. If the operator ever commits more than one transaction, adopting only
  `top_id()` would lose the others, and undo would be wrong. The command should assert that the history grew by exactly one.
- **The second attempts on the lattice** aren't reachable by the command, but `flat_for_rounding` is. Its first attempt is
  rolled back at the commit. After such a rollback `top_id()` is the same as before [run, with crossing faces], so the command should see only the second attempt's transaction.
- **The rule for islands** was tried on four small bodies with all edges chamfered. Partly chamfered bodies, bodies with end faces from
  two islands, and layouts on meshes with edges of three faces weren't tried.
- **A new face that follows a face in another island than its neighbours do** could, with C, become an island of its own. Then there are more islands than
  before. The random test of step 4 looks for this.
- **Ways stored in scripts** stay valid only as long as the ids in them do. That was decided in the main plan: the corner falls back and is reported.

## Questions for the owner

1. **Should a chamfer mark seams in UV layouts?** Chamfers are placed next to one of their two faces in the layout and cut from the other.
   - **Recommended: only where needed to keep islands apart** (C). After a chamfer, unwrapping again by seams gives the same islands as before. Inside an island the
     chamfer is then laid out between both faces, without a cut.
   - The other choices: mark nothing (A), and some islands grow together at corners where four or more edges meet. Or mark every cut (B), and each
     chamfered edge inside an island splits it: a box with 2 islands then has 6.
   - What users see: in all three the texture looks the same right after the chamfer. The difference comes with the next unwrap.
2. **Is it enough for now that tools drag a distance by running the command again?**
   - **Recommended: yes.** With up to a few dozen edges it follows the mouse. With 225 edges it takes about a tenth of a second for each step. A distance that is too long
     leaves the last good chamfer in place.
   - The other choice is a command that stays open during the drag. It needs changes to the code that all edit commands share, and it isn't
     faster by itself, since each step would still compute the whole chamfer.
   - Either way, only the chamfer that was made last can be changed. Changing older ones comes with stage 5.
