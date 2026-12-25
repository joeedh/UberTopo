# Plan 5: the ops

Part of [the plan](../2026-12-24-simple-building.md). All are `Exact`. The names of in- and outputs are what a graph text has.
All are built, and described here as they are ([outcome](../2026-12-24-simple-building-outcome.md)).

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
- **Order of the rows:** for each storey its floor and its walls, then the roof, then the parapet.
- **Front and back:** the front of a wall looks outside, and that of a floor or roof looks up.
- **Refuses:** no storeys, a height or a parapet below 1 cm (0 means no parapet), and levels or corners more than 8,192 m from the origin.

## `shape.faces`, `shape.set_faces` and `shape.empty`

- **`shape.faces`** gives the table of faces with measures as further columns: `frame` (origin at the lower left corner seen from outside, x along the wall, z up, y into the building), `length`, `height`, `area`. For a face that isn't a
  rectangle, length and height are those of its bounding rectangle in that frame, and the area is without the holes.
  - On a sloped face, x is level and z goes up along the slope. On a level face, x is the shape's x, and "outside" is the front.
  - A face without an area is refused.
- **`shape.set_faces`** takes a shape and a table. It writes the table's columns to the faces with those ids. A table with only some of the faces leaves the others as they are. It refuses changes of `front`, `back` and `fills`, rows that aren't faces of the shape, and another type of cells than the shape has in that column.
  - It ignores the measures `frame`, `length`, `height` and `area`, which would be wrong after the next op.
  - A new column that only some faces have gets the empty value on the others.
- **`shape.empty`** has no inputs and gives a shape without faces.

## `layout.grid`

- **Inputs:** `walls`: coll with `length` and `height`; `spacing`, `margin`, `width`, `height`, `sill`.
- **Output:** `openings`, a coll with `wall` (ref), `number` (the bay, from 0), `x` (the middle), `y` (the sill), `width`, `height`.
- As many bays as fit between the margins at the given spacing, spread evenly. A wall that is too short gets none, and also one that is lower than sill and height together.
- **0.5 mm may be missing for the last bay,** but no more than a hundredth of a bay. Otherwise a wall of a turned building, which can be up to 0.17 mm shorter than the outline says, would lose a bay that fits exactly.
- **An opening's id** comes from its wall's id and the bay, and its draw key from its wall's draw key and the bay.
- **Refuses** sizes that aren't above 0 (margin and sill may be 0), openings wider than the spacing, and walls without the columns. It doesn't check the 2 cm of `face.openings`.

## `face.openings`

- **Inputs:** `shape`; `openings`: a coll with `wall`, `x` (the middle, from the lower left corner seen from the front), `y` (the lower edge), `width`, `height`, and optionally `class`, `material` and `open`; `depth` (0.15 m): how far the pane lies behind the wall.
- **Output:** `shape`, in which the walls have holes. Each opening gets a pane, and with a depth above 0 four reveals.
- **A wall** is any face that is an upright rectangle with four points: also a parapet, or the pane of an earlier call.
- **The new faces** come after the others, for each opening the pane and then the reveals: bottom, right, top, left. [shape.md](shape.md) says what is in their columns.
  - The pane has the opening's `class`, or `pane` if that is empty or missing.
- **`open`** leaves the pane out, and the reveals stay. The spaces on both sides of the wall become one: the outside if it is one of them, as for every outer wall, or else the first one in `spaces`.
  The op writes this to all faces of the shape and takes the other space out of `spaces`, since the storey is no longer closed.
- **Used twice,** for windows and then for doors, the second takes the holes of the first into account. The second can have another depth.
- **An empty table** gives the shape as it was.

**What it refuses.** It stops at the first fault, and names the opening's row and the wall:

| Check | Where |
|---|---|
| A width or height below 1 cm, or a depth below 1 cm that isn't 0 | – |
| An opening closer than 2 cm to an edge of its wall | In the wall's plane |
| Two openings that overlap or are closer than 2 cm | In the wall's plane, with the holes that are there already |
| A wall that isn't upright and rectangular | – |
| Reveals or panes that meet a face, or those of another opening | In space, among all faces of the shape |
| A pane more than 8,192 m from the origin | – |
| A ref that names no face | – |

