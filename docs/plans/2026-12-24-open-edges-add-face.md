# Open edges, and a face to close them

Status: **built (2026-12-24)**, from draft 2 with changes to the walk and the refusals (see "Pressure test", "What the tests
changed" and "Review").

- **Asked for by** forgedcc (its `docs/plans/2026-12-24-mcp-server.md`, "For the UberTopo session"). The owner asked for both on
  2026-12-24.
- **Why:** in two trials, language models repaired meshes with a missing face.
  - `ubertopo.complex.validate` calls an open mesh valid, and says nothing about its open edges. `ubertopo.complex.overlaps` can't compare
    such an object at all.
  - No command adds a face. The models made the whole complex again, which loses its keys and columns.

## 1. `validate` reports open edges

An **open edge** has exactly one coedge: one face ends there. An open mesh stays valid, since sheets are allowed.

New outputs of `ubertopo.complex.validate`:

| Output | |
|---|---|
| `openEdgeCount` | How many edges are open. 0 for a closed solid |
| `openEdges` | The keys of the first 64 |
| `openLoopCount` | How many outlines the open edges form, with those that `openLoops` leaves out |
| `openLoops` | `vertKeys` for each: the keys of the corners in order, which `addFace` takes as `keys`. The shortest first, 400 corners in all |

- **The description says** that an open mesh is valid.
- **The code** is `topo/query/open_edges.h`, without coredcc.
- **Counting follows no links,** so it also works on a complex with broken links, which `validate` has to survive. For such a complex the count
  can be wrong.
- **Loops** follow links, so they are given only if `valid`.

### The walk

- It goes along open edges from vertex to vertex. Where the path meets itself, the loop is cut off and reported, and the walk goes on.
- **At a vertex with several open edges** it takes, in this order:
  1. one that faces at the vertex don't join to the edge it came by. So it goes round the hole and not round the faces, where holes touch in a
     corner;
  2. one that closes a loop at once;
  3. one that its face runs the same way as the last edge's (only for edges of rule 1, and only if every edge with two coedges is run once each
     way: else the faces' directions say nothing);
  4. one that turns the way the path last turned;
  5. the one with the smallest angle to the edge it came by.
- **It starts** at the ends of open paths, if there are any.
- **A path that doesn't close:** an edge shared with a partition has two faces when the hole's face is missing, so it isn't open.
  - A flat piece of a path is cut off by an edge between its ends, the shortest piece first, unless a face already lies on that side of the edge. The
    same is done to a loop, also a flat one: two holes side by side.
  - Then, if an edge joins the path's two ends, the two make a loop: the front of an end room.
  - If two edges join it to another path, or it meets that path at its end, the two paths make a loop: the front of a room between two others.
  - From each edge that is still left, the tightest turns in a plane lead round a hole. All of the hole's edges but one must be open, no face
    may lie inside, and other holes may have the same edges: the open edge between two missing fronts borders both.
  - Else it is in no loop.
- **The same loop** found twice is given once.
- **An outline of a face that exists** isn't a loop. The outline is the face's outer loop, which needn't be the first one stored. So a single sheet, and a box whose faces share no vertices, have open edges and no loops.
- **Direction:** most of a loop's open edges run against their face, so a face over it fits its neighbours.

What the outputs don't say, and the descriptions do:
- whether a loop is a hole or the outside of a sheet;
- whether it is flat;
- a missing face between edges that all have two faces or more leaves no open edge at all;
- a missing face with two such edges side by side can be missed too.
- The outside of a flat sheet of several faces is a loop too, and `addFace` refuses it (`RadialTie`).

## 2. `ubertopo.complex.addFace`

One face over vertices that exist.

| Inputs | |
|---|---|
| `block` | The complex |
| `keys` or `ids` | The corners in order round the face; for a face with holes, loop after loop |
| `loopSizes` | A list of numbers, the corners of each loop. Left out: one loop. A face's `vertKeys` and `loopSizes` have the same form |
| `seed` | What the new key derives from, with the corners |
| `expectVersion` | As for the other operators |

| Outputs | |
|---|---|
| `faceKey` | The key of the new face |
| `turned` | True if the face runs against the order given |
| `version` | |

- **Run part:** `ops/add_face.h`. The command only reads its inputs.
- **Edges:** each side uses the edge between its two corners, or makes it. So a hole that isn't flat can be closed with several triangles.
- **Winding:**
  - the outer loop becomes the first, and each hole is turned against it, if it isn't already;
  - then, for each side whose edge has exactly one coedge, that coedge should run the other way. If more run the same way than the other, all
    loops are reversed, and `turned` says so. A tie keeps the order given.
- **Key:** derived from `"ubertopo.complex.addFace"`, the seed and the sorted ids of the corners. The same corners give the same key, whatever the order.
- **One transaction,** validated at its commit, and then the regions are rebuilt, as for `extrude` and `cutHole` (`run_op`).
- **Refusals** change nothing and name an element that exists:

| Refused | Names |
|---|---|
| Corners not in one plane | The first corner off the plane that most of them are in, and says to use several faces |
| The corners of a loop on one line, a corner given twice | A corner of that loop |
| An outline that crosses itself, two corners in a row at one place, a loop outside the first | A corner, and says to give them in order |
| Loops that cross | What the validation names; a corner if only the new face is at fault. It says what the validation's code means |
| Its key is taken | The face that has it, and says to use another seed |
| A face lies there already | That face |
| A corner or edge embedded in a face or a region | It |
| Faces that cross | The other face: `edit_status_at` now names the second face of an issue when the first is gone |

- **Column values** are each column's default, as for the sides of `extrude`.
- **Occupancy:** a space that the face closes is unknown, also if it was stated before it was opened. The description says to state it with `setOccupancy`.

## 3. Comments for `ubertopo-dcc`

`DOMAIN_EDGE`, `DOMAIN_FACE`, and the classes `Topology`, `VertView`, `EdgeView`, `FaceView`, `LoopView` and `CoedgeView` get doc comments. forgedcc's tool
`script_api` shows them to models.

## Not in this plan
- New vertices for the face, several faces a call, filling a hole that isn't flat by itself.
- In forgedcc, after the merge: `forgedcc.addFace` for scripts, the guides, a test, and its test that compares all of `validate`'s outputs.

## Tests
- **`test_open_edges`:** each case with its vertices numbered in several orders, so the walk starts elsewhere.
  - A box without one face, two opposite ones, two that share an edge; a window without walls.
  - Holes that touch in a corner: a 5 × 5 sheet, an octahedron without every other face, also with faces turned round.
  - Rooms in a row, each front missing in turn, and all pairs.
  - Rooms in a row with all fronts missing (2, 3, 5 and 8 rooms).
  - An edge without faces between two missing ones.
  - Strips one cell wide, folded and wavy, and the time for 3000 cells of each.
  - No loops: a sheet of one face, a partition in a room, boxes whose faces share no vertices, a wire.
- **`test_ops_add_face`:**
  - each face of a box taken out and added again, in both directions, and from each corner: closed, wound as before, `turned` right;
  - the end of a pipe with two loops, in all four combinations of directions;
  - a hole that isn't flat, refused, and closed with two triangles;
  - a window in a wall and in a sheet, also with the window's loop given first;
  - each refusal of the table, with its element and its text, after which the content hash is as before;
  - **random:** boxes in a grid, with faces removed that share no edge and have at most one edge at another wall. All of `open_loops` is added; the
    result has no open edge, and its faces and regions are as many as before.
- **`test_dcc_ops`:** the command, undo, redo and a re-run with the same key, and `validate` → `openLoops` → `addFace` → closed.
- **`test_dcc_validate`:** the outputs and their limits, and every broken link: it ends, and names only what exists.

## Pressure test

A reviewer without this plan's background read the code and ran a prototype of draft 1 (2026-12-24).

- **Held:** the count, the vote for the winding, one transaction, refusals that change nothing, two triangles in a hole that isn't flat, the time of
  the walk (8.5 ms for 300 × 300 quads, where `validate` takes 12 s).
- **Broke, and what changed:**

| Draft 1 | Counterexample | Now |
|---|---|---|
| Any unused edge is the next one | An octahedron without every other face: three squares through its middle, and `addFace` accepted one | The order of choice above |
| Vertices with one open edge are in no loop | Two rooms that share a wall, one front missing: an open path of 3 edges | Paths are closed by edges that exist |
| Every loop can be given to `addFace` | A box of 6 unconnected faces gives 6 loops, all outlines of faces | Those are left out |
| Refusals name an element | `make_face` names none for four codes, and the text was dropped | `add_face` names it |
| The same corners twice give `DuplicateId` | `RadialTie` without a name, for a face that another command made | The face is named |
| Reversing all loops is enough | Both loops of a pipe's end wound the same way | Holes are turned first |
| `loopSizes` as bytes | JSON clients would have to write little-endian hex | A list of numbers |
| Up to 64 × 4096 corners | About 9 MB of text | 400 corners in all, and a count |
| Occupancy survives | The top of a stated solid removed and added: unknown | The text says so |
| The random test adds flat loops until nothing is open | Two neighbouring faces missing leave one loop that isn't flat | It removes only faces that share no edge |

## What the tests changed

| Found by | Before | Now |
|---|---|---|
| Two neighbouring fronts missing in a row of rooms | The walk could turn into the wrong front | Rule 4, and walks start at path ends |
| Half an octahedron with faces turned round | Rule 3 misled the walk | It holds only if the complex is wound alike |
| Rooms in a grid with several faces missing | Holes that meet at a corner of a partition gave one path and no loop, or one loop that isn't flat | Flat pieces are cut off |
| A folded strip | The flat half, where faces lie, was cut off as a hole | A piece that a face covers isn't |
| A wavy strip of 3000 cells | 5.6 s | 48 ms: corners are read from the closing edge inwards |

## Review

A second reviewer without this plan's background tested the finished code (2026-12-25).

- **Held:** 3130 random meshes with up to 12 `addFace` calls each: refusals changed nothing and named elements that exist, and the results were valid;
  odd `loopSizes`; 2000 triangles at one vertex; a flat strip of 20,000 cells in 0.13 s.
- **Not tested:** curved edges.
- **Broke, and what changed:**

| Found | Now |
|---|---|
| A crash at an edge without faces, as `kill_face` leaves between two missing faces | It may close a loop, and has no say in its direction |
| 70 s for a strip of 8000 cells, half flat and half sloping | A piece's area comes from sums along the outline, and the check for faces needs a few corners: 64 ms for 3000 cells |
| A window's loop was lost if the wall stored it first | The outer loop is looked up (`topo::outer_loop_index`), and `addFace` stores it first |
| Rooms in a row with every front missing lost loops in some orders (3 rooms: 7 of 200; 8 rooms: 27) | Flat loops are split too, paths that share an end are joined, and the last step of the walk. None in 200 orders |
| `DegenerateLoop` said "on one line" for corners in the wrong order | Two texts |
| `NonPlanarFace` named the wrong corner if one of the first three was off | The plane of most corners |
| In the command, some `Invalid` refusals named nothing | A corner, and what the code means. That text is new in the refusals of the other operators too |
| `report_element` could pair one issue's code with another's element | Only issues with the first one's code |
| Two texts and a description were wrong in some cases | Reworded |

- **Random rooms,** the same 900 meshes before and after: 1120 and 1356 faces added, 37 and 15 loops refused. The outlines of flat sheets are among what is
  refused.
