# Plan 5: the ops

Part of [the plan](../2026-12-24-simple-building.md). All are `Exact`. The names of in- and outputs are what a graph text has.

## Small ops on tables

| Op | Inputs → outputs | What it does |
|---|---|---|
| `logic` | a, b (optional): columns of flags; kind: and, or, not → column | Rows are matched by id |
| `select` | choice: column of flags; no, yes: columns or numbers → column | Chooses row by row |
| `column.text` | rows: coll, text → column | The same text in every row |

## Outlines

| Op | Inputs → outputs |
|---|---|
| `profile.make` | `corners`: list of (key, x, y, ring) → `profile` |
| `profile.rect` | width, depth → `profile`, with the corner keys `a` to `d` |
| `frame.fit` | `profile` → `profile`, `frame` |

- **A profile** is one outer ring and its holes, in metres as `double`s. It isn't rounded before `extrude`. `ring` is 0 for the outer ring.
- **`profile.make` turns** the outer ring counter-clockwise and the holes clockwise. It refuses fewer than three corners, crossings, rings that touch, a hole outside, and sides shorter than 1 mm.
- **`frame.fit`** puts the origin at the start of the longest side and x along it. Of equally long sides the one with the smallest corner key counts.
  - Coordinates that differ by less than a tenth of a step get one value. Otherwise the two ends of a straight wall could be rounded to different steps, and the wall would be slanted.
  - The frame carries the position in the world, so large world coordinates never reach the grid.

## `extrude`

- **Inputs:** `profile`; `storeys`, a coll with the column `height`; `base` (0); `parapet` (0), a height above the roof.
- **Output:** `shape`.
- **Levels** are the sums of the heights in the table's order, as `double`s, and each sum is rounded by itself.
- **Faces:** the lowest floor, a floor between storeys, the roof, and a wall for each side and storey. The parapet is a wall that stands on the roof's edge, with the outside on both sides.
- **After rounding** it checks the outline again: no side of length 0, no crossing.
- **Refuses:** no storeys, a height below 1 cm, a level beyond the grid.

## `shape.faces` and `shape.set_faces`

- **`shape.faces`** gives the table of faces with measures as further columns: `frame` (origin at the lower left corner seen from outside, x along the wall, z up, y into the building), `length`, `height`, `area`. For a face that isn't a
  rectangle, length and height are those of its bounding rectangle in that frame.
- **`shape.set_faces`** takes a shape and a table. It writes the table's columns to the faces with those ids. A table with only some of the faces leaves the others as they are. It refuses changes of `front`, `back` and `fills`.

## `layout.grid`

- **Inputs:** `walls`: coll with `length` and `height`; `spacing`, `margin`, `width`, `height`, `sill`.
- **Output:** a coll of openings with `wall` (ref), `number`, `x`, `y`, `width`, `height`.
- As many bays as fit between the margins at the given spacing, spread evenly. A wall that is too short or too low gets none.

## `face.openings`

- **Inputs:** `shape`; `openings`: a coll with `wall`, `x` (the middle), `y` (the lower edge), `width`, `height`, and optionally `class`, `material` and `open`; `depth`: how far the pane lies behind the wall.
- **Output:** `shape`, in which the walls have holes. Each opening gets a pane, and with a depth above 0 four reveals.
- **`open`** leaves the pane out. The op then replaces that wall's space by the outside on all faces of the shape, and takes it out of `spaces`, since the storey is no longer closed.
- **Used twice,** for windows and then for doors, the second takes the holes of the first into account.

**What it refuses,** always naming the opening's row and the wall:

| Check | Where |
|---|---|
| An opening closer than 2 cm to an edge of its wall | In the wall's plane |
| Two openings that overlap or are closer than 2 cm | In the wall's plane, with the holes that are there already |
| A wall that isn't upright and rectangular | – |
| Reveals or panes that meet a wall, or those of another opening | In plan, among the faces of one space, if their heights overlap |
| A ref that names no face | – |

## `roof.pitched`

- **Inputs:** `shape`, `kind` (enum: gable, hip, shed), `pitch` as rise over run.
- **Output:** `shape`. The former roof becomes the floor of a new space, the attic.
- The ridge runs along the longer side. Ids come from the corner where each eave starts.
- **Refuses** a plan that isn't a rectangle along the axes after rounding, a parapet, and a second roof.
- **Flat on the grid:** each slope contains a horizontal eave along an axis and has a horizontal ridge parallel to it. The shed's slope has two pairs of equal heights.
- `kind` is the first enum input of an op. A graph can so give it to its users as an input.

## `body.finish`

- **Inputs:** `shape`; `inside`: the enum occupancy, `empty` unless stated; the parameter `check`: `quick` or `full`.
- **Outputs:** `body`; `bent`, the number of faces that aren't exactly flat.
- Builds the complex, its regions, the occupancy and the columns, and freezes it.
- **Errors:** everything that the builder reports; a space without a region of its own; a region without a space; a conflict between the sides of a region. `full` adds the global check.

## `body.realize`

- **Input:** placements whose prototypes have bodies. **Output:** `shape`, so that `body.finish` ends every graph in the same way.
- **Quarter turns:** the shift is rounded once, with [floor(s + ½)](../2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid), so parts that touch still do.
- **Other turns:** each point is rounded by itself, and faces may be bent. Two parts that touch may then overlap by a step. The op reports how many instances were turned like this.
- **Mirrored instances** have their loops reversed and their sides kept.
- **Ids:** (instance, element). **Draw keys:** those of the instance and the element.