- **The 2 cm may be short by two steps,** because the wall itself is rounded.
- **Reveals and panes keep two steps** from other faces. The hole in a slanted wall can be up to a step beside the wall's plane.
- **An opening counts as a full box** between hole and pane. So a pane in the empty hole of another opening is refused. A sloped face, or one that isn't convex, may count as met although the opening only passes near it.
- **What it accepts is free of crossings,** so `body.finish` needs no full check because of it.

## `roof.pitched`

- **Inputs:** `shape`; `kind`, the enum `roof_kind`: `gable` (unless stated), `hip` or `shed`; `pitch` as rise over run (0.75).
- **Output:** `shape`. The former roof becomes the floor of a new space, the attic. [shape.md](shape.md) has the columns and ids of the new faces.
- **It finds the roof by its class:** exactly one face with the class `roof`, level, and with nothing above it. The walls and floors may have any class. A graph that gives the roof another class does it after this op.
- **Order of the rows:** those that were there, then one face for each side of the roof, in the order of its corners.
- **The ridge** runs along the longer side.
  - Sides that differ by at most two steps of the grid (0.24 mm) count as equal, and then it runs along x. So rounding can't decide it.
  - A hip roof whose ridge would be shorter than 1 cm, as on a square, becomes a pyramid.
- **A shed roof** has its eave at the long side with the smaller y, and rises towards the larger y. If the ridge runs along y, it is x instead. After `frame.fit` the eave is the side at the origin, so among equally long sides it is the one whose first corner has the smallest key.
- **The height** is rounded to the grid: the pitch times half the width, or times the whole width for a shed roof.
- **Every slope is exactly flat.** It has a level eave along an axis, and above that either a level edge parallel to it or a single point. That also holds if the ridge can't be in the middle, because the width has an odd number of steps.
- **Openings** can come before or after this op, with the same result for those in walls. `face.openings` can also cut the high side of a shed roof, the only gable that is a rectangle.
- **Refuses,** and says what to do about it:

| Error | Detail |
|---|---|
| No roof, or two | By the class `roof` |
| A second pitched roof | If any face of the shape is sloped, whatever its class |
| A parapet, or another face that reaches above the roof | |
| A plan that isn't a rectangle along the axes after rounding | Also one with a courtyard, or with a corner in the middle of a side |
| A pitch that isn't above 0 | |
| A pitch that puts the ridge less than 1 cm above the eaves, or beyond the 8,192 m of the grid | |

## `body.finish`

- **Inputs:** `shape`; `inside`: the enum occupancy, `empty` unless stated; the parameter `check`: the enum `body_check`, `quick` unless stated, or `full`.
- **Outputs:** `body`; `bent`, the number of faces that aren't exactly flat.
- Builds the complex, its regions, the occupancy and the columns, and freezes it.
- **Errors,** always with the class, corner and storey of the faces and the storey or class of the spaces:

| Error | Example |
|---|---|
| A face that can't be built | A loop without area or that goes through a point twice, a hole that runs the wrong way round, loops that meet in a point, a face so bent that it can't be filled |
| Faces that meet at an edge and lie on each other | A wall that is there twice |
| Faces that touch where they share no edge, if the regions can't be found because of it | A box from floor to ceiling without edges in the two floors |
| A space that isn't closed | A window without a pane |
| A closed room without a space, or a face that has the outside where a space is | – |
| Two spaces in one room | A hole in the floor between two storeys |
| One space in two rooms | – |
| A space that no face borders on | – |
| With `full`: everything that the global check of `topo/validate.h` finds | Faces that cross, faces that cross themselves |

- **`quick` misses some faces that touch or cross** where they share no edge, because it only looks where that gets in the way of the regions.
- A shape without faces gives a body without faces.

## `proto.make.body`, `switch.shape`, `switch.body`

They are the ops `proto.make.TYPE` and `switch.TYPE` that every type can have, for these two.
