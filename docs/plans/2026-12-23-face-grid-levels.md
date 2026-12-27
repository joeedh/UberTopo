# FaceGrid with levels: memory that doesn't depend on the size of a face

Status: **built (2026-12-23), after its pressure test and the owner's approval of draft 2.** See "As built".

- **Asked for by:** forge-planner, from the finding in
  [2026-12-23-complex-feedback-commands.md](2026-12-23-complex-feedback-commands.md) ("The editor's grid still has the
  problem").
- **Read at:** UberTopo master `9c8af43`.

## The problem

- `FaceGrid` has one cell size, the median face's. A face over 64 cells is entered by its triangles' boxes, in every cell
  of each box.
- The box of a sloped triangle is a volume, so its cells grow with the cube of its size. A flat one's grow with the square.
- **Time has the same fault.** `validate_global_grid` queries the box of each triangle of an edited face, so an edit of the
  large face visits as many cells.

Measured with `bench_face_grid` (new, not in ctest): two large faces among 6,000 of side 0.1, cell 0.125, clang-cl
Release. "Peak" is the process's, of which the model is 12 MB, read after the grid's build. "Edit" is `split_face` with Local
validation, the median. The machine was in use by other sessions.

| Large faces | Peak | Grid build | Edit of a small face | Edit of a large face |
|---|---|---|---|---|
| none (side 0.1) | 19 MB | 10 ms | 0.19 ms | 0.21 ms |
| 5 m, sloped 1:10 | 23 MB | 27 ms | 0.20 ms | 6 ms |
| 10 m, sloped | 54 MB | 96 ms | 0.19 ms | 43 ms |
| 20 m, sloped | 348 MB | 628 ms | 0.18 ms | 391 ms |
| 20 m, flat | 54 MB | 74 ms | 0.19 ms | 37 ms |
| 50 m, flat | 182 MB | 390 ms | 0.18 ms | 256 ms |

## The ways out

| Way | Memory of a large face | Edit of the large face | Change |
|---|---|---|---|
| Only the cells that a triangle's plane passes through | still quadratic: about 10⁶ cells for 100 m over 0.1 m | not fixed by itself | small |
| A list of large faces, tested against every query | constant | fixed | every small edit pays for every large face, so many large faces are slow |
| **Levels: each box in cells of its own size** | **at most 64 cells per triangle** | **at most the occupied cells, per triangle** | **`face_grid.h` and `.cc`, two filters in `validate_grid.cc`** |
| The box tree (`FaceBvh`) for everything | linear | fixed: the tree skips what is far away | the owner's decision (DEC-020); see below |

**The box tree in place of the grid** would leave one structure, which the editor already keeps when `face_bvh()` is used:

- A one-face update costs 0.03 ms at 10⁵ faces and 0.4 ms at 10⁶ (`design/spatial-queries.md` §6.3). The fixed part grows with
  the number of treelets; the grid's update doesn't grow with the complex.
- It holds no wires, and the grid does. It would need a second tree, or wires as blocks.
- `validate_global_grid`, `Region0Winding` and the tests that use grid records would have to be rewritten.
- Levels don't stand in the way of doing this later, since the grid's interface stays the same.

## Proposal: levels

- **Cells:** level `l` has cells of side `cell() * 2^l`. `CellKey` gets the level, and each level has its own map. `cell()`
  keeps its meaning: level 0, from the median face.
- **Entering:** a face of at most 64 cells is entered as now, at level 0. A larger one is entered by its triangles, each at the
  finest level where its box meets at most 64 cells. A face without triangles does the same with its own box.
- **Wires:** at the finest level where no segment of the wire is cut into more than 64 pieces.
- **`query`:** visits each occupied level. If the box meets more cells of a level than are occupied, it goes through the
  occupied cells instead, so a box query never costs more than going through the grid.
- **`query_segment`:** walks the segment once per occupied level, in pieces of that level's cell. It returns the pieces of all
  levels.
- **What stays:** the interface, `Rec`, the updates by rows, and `same_as` against a fresh build with the same cell. Levels depend
  only on a box and `cell()`, so a kept grid still equals a fresh one.
- **Two filters in `validate_global_grid`,** as a query now reports entries from further away:
  - **Wires:** a wire is taken only if one of its segments' boxes meets the triangle's box. Today every reported wire is
    checked against all faces along it. Without the filter, an old fault at the far end of a long wire makes an unrelated edit
    beside it `Invalid`. The old grid does that only within one cell.
  - **Triangles of large faces** whose box doesn't meet the triangle's are dropped before sorting.
- **Keys:** the maps' keys don't hold the level, since each level has its own map. Only `Rec`'s cells do.
- **Coordinates out of range:** cell ranges are computed in double, and a box goes to a level where they fit in `int64_t`. A box
  that isn't finite is refused. Today a face from x = -1e30 to 0 doesn't finish, and one from 0 to 1e30 gets no cells and is never
  found.

### Measured on the prototype (draft 1)

| Large faces | Peak | Grid build | Edit of a small face | Edit of a large face |
|---|---|---|---|---|
| none (side 0.1) | 21 MB | 45 ms | 0.19 ms | 0.21 ms |
| 20 m, sloped 1:10 | 26 MB | 63 ms | 0.18 ms | 1.7 ms |
| 50 m, flat | 25 MB | 47 ms | 0.20 ms | 1.8 ms |
| 100 m, sloped | 26 MB | 56 ms | 0.18 ms | 1.8 ms |
| 1,000 m, sloped | 25 MB | 30 ms | 0.20 ms | 1.9 ms |

- **An edit of the large face goes through the occupied cells of level 0,** once per triangle. So it grows with the model: the
  review measured 1.2 ms with 6,000 small faces, 24 ms with 100,000 and 47 ms with 400,000 (validation only).
- **Ordinary models pay a little.** With 200,000 small faces the review measured 351 MB in place of 319 for the grid, and builds
  about 30 % slower. Smaller keys should win some of it back; to be measured.
- **Many long thin faces:** with 2,500 of 800 × 0.1 m, validating a small edit went from 0.007 to 0.63 ms, and to 0.13 ms with the
  triangle filter. The grid went from 8.5 GB to 42 MB, and its build from 26 s to 0.08 s.
- `test_face_grid`, `test_containers`, `test_edit_primitives` and `test_topo_validate` pass unchanged.
- **`bench_regions`** (old and new run in turn, three times, on the terrain of 102,400 faces): `split_face` 34.9–36.8 ms before and
  35.9–38.2 ms after; a moved vertex 35.8–37.9 and 36.3–36.6 ms. No difference beyond the noise. City, hall and containers were run
  once each on a loaded machine and show no slowdown, but those runs can't show a small one.

### Known limits, not changed here

- **Editing a large face in a very large model,** as above. Counts of the occupied cells in coarser cells would let a query skip
  empty space. Left out until it matters: a region rebuild of such a model takes longer.
- **Smaller faces added later:** level 0 is fixed when the grid is built, so faces much smaller than its cell crowd into few cells.
  That is so today. Levels below 0 would fix it, as a later change.
  - Changed on 2026-12-27: the editor chooses the size again after many faces were updated (`edit/editor_grid.h`). A few small
    faces among many large ones still crowd, since the size follows the median.
- **Long walks:** a segment across the whole complex is walked in level-0 pieces, 10,000 for 1 km over 0.1 m. Also so today.

## Work

1. The levels in `face_grid.h` and `.cc`, from the prototype, with the smaller keys and the coordinate ranges; the header's
   description. The two filters in `validate_grid.cc`.
2. Tests, in `test_face_grid.cc`:
   - a slope of 1,000 m among small faces: at most 64 cells per triangle, which fails on the old grid by its count (a mutation check uses a
     5 m slope, not the full size);
   - every query and segment reports each face that a direct comparison of boxes finds, over levels and at a random mix of sizes;
   - a face that changes level, both ways, and a long wire: the updated grid equals a fresh one (`same_as`);
   - a wire with a fault at its far end, and an unrelated edit beside its start: the edit is accepted, as before;
   - at most a set number of entries reported per query, since a query that returns everything would pass the others;
   - box queries just below and above the switch to occupied cells, cells that aren't powers of two, negative and far-off
     coordinates, and coordinates out of range;
   - an edit of the slope through the editor finds the same faults as the unfiltered check.
3. `bench_face_grid.cc` stays as a manual benchmark, and also varies the number of small faces.
4. Docs: `design/core-data-model/07-topology-api.md` (it describes the cells), the note in the feedback plan, and the index.
5. The full-tier tests for editing, through a commit with `[ci full]`.

## Decision for the owner

**Decided 2026-12-23: build the levels.** DEC-020's question stays open.

- **Recommended:** build the levels now and leave DEC-020's question (whether the tree replaces the grid) open.
- **Otherwise:** replace the grid by the tree. More work, and one structure in place of two.

## As built

As planned, except:

- **`query_segment` goes through the occupied cells too,** where a level has fewer of them than the walk has pieces. A walk
  across coordinates like 1e30 would otherwise never end, and long walks over sparse levels get shorter.
- **A face or wire with a coordinate that isn't finite is left out of the grid,** without an error. Nothing checks for such
  coordinates before the grid does; an edit that should refuse them is separate work.
- **The occupied-cells switch** is tested by queries of mixed sizes, up to the whole model, and not at the exact switch.

Measured with `bench_face_grid`, old and final code on the same machine:

| Large faces | Small faces | Peak | Grid build | Edit of a small face | Edit of a large face |
|---|---|---|---|---|---|
| none | 6,000 | 20 MB | 12 ms | 0.20 ms | 0.19 ms |
| 20 m, sloped 1:10 | 6,000 | 24 MB | 16 ms | 0.19 ms | 1.9 ms |
| 50 m, flat | 6,000 | 25 MB | 19 ms | 0.19 ms | 1.7 ms |
| 1,000 m, sloped | 6,000 | 24 MB | 17 ms | 0.19 ms | 1.5 ms |
| 100 m, sloped | 100,000 | 364 MB, the model 179 | 301 ms | 0.52 ms | 26 ms |

- **What ordinary models pay:** with 200,000 small faces and no large one, three runs each in turn: peak 563–569 MB before and
  577–580 MB after (the model is 372 MB); grid build 318–394 ms before and 406–448 ms after, about 20 % more. Edits of a
  small face are the same (1.38–1.40 and 1.34–1.43 ms).
- **Mutation checks:** `test_face_grid` fails without the wire filter, with the coarsest level skipped by queries, and with one
  level only (on a 5 m slope).

## Pressure test

Done on 2026-12-23 by a fresh agent, which compared old and new code on its own models. All of its findings are taken up above.

- **Wrong in draft 1:**
  - "Results don't change": they did, for edits near long wires (validator run directly; the effect on an edit was read in the
    editor's code).
  - An edit of a large face was called "fixed", and explained by a box that covers the small faces. It doesn't cover them.
- **Missing:** the costs for ordinary models and for thin faces, coordinates out of range, and most of the added tests.
- **Survived:**
  - no entry missed in 23,968 box hits and 28,530 segment hits against brute force, with four cell sizes;
  - a kept grid equals a fresh one, and the bound of 64 cells per triangle holds;
  - 40 stacked slopes of 12 m: 32 MB in place of 2.5 GB, a small edit's validation 0.012 ms in place of 0.008.
