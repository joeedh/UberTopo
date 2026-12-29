# Stage 1: sheets that touch a fin don't stop the regions, built

Part of [Sheets that cross each other on purpose](../2026-12-28-crossing-sheets.md). Built on 2026-12-28.

- **A fin** is a face that hangs on an edge of a solid, with the same region on both sides, such as a curtain in a room.
- **The fault:** a sheet that touched a fin inside a solid could stop the regions from being built (`TouchingShell`). After that, no edit that changes the topology worked.
- **Now** such a sheet gets the region of the room, wherever it touches the fin: flat on it, through it, with a corner on it, or sharing a corner with it.
- **Marks:** [run] was measured or tested, [read] is from the code.

## What was changed

- `nest()` in `topo/regions/region_nesting_impl.h` places a shell by testing one of its points against the faces of each outer shell around it. It now leaves out the faces that have both sides in that outer shell.
- Nothing else changed. The test points are chosen as before, and so are the outer shells that a shell is tested against.

## Why that is right

- **The two sides of a fin cancel.** The test counts how often a line from the point crosses the outer shell, with a sign for the direction. A fin is crossed by both of its sides at once, with opposite signs, so it never adds anything.
  The exact test is antisymmetric too: turning a triangle round turns only the sign [read].
- **The walls alone still form closed surfaces,** because leaving out a fin takes away a face and its reverse. So the count is right for every point that isn't on a wall, also for a point on a fin.
- **A face that divides a room stays.** Its two sides are in different shells, so it isn't a fin.
- **An outer shell never loses all its faces.** A shell with only fins encloses nothing, so it counts as a sheet. Nothing is tested against sheets [read].
- **Volumes aren't affected.** Which outer shell is the innermost one is decided by volume, and fins add nothing to it [read].

## Which other code asks the same question

- **There is one build, not two.** `rebuild_regions` in the editor runs the same `build_regions` on a mesh that has older regions, and so do Booleans, bodies and `validate` [read].
- **The container checks stay as they are.** `Region0Winding` and `add_region_sides` (`topo/validate_detail.h`) ask whether a loose vertex or wire lies strictly inside a region. One that lies on a fin doesn't, so there the fin has to stay [read].

## Tests

`tests/test_region_fins.cc`, with rooms from `tests/support/fin_rooms.h`. The space on each side of each face is known from how the rooms are made, so nothing is compared only with another run of the same code.

- **The rooms:** a hall with two rooms in it that share a wall, a solid block in one of them, a partition with a window that is open or closed, a hut divided in two, and ten fins, inside and outside of solids. One fin hangs on
  another, and two of them cross.
- **Random sheets** lie flat on fins, go through them, have a corner on one or share a corner. In some rooms, solids stand on fins or have one going through them.
- **Each of 24 sets of rooms is built with three orders** of its vertices and faces, in `Lattice`, `double` and `float`, and for the last two also turned by an angle, so that every corner is rounded.
- **By hand:** a sheet flat on a fin; one that shares all its corners with the solid, so that the test point is inside it and exactly on the fin; sheets on a wall and on the wall between two rooms, which are still refused; sheets
  without any solid.
- **Edits:** faces are removed one after another, also those that divide a room. After each step, and after undo and redo, the regions and their IDs are those of a new mesh with the same faces.
- **A mesh made with such a sheet** can be edited elsewhere.

**Before and after** [run], with models that aren't part of the tests:

| Models | Built before | Built now | Same hash where both were built |
|---|---|---|---|
| Rooms with fins, whole coordinates, 400 in each of three types | 255 | 1,200 | 255 |
| The same, turned, 400 in `double` and in `float` | 776 | 800 | 776 |
| Generated cities, the bench's city, hall and terrain | 123 | 123 | 123 |
| Small meshes made of faces that cross and touch, 1,440 | 1,125 | 1,125 | 1,125 |

The other 315 small meshes have a shell without a volume and fail as before (`DegenerateShell`).

**Deliberate mistakes** [run]. Each was put in, tested and taken out again:

| Mistake | Caught |
|---|---|
| No fin is left out | yes |
| Faces are left out whose other side is in any outer shell, so walls between rooms go | yes |
| Only one of a fin's two sides is left out | yes |
| Only fins are kept | yes |
| Reading stops at the first fin | yes |
| Only the first two sides of fins are left out | yes |
| A point on a wall counts as a point beside it | yes |
| A corner that a sheet shares only with a fin may be its test point | no, because it isn't wrong: a point on a fin is as good as any other. The regions were the same in every model above |

## Speed

`build_regions` alone on one thread, two programs that differ only in this change, in turns, median of 14 runs with 15 to 25 builds each [run]:

| Model | Faces | Before | After |
|---|---|---|---|
| City | 36,576 | 58.4 ms | 59.0 ms |
| Hall with 2,000 objects | 21,600 | 136.6 ms | 136.6 ms |
| Terrain | 40,000 | 73.2 ms | 72.2 ms |

Equal runs differed by more than that, so there is no difference that can be measured.

## What stays as it was

- **A sheet that touches a wall** can still give `TouchingShell`, also where a fin hangs on that wall. That is a sheet with a solid, which the plan doesn't allow.
- **A sheet through a wall** still gets a region that depends on the order of its vertices.
- **A sheet that shares all its corners with the solid** needs a test point inside one of its faces, which rounded coordinates can't always give (`NoTestPoint`). It didn't happen in 2,034 turned rooms with a sheet between the corners of three fins [run].
- **The check for crossing faces** still refuses a sheet that touches a fin when an edit makes it. Such meshes come from `ubertopo.complex.make`, which doesn't check.
