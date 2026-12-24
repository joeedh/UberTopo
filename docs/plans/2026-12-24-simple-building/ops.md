# Plan 5: the ops

Part of [the plan](../2026-12-24-simple-building.md). All are `Exact`. The names of in- and outputs are what a graph text has.
The small ops, the outlines and `layout.grid` are built, and described here as they are ([outcome](../2026-12-24-simple-building-outcome.md)). The other ops aren't built.

## Small ops on tables

| Op | Inputs → outputs | What it does |
|---|---|---|
| `logic` | `a`, `b` (optional): columns of flags; the parameter `kind`: `and`, `or`, `not` → `flags` | Rows are matched by id. `b` is needed for `and` and `or`, and refused for `not` |
| `select` | `choice`: column of flags; `no`, `no_number`, `no_text`, `yes`, `yes_number`, `yes_text` → `values` | Chooses row by row |
| `column.text` | `rows`: coll, `text` → `values` | The same text in every row |

- **`select` needs exactly one of the three inputs for each side:** a column, a number for all rows, or a text for all rows. A socket has one type, so one input can't take all three.
  - Whole numbers on one side and numbers with fractions on the other give numbers with fractions. Any other two types have to be equal.

## Outlines

| Op | Inputs → outputs |
|---|---|
| `profile.make` | the parameter `corners`: list of (key, x, y, ring), type `corner`; `before` (optional): further corners, put in front → `profile` |
| `profile.rect` | `width`, `depth` → `profile`, with the corner keys `a` to `d` |
| `frame.fit` | `profile` → `profile`, `frame` |

- **A profile** is one outer ring and its holes, in metres as `double`s. It isn't rounded before `extrude`. `ring` is 0 for the outer ring.
  Holes have any higher numbers. They are ordered by them and then numbered from 1.
  - At most 4,096 corners, and coordinates of at most 2²⁶ m.
- **`profile.make` turns** the outer ring counter-clockwise and the holes clockwise. It refuses fewer than three corners, an empty key, crossings, a hole outside or in another hole, sides shorter than 1 cm, and a corner
  closer than 1 cm to a side that it isn't an end of. So rounding can't make the outline touch itself.
  - A ring that is turned keeps its first corner.
  - A length may fall short of 1 cm by a tenth of a step, because of the rounding of `double`s.
- **Each corner has a draw key,** made from its key in the list.
- **`frame.fit`** puts the origin at the start of the longest side and x along it. Sides whose lengths differ by less than a tenth of a step count as equally long, and of those the one with
  the smallest corner key at its start counts. Without that, noise turned a rectangle by half a turn in 22 of 10,000 cases [run]. The sides of holes don't count.
  - Coordinates that differ by less than a tenth of a step get one value. Otherwise the two ends of a straight wall could be rounded to different steps, and the wall would be slanted.
    No coordinate moves by a tenth of a step or more.
  - It doesn't round to the grid, and it keeps the ids and draw keys of the corners.
  - The frame carries the position in the world, so large world coordinates never reach the grid.

## `extrude`

- **Inputs:** `profile`; `storeys`, a coll with the columns `height` and `number`; `base` (0); `parapet` (0), a height above the roof.
- **Output:** `shape`.
- **Levels** are the sums of the heights in the table's order, as `double`s, and each sum is rounded by itself.
- **Faces:** the lowest floor, a floor between storeys, the roof, and a wall for each side and storey. The parapet is a wall that stands on the roof's edge, with the outside on both sides.
- **Refuses:** no storeys, a height below 1 cm, a level beyond the grid.

## `shape.faces`, `shape.set_faces` and `shape.empty`

- **`shape.faces`** gives the table of faces with measures as further columns: `frame` (origin at the lower left corner seen from outside, x along the wall, z up, y into the building), `length`, `height`, `area`. For a face that isn't a
  rectangle, length and height are those of its bounding rectangle in that frame.
- **`shape.set_faces`** takes a shape and a table. It writes the table's columns to the faces with those ids. A table with only some of the faces leaves the others as they are. It refuses changes of `front`, `back` and `fills`.
  - It ignores the measures `frame`, `length`, `height` and `area`, which would be wrong after the next op.
  - A new column that only some faces have gets the empty value on the others.
- **`shape.empty`** has no inputs and gives a shape without faces.

## `layout.grid`

- **Inputs:** `walls`: coll with `length` and `height`; `spacing`, `margin`, `width`, `height`, `sill`.
- **Output:** `openings`, a coll with `wall` (ref), `number` (the bay, from 0), `x` (the middle), `y` (the sill), `width`, `height`.
- As many bays as fit between the margins at the given spacing, spread evenly. A wall that is too short gets none, and also one that is lower than sill and height together.
- **An opening's id** comes from its wall's id and the bay, and its draw key from its wall's draw key and the bay.
- **Refuses** sizes that aren't above 0 (margin and sill may be 0), openings wider than the spacing, and walls without the columns. It doesn't check the 2 cm of `face.openings`.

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
- The ridge runs along the longer side. A hip roof whose ridge would be shorter than 1 cm, as on a square, becomes a pyramid. Ids come from the corner where each eave starts.
- **Refuses** a plan that isn't a rectangle along the axes after rounding, a parapet, and a second roof.
- **Flat on the grid:** each slope contains a horizontal eave along an axis and has a horizontal ridge parallel to it. The shed's slope has two pairs of equal heights.
- `kind` is the first enum input of an op. A graph can so give it to its users as an input.

## `body.finish`

- **Inputs:** `shape`; `inside`: the enum occupancy, `empty` unless stated; the parameter `check`: `quick` or `full`.
- **Outputs:** `body`; `bent`, the number of faces that aren't exactly flat.
- Builds the complex, its regions, the occupancy and the columns, and freezes it.
- **Errors:** everything that the builder reports; a space without a region of its own; a region without a space; a conflict between the sides of a region. `full` adds the global check.
