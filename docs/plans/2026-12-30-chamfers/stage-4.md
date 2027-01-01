# Chamfers, stage 4: the command and the query

Status: **draft 2, reviewed (2026-12-31).** [Step 1 is built](stage-4-as-built.md). The findings are under [Review](#review), the numbers in
[the evidence file](stage-4-evidence.md).

Stage 4 of [the chamfer plan](../2026-12-30-chamfers.md). The operator `ops::chamfer` is finished
([stage 2](stage-2.md), [corner styles](corner-styles-as-built.md), [remaining corners](remaining-corners-as-built.md)).
This stage makes it usable from coredcc and scripts.

Statements about existing code are marked **[run]** (tried with a program or a build), **[read]** (read in the code or a document) or
**[assumed]** (neither). Statements without a mark are decisions of this plan.

## In short

- **The command** `ubertopo.complex.chamfer` reads its inputs, calls `ops::chamfer`, and reports what was made.
- **The query** `ubertopo.complex.chamferCorners` lists the shapes that each corner can have. It changes nothing.
- **The operator gets one addition,** a function that plans without editing, for the query, and two small corrections to what a refusal says.
- **UV seams:** the command keeps the islands of each UV layout as they were. This is for the owner to decide
  ([question 1](#questions-for-the-owner)).
- **Dragging a distance** works by running the last command again, which coredcc can already do. It is smooth up to a few dozen edges and about
  20,000 faces. The command isn't interactive ([question 2](#questions-for-the-owner)).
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
  outside [read]. A user can't easily guess it, so a tool that offers two distances should always give the sides. The
  description says so.
- **Edges in one straight line share side A.** The operator takes it from the chamfered edge with the smallest id that names one [read].
- **Structs are used for exceptions only.** Whole lists of edges stay in the parallel form of the other commands, because that is
  shorter in scripts and faster with many edges.
  - This is the first command here with a list of structs as input. coredcc's TypeScript side turns a plain object into a struct [read].
  - A prototype command took such a list with optional fields [run]. A field that is left out arrives as not given. Unknown fields, unknown enum
    names and a missing `key` are refused by coredcc before the command runs, and the message names the place (`corners[0].stlye`).

### Units

- **Distances are in the units of the mesh's own vertex positions.** `cutBands`, `extrude` and `setPositions` do the same [read].
  An object's matrix isn't applied, so on an object scaled by 2 a distance of 1 looks like 2.
- **On the lattice** the operator counts in lattice steps, and with `float` in the units of the coordinates [read]. No command reaches
  those types, so the command converts nothing.
- **A distance is measured on the face, from the edge to the contact line.** It isn't the width of the chamfer. On a square edge
  with two distances of 1 the chamfer is 1.41 wide. The description says so.

### How a way travels

A way is named by pairs of planes that meet in a new edge. Each plane is an id and a kind (`CornerPlanePair`) [read].

- **The value is bytes:** one byte for the format (1), then 34 bytes for each pair.
  - A pair is its two planes, each 16 bytes of id, in the byte order of `ids`, and one byte for the kind.
  - The kinds are 0 face, 1 chamfer, 2 end face like a face, 3 end face against a face, 4 end face along an edge, 5 end face against an
    edge, 7 rim. The numbers are fixed by a table in the command's code, not by the C++ enum, as scripts may store them.
  - 6 is a patch. It never occurs in a name, so it is refused.
- **The first byte is needed** because a name can be empty: then all planes meet in one point [read]. An empty name is the one byte 1. Empty
  bytes are refused.
- **A tool hands the bytes back unchanged.** The reader checks size, format and kinds, and sorts the pairs, so a name that a script puts together
  itself also works.

### What the command does

1. `canRun` checks the inputs that don't need planning: the block, a frozen complex, the version, the edges, faces and vertices, sizes, numbers, enums and ways.
2. `exec` notes the islands of each UV layout ([below](#uv-seams)).
3. It calls `ops::chamfer(s.editor(), input, result)` and takes the transaction over with `s.adopt(id)`, as `unwrap` does [read]. The id is
   `Editor::top_id()` after the call. In a prototype the history grew by exactly one each time [run].
4. It calls `s.rebuild_regions()` if `regions_dirty`, which is **always** the case after a chamfer [run].
5. It marks the seams that are needed, in one more transaction through `s.txn()`.
6. It sets the outputs.

- **`s.txn()` must not be used around the operator,** though `extrude` and the others do that.
  - The operator validates at its own commit. Inside an open transaction that moves to the outer commit.
  - Then `chamfer()` says Ok, and the outer commit refuses without naming a face [run]. The second attempts of the operator (flat corners, if rounding
    bends a face) never happen [read].
- **If a later step fails,** `EditCommand` undoes the adopted transactions. The mesh is then as before, but what could be redone is lost. A refusal by the
  operator keeps it [run].
- **One undo step** covers all of it. Undo and redo need no code here [run].
- **Regions and occupancy:** every chamfer leaves the regions dirty, and until the rebuild no region counts as solid. After the rebuild the
  occupancy is as before, because the operator hands the old regions over with `set_side_regions` [run].
  - The rebuild takes longer than the chamfer on large meshes: 13 ms with 20,000 faces, 86 ms with 101,000 [run].
  - **It can refuse** although the chamfer worked (`RegionsFailed`), if the body is very far from the origin: at a distance of 10^8 with a size of
    about 10 in a third of the cases, up to 10^7 never [run]. The command then uses the text of `cutBands`.
- **"Changed nothing" can't happen,** as no edges is a refusal and every chamfer changes the mesh.
- **Planning stays out of `canRun`.** A tool's button calls `canRun` often, and planning would run twice for each chamfer. So
  `exec` refuses a corner that can't be chamfered, before anything is edited [run].

### Outputs

| Name | Type | Meaning |
|---|---|---|
| `faceIds` | bytes | The chamfers, in the order of the edges |
| `sourceIds` | bytes | The edge that each came from. These edges are gone |
| `followIds` | bytes | The old face that each follows in material and UVs |
| `closingIds` | bytes | All end faces and patches, corner by corner |
| `corners` | list of struct | See below |
| `fellBack` | int | How many corners didn't get what was asked for |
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

- **`flat_for_rounding`.** With `double`, faces have a tolerance, and it never happened in 8,000 chamfers, also far from the origin [run].
  If it does, the corners say `FLAT`.
- **The other ways of a corner, and the new edges.** The query lists the first. The second can be read from the new faces.
- **The largest distance that fits.** A refused command has no outputs. The message has the scale as text, the query as a number.

### Refusals

- **Form:** `ubertopo.complex.chamfer: <name> at <edge|face|vertex> <key>: <the operator's sentence>`, with the name from
  `chamfer_refusal_name()`. Without an element, ` at …` is left out. The operator's sentences contain no keys [read].
- **The second element** (`ChamferResult::other`) follows as `, with face <key>`.
- **`TooLong`** ends with "The edges are long enough for at most 0.42 times these distances." The factor is rounded down to 3 significant digits.
  - It doesn't promise success: faces can still cross or a face can become impossible. That happened in 2.4% of 11,663 cases, mostly on
    bodies with concave edges, and on one of them in 16% [run].
- **The element that a refusal names must be one that the caller knows.** Today that isn't so: if the commit refuses, `name_report()` can name a new chamfer or end
  face, which is gone after the rollback. That happened in 32 of 310 such refusals, and 16 times for the second face [run]. Step 1 corrects it: a
  chamfer is named by its edge, an end face or patch by its vertex, and a new vertex by the old one. For the second face, `other` gets a kind too.
- **Some sentences are only code names,** such as "LoopIntersection" [run]. Step 1 gives these the sentence "a chamfer doesn't fit on this face".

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
| `Edit` | FailedPrecondition | what the editor refused, and the second element if two faces cross. Nothing if a column's rule failed or the edit couldn't begin |
| The rebuild of the regions | FailedPrecondition | nothing; "move its vertices closer to the origin first" |

- **The shared readers refuse first** in some cases: an unknown key is NotFound, a malformed one or one given twice is InvalidArgument, an
  old version is FailedPrecondition [read]. So `DeadEdge` and `EdgeTwice` from the operator can't be reached by the command.
- **Crossing faces:** `crossing_text.h` advises to allow crossing for sheets, which is wrong here. So the command uses the operator's own sentence, "a chamfer would make
  two faces cross or touch" [run], and adds "Use a smaller distance."

## The query

`ubertopo.complex.chamferCorners`, in `dcc/complex_chamfer_corners.h`. It is a plain struct with `CommandFlags::NoUndo`, like `thickness`
and `overlaps` [read].

### What it takes and gives

- **It takes the same inputs as the command,** by the same function `add_chamfer_inputs()`. What fits at a corner depends on all
  edges that are selected there and on their distances. So a tool sends the query what it would send the command.
- **One more input,** `vertexKeys` (optional): return only these corners. All corners are still solved.
- **Outputs:** `corners`, `scale`, `tooLongKey`, `version`.
  - `scale`: the edges are long enough for the distances times this, and not for more. That was exact in all 11,663 tries [run]. 1 or more means that they are long enough now. Other reasons
    can still refuse the chamfer, see below. Left out if no edge gets shorter.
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
- **Order:** the ways of `POINT`, best first, then `FLAT`, then `SQUARE`.
- **Only `POINT` is listed** where nothing else is possible: with one selected edge at the corner, and **in the middle of a straight edge,** also if both of its
  parts are selected. There the operator ignores the style [read].
- **Two fans at one vertex** share one entry in the command's `corners`, since the operator takes one choice for each vertex. This stage keeps that limit:
  - A style counts for all fans at the vertex.
  - A way goes to the fan that has its faces. All others then get `POINT` and their best way, also if they were `FLAT` before [read]. The
    description says so, and `faceKeys` lets a tool warn the user.

### What it can't tell

The query plans, but doesn't edit. So these are only found by the command, and the description says so:

- faces that cross somewhere away from the corner, or a face that becomes impossible. Of 7,117 chamfers that could be planned, 27 were refused by the edit [run]
- a rebuild of the regions that fails far from the origin
- ids that are taken already, as the query leaves that check out

### If planning is refused

- **A refusal of the inputs, a face or a corner** makes the query fail, with the command's status and text under the query's name.
- **Distances that are too long don't make it fail,** since a tool wants the scale then. This is also the way to find the largest distance for a
  slider.
- **If the distances are too long,** `choice` and `fellBack` describe corners that can't be made. A tool should ask again with the scaled distances.

### The addition to the operator

`make_plan()` plans without editing [read], and it leaves the version alone [run]. It can't serve the query as it is:

- It is internal (`chamfer_detail`), takes an `Editor<C> &` that isn't const, and stops at the first refusal.
- At a corner with a patch it doesn't look for the ways of `POINT`, and it never tries the other styles [read].
- A style that doesn't fit is logged. A query that tries all styles would fill the log.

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

- **It uses the same `Planner`.** All its steps before the ids run as for a chamfer, so `chosen` is what the command would make. They were the same in all 7,090 chamfers that worked [run]. Then it asks
  `solve_corner()` and `solve_corner_style()` for what is missing at each corner.
- **`check_lengths()` has to run too,** as it can solve corners in a straight edge again in another way. It sets the scale only if it refuses with `TooLong`, which isn't
  passed on. Otherwise the scale comes from `shortest()` [read].
- **`make_plan()` and `Planner` take a `const Editor<C> &`.** They only use `complex()` and `find_id()`. `complex()` isn't const, so `Editor` gets a const
  overload of it. With that the code compiles [run].
- **The log** isn't written for styles that only the query tries. If `solve_corner()` finds no way for `POINT`, it still logs that, because we want to know about those corners.
- **If `POINT` has no way** at a corner with a patch, its options are only `FLAT` and `SQUARE`. That isn't a refusal.
- **`chamfer_plan.cc` has 35.9 KB** of the 40 KB allowed. `solve()` and what belongs to it move to a new `chamfer_solve.cc` first, as a commit without
  other changes.
- **Times:** planning took 0.3 to 0.8 ms on bodies with 1 to 21 chamfers [run]. Solving all styles may take about three times as long [assumed].

## UV seams

### What happens today [run]

- **A chamfer's UVs continue those of the face it follows.** Towards the other face the layout is cut, and the edge isn't
  marked as a seam unless the old edge was one. Edges between two chamfers are always cut.
- **The next unwrap by seams joins what no seam divides.** Usually that is good: the chamfer is then laid out between its two faces without a cut.
- **But seams can get gaps.** Where four or more edges meet, a new edge between two islands can be left unmarked. This is the limit that
  [the corner styles](corner-styles-as-built.md) describe.

### Options

Numbers of islands for four bodies are in [the evidence file](stage-4-evidence.md#islands-on-four-bodies).

- **A: mark nothing.** No work. Islands can run together at some corners.
- **B: mark every new edge where the UVs are cut.** Seams then describe the layout exactly as it is now. Each chamfer splits an
  island, and the user has to remove those seams by hand.
- **C: mark only what keeps the islands apart (recommended).** A new edge becomes a seam if its two faces belong to different islands, where a new face
  belongs to the island of the face it follows. The pyramid needs 2 marks, the other bodies none.
  - **One exception:** an end face or a patch can follow a face that it doesn't touch, if the user sets the corner's material to `SIDE_A` or `SIDE_B`. It would
    then become an island of its own, as happened in 6% of the layouts with such settings [run]. It joins the island across its longest edge instead.
  - With that, the islands stayed the same in all 75,000 random layouts [run]. They included open sheets, touching groups of faces, divided faces, and edges with three faces.
    With A and no corner materials, islands ran together in 11%, only on bodies where four or more edges meet.

### How C is built

- **By the command, not by the operator.** `ubertopo_ops` doesn't link `ubertopo_uv`, and it shouldn't know about layouts.
- **The work is a function in the run part,** `uv/keep_islands.h` and `.cc`, so that generators can use it too:
  - `uv::Islands islands_of(const Complex &, layout, faces)`, before the edit: an island number for each of these faces, by id. The command passes the faces around the
    ends of the edges.
  - It joins faces with a plain union-find over all edges, by row, which is ten times as fast as `ChartSet`. The rule for which faces and edges count is the same, and a
    test compares the two.
  - `uv::keep_islands(Editor &, const Islands &, faces, verts, &marked)`, after the edit, called inside `s.txn()`. `faces` are pairs of a new face and the face it follows, with
    the end faces and patches marked. `verts` are the vertices whose edges are looked at. The command passes `corners[].verts`. No new edge was missed that way on 37,600 bodies [run].
  - A group of end faces or patches that no unmarked edge joins to a chamfer or an old face is the exception above. The edge that joins it loses its mark.
- **For which layouts:** each one on the complex (`uv::layouts()`), not only the active one.
- **In which column:** `uv.<name>.seam`, one bool for each edge [read].
- **A missing seam column** reads as "no seams" [read]. Then no edge has to be marked, so the command never adds a column, and there is no barrier. Layouts made by
  `unwrap` always have the column [read].
- **If the old edge was a seam already,** the operator copies the mark to the contact line on the side that isn't followed [read]. So the chamfer goes on belonging to its
  face. C clears a mark only for the exception above, and only on a new edge.
- **Edges with more than two faces** always divide islands in an unwrap [read]. They are skipped. So are faces that an unwrap leaves out, such as apertures: they have no island.
- **An unwrap can still make more islands than before:** it cuts those that can't be laid flat. That was so in 47 of 383 unwraps, and never
  fewer [run]. So tests compare the islands that the seams give, not the result of an unwrap.
- **A seam that ends inside an island** (a dart) can still get a gap at a corner. Then the next unwrap may be a little more distorted there.
- **Cost:** with 101,000 faces 5 to 10 ms for each layout, and nothing without layouts [run].

## Dragging a distance

- **coredcc can already do it.** `CommandExecutor::rerunHead()`, in TypeScript `rerunLast(ctx, {distance})`, undoes the last command and runs it again with the
  changed inputs [read].
  - Inputs that aren't given keep their last values. The step stays one step in the history.
  - If the new run is refused, the old result is put back and stays, and the next try works. This holds for a refusal by planning and one at the commit [run]. So a
    distance that is too long leaves the last good chamfer on screen.
  - The keys of edges that the first run removed work, because the undo comes first [run].
  - The same seed and edges give the same ids [read], so a selection of new faces stays valid while dragging.
- **A tool must leave out `expectVersion`** in the first call, because an undo moves the version on. With it, every further run is refused [run]. The description says so.
- **When it isn't possible:** inside a group, after a group of several commands, after an undo and redo [run], or once another command has made an undo step [read].
- **`rerunLast` returns no outputs** [read]. The ids stay the same, so a tool can go on using those of the first run. For `fellBack` and the corners it asks the query.
- **Each step costs** an undo, a full chamfer, the rebuild of the regions, and the islands. Most of it grows with the whole mesh:
  - With 20,000 faces a step for one edge takes about 30 ms, with 101,000 about 140 ms, and 5 to 10 ms more for each UV layout [run].
  - 225 edges take 93 ms for the chamfer alone [run, in stage 2].
  - So a few dozen edges on a mesh of up to about 20,000 faces can be dragged smoothly. Beyond that the chamfer follows with a delay.
- **An interactive command** would need changes to `edit_command.h`, which has 36.2 KB of its 40 KB. Its interactive mode can't rebuild regions after the commit [read].
- **Recommendation:** no interactive command in stage 4, but a test that `rerunHead()` works.

## Steps

Each step is one agent's work and ends with a commit, tests, and an entry in `stage-4-as-built.md`.
Steps 1 and 4a don't need coredcc.

| Step | Files | Size |
|---|---|---|
| 1. Plan without editing | New `ops/chamfer/chamfer_solve.cc` (moved code), `chamfer_corners.{h,cc}`. Changed `chamfer_plan.{h,cc}`, `chamfer_planner.h`, `chamfer.cc` (what refusals name and say), `editor.h` (`complex()` const) | 10 KB moved, 13 KB new |
| 2. The command | New `dcc/chamfer_inputs.h` (inputs, ways, refusals) and `dcc/complex_chamfer.h`. Changed `complex_api.h` | 18 KB and 14 KB |
| 3. The query | New `dcc/complex_chamfer_corners.h`. Changed `complex_api.h` | 10 KB |
| 4. Seams: (a) the function, (b) its use in the command | New `uv/keep_islands.{h,cc}`. Changed `complex_chamfer.h` | 8 KB |
| 5. Documents | See below | |

- **Order:** 1 and 2 can be built at the same time by two agents, but the refusal tests of 2 need the corrected names from 1. 3 needs both. 4 needs 2 and the owner's answer to question 1.
- **If the owner picks A,** step 4 is dropped, and with it the output `seams`. If B, the function compares UVs on both sides of each edge instead, and needs no numbers from before the edit.
- **`complex_api.h`** has 19.9 KB. Its file comment lists all commands and gets the two new ones.
- **TypeScript:** coredcc runs any registered command by its name [read]. A helper `chamfer()` for forgedcc's scripts (`ts/geometry.ts`) isn't part of this stage.

Step 5 updates these:

- `docs/design/core-data-model/07-topology-api.md`, where commands are described
- `docs/design/uv.md`, for the islands
- `docs/building.md`, the table of areas and tests: `ops/chamfer/` also needs the dcc test
- the main plan's status, and `docs/index.md`

## Tests

| Test | What it checks | Time |
|---|---|---|
| `test_ops_chamfer_options.cc` (new, step 1) | For the bodies of `chamfer_bodies.h`: `chosen` is what `ops::chamfer()` then makes, in all styles and types. Each option that fits can be made by choosing it, and has its segments as edges afterwards. The complex, its version and its history stay as they were. The scale: times 0.999 can be planned, times 1.01 can't. Too long isn't a refusal. A refusal names only elements that exist. Styles that are only tried aren't logged | under 10 s |
| Existing chamfer tests (step 1) | The moved code gives the same results. The long sweep runs once in full (`-DUT_WHOLE_SWEEPS=ON`), because CI never does that [read]. One after the other that is about 20 minutes, over the local limit of 10, but its 16 parts can run at the same time | |
| `test_dcc_chamfer.cc` (new, step 2) | See below | under 5 s |
| `test_dcc_chamfer_refuse.cc` (new, step 2) | Status, text and named element of each refusal that can be reached by a command. After each: the same hash and undo history. The version stays too if planning refused, but not if the commit did | under 5 s |
| `test_dcc_chamfer_corners.cc` (new, step 3) | The query's options given back to the command unchanged, for all options of a mixed corner, a corner with several ways, a rim and two fans. Nothing changes, and no undo step is made. Scale and limiting edge | under 5 s |
| `test_uv_keep_islands.cc` (new, step 4) | The islands of the table above, and random bodies with random seams and corner materials: the seams give the same islands as before, compared by their old faces. The same islands as `ChartSet`, also with apertures. No layout, no seam column, two layouts, edges with three faces. One unwrap without packing, as packing takes seconds for each small body [run] | under 10 s |

`test_dcc_chamfer.cc` covers:

- the area and volume of a box with one edge, all edges, two distances with sides swapped, and a distance for each edge
- each style, a material from each side and a custom one, overrides for edges and corners
- ways: writing and reading, the empty name, wrong sizes, formats and kinds, pairs in another order
- outputs against the mesh: each face exists, follows an old face, and replaces its edge
- one undo step, and the same hash after undo and redo, also with seams marked
- `rerunHead()` with another distance, with one that planning refuses, one that the commit refuses, and with another style
- occupancy of a solid with an inner void, before and after
- what could be redone still can be after a refused chamfer
- a transaction that fails after the chamfer: the mesh is as before. This needs a seam column that can't be written; if none can be made, step 4 says so
- descriptions of all inputs, outputs and fields (`described()` in `command_checks.h`)
- saving and loading, and a body far from the origin, also so far that the regions can't be rebuilt

The times are guesses [assumed]. The budget of a push job decides what becomes `long`.
How to build the dcc tests on this machine is in [the evidence file](stage-4-evidence.md#building-the-dcc-tests).

## Risks

- **The operator called without `s.txn()`.** If it ever commits more than one transaction, adopting only `top_id()` would lose the others, and undo would be wrong. The
  command asserts that the history grew by exactly one.
- **The second attempt of the operator** (`flat_for_rounding`) should also leave one transaction [read]. It never happened with `double`, so no test covers it.
- **Apertures and virtual faces** weren't in the random tests of the rule for islands.
- **Ways stored in scripts** are valid only as long as their ids. Otherwise the corner falls back and is reported, as decided in the main plan.

## Questions for the owner

1. **Should a chamfer mark seams in UV layouts?** A seam is an edge where the next unwrap by seams cuts the layout. Right after a chamfer the texture looks
   the same with every choice. The difference comes with the next unwrap.
   - **Recommended: mark only what keeps islands apart** (C). Parts of the layout that were separate stay separate, and no new ones appear. Inside an island the chamfer
     is laid out between its two faces, without a cut. Most bodies need no marks at all.
   - Mark nothing (A): less work for us, but sometimes two islands grow together. That happened in about one of nine random tests, only on bodies with corners where four or more edges
     meet, such as the tip of a pyramid. The user then has to find the gap in the seam and close it.
   - Mark every place where the texture is cut now (B): the next unwrap keeps the chamfers as they are. But each chamfered edge inside an island splits it: a box with 2 islands then
     has 6, and the user has to remove the extra seams by hand.
2. **Is it enough for now that tools drag a distance by running the command again?**
   - **Recommended: yes.** With up to a few dozen edges on a mesh of up to about 20,000 faces it follows the mouse. With 225 edges, or with 100,000 faces, each step
     takes 0.1 to 0.2 seconds, so the chamfer follows with a visible delay. A distance that is too long leaves the last good chamfer in place.
   - The other choice is a command that stays open during the drag. It needs changes to the code that all edit commands share. It could save the time for the
     regions, more than half on large meshes, but each step would still compute the whole chamfer.
   - Either way, only the chamfer that was made last can be changed, and not after an undo and redo. Changing older ones comes with stage 5.

## Review

Done on 2026-12-31 by an agent that hadn't seen the discussion behind the plan.

**Wrong in draft 1:**

| Claimed | Found | Changed |
|---|---|---|
| A rebuild of the regions is rare | Every chamfer needs one, it costs more than the chamfer on large meshes, and it can refuse [run] | The command's steps, refusals, question 2 |
| C keeps the islands | True in 45,160 layouts without corner materials. With `SIDE_A` or `SIDE_B` at corners, 6% of 30,078 got extra islands [run] | An exception to the rule. With it none failed |
| A key in a refusal always exists | 32 of 310 refused commits named a face that is gone [run] | Step 1 corrects the operator |
| "All distances times 0.42 fit" | The scale is exact for edge lengths, but 2.4% were refused for other reasons [run] | The sentence, and what `scale` means |
| `Editor::complex()` is const | It isn't, and the code didn't compile [run] | A const overload in step 1 |
| An unwrap finds as many islands as before | 12% of unwraps found more, for reasons of their own [run] | The test compares the islands of the seams |
| Dragging depends on the number of edges | Also on the size of the mesh [run] | The costs of a step, question 2 |

**Missing in draft 1:** in the middle of a straight edge only `POINT` is possible [read]; a way for one fan changes the style of the others [read]; `rerunLast` has no outputs
[read] and isn't possible after an undo and redo or in a group [run]; `ChartSet` is ten times slower than needed [run]; a failure after the chamfer loses what could be redone
[run]; some messages are code names [run]. All were added.

**Confirmed by running:** adopting one transaction by `top_id()`; one undo step, undo and redo; running again after both kinds of refusal; `chosen` is what the command makes; lists of
structs as inputs in C++; every new edge ends at a vertex in `corners[].verts`.

**Confirmed by reading:** structs from TypeScript; the encoding of ways has all kinds of planes, so it covers rims and several fans; the steps fit one agent each and stay under 40 KB.

**Removed:** the output `flatForRounding`, as it never happened with `double` [run].

**Not checked:** the command from TypeScript, the query's extra solving and its time, layouts with apertures, and the time of the whole sweep with 12 jobs.
