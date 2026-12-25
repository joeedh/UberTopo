# Plan 6: the ops

Part of [the plan](../2026-12-24-barriers-and-power-lines.md), draft 2. All ops are `Exact`. "Step" is the grid's step of 2⁻¹³ m.

## Paths

| Op | Inputs → outputs |
|---|---|
| `curve.polyline` | parameter `points`: list of (key, x, y, z), type `waypoint`; `before` (optional); `closed` = false → `curve` |
| `curve.stations` | `curve`, `spacing`, `anchor` = 0; parameter `spread`: `exact` or `even` → `items` |

- **`curve`** is an opaque type: points in metres as `double`s, a key and a draw key for each, open or closed. Plan 7 can add other kinds of runs to it.
- **`curve.polyline` refuses** fewer than two points (three if closed), an empty or repeated key, two neighbouring points less than 1 cm apart in plan, and points beyond 2²⁶ m.
- **`curve` can't be an input of a run,** as only types with literals can. It can go into and out of groups, through `switch.curve`, and into saved state.
- **Distances are measured in plan,** so poles on a slope have the same distance on a map.
- **`exact`:** stations at `anchor` + n · `spacing` along the whole path, for all whole numbers n that lie on it. Corners get no station of their own. Id and draw key come from n. A closed path gets no second station at its start.
- **`even`:** a station at each corner, and between two corners as many as are needed so that no gap is longer than `spacing`, with equal gaps in each run. Id and draw key come from the key of the run's first corner and the number in the run. So a change of one run
  leaves the others alone. `anchor` must be 0.
- **Rounding may not decide how many stations there are:** both count with a tolerance of 0.5 mm, but at most a hundredth of the spacing, as `layout.grid` does. Without it the last pole was missing at 14 of 360 directions of a path of exactly 320 m [run]. The same
  tolerance decides whether a station of `exact` stands on a corner.
- **Columns:** `frame` (x along the path and level, z up; at a corner x lies along the bisector), `number` (n, or the place along the path for `even`), `next` (ref; null at the end of an open path, the first station for a closed one, but null if that is the only station),
  `is_last` (true for the last row, on a closed path too), `distance` (m from the start), `corner` (the corner's key, or empty). The ends of an open path count as corners.
- **Not kept when a run gets more stations:** `number` and `distance` of the stations after it. Ids and draw keys are.
- **Refuses** a spacing below 1 cm, an `anchor` beyond 2²⁶ m, more than 2²⁰ stations, a path without a station, and a station on a corner with a turn of 180°, which has no bisector.

## Sections

| Op | Inputs → outputs |
|---|---|
| `section.make` | parameter `corners`: list of (key, x, y, class), type `section_corner`; `before` (optional); `closed` = true → `section` |

- **Meaning of x and y:** for `sweep`, x is the distance to the left of the path and y the height above it. For `revolve`, x is the distance from the axis and y the height.
- **`class`** is the class of the faces that start at this corner. It can be empty.
- **It refuses** what `profile.make` refuses: crossings, sides under 1 cm, a corner closer than 1 cm to another side. It also refuses more than 256 corners. The corners keep their order, clockwise or not, because `number` counts the sides in that order.

## `sweep`

- **Inputs:** `section`, `curve`, `material` = "" → `shape`.
- **Upright:** at each point of the path the section stands in a vertical plane. Within a run it is only shifted, so a wall on a slope has vertical ends and its top follows the slope.
- **Corners are mitred:** the section's plane contains the bisector, and x is divided by the cosine of half the turn.
- **A closed section** gives a solid with one space. An open path gets two caps, and a closed path none.
- **An open section** gives a sheet with the outside on both sides, without caps. A fence is a section with two corners, one above the other.
- **Faces:** one for each side of the section and run of the path. A side whose four points are further than a step from a plane is split into two triangles. That happens to level or slanted sides at a corner of a path that isn't level.
  - **The diagonal** starts, at the beginning of the run, at the side's corner with the smaller x. So the top and the underside of a coping are split alike. With one fixed diagonal they cross each other on some paths [run].
  - **After that** `sweep` compares the split faces of each run with each other and refuses the path if two cross. That can happen if two sides lie over different intervals of x, as in an undercut coping. Steep runs are compared as a whole, also with the next run.
- **Ids:** a point from (path corner, section corner), a face from (path corner, section corner), and a half of a split face also from the half. A cap from the path's corner and its end.
- **Columns:** `class` from the section, `corner` the key of the path's corner, `number` the place of the side in the section, `thickness` 0. A new column `side` has the key of the section's corner. A cap has the class `cap`, the key of the path's end, the number 0 or 1, and an empty `side`.
- **The space** of a solid has the class `solid`, no storey and the number 0. `revolve` does the same.
- **It refuses** turns above 150°, and a run so short that the mitres on one side of it cross or leave less than 1 cm. It also refuses runs that aren't neighbours and come closer than 1 mm in plan with the section's width added, even at different heights. A path that passes over itself needs two sweeps.

## `revolve`

- **Inputs:** `section` (open), `segments` = 12, `material` = "" → `shape`.
- **The section** starts and ends on the axis (x = 0), has x > 0 in between, and doesn't cross itself. It may go outwards and inwards, also at one height. It gives a closed solid around z.
- **Points:** the sines and cosines come from `detmath` for one eighth of the circle and are mirrored for the rest, if `segments` can be divided by 8. So such a part is symmetric to the step.
- **Faces:** a quad for each side and segment, a triangle at the axis. A side at one height that touches the axis (a flat end) becomes one face with all segments, named by the section's corner alone, with the number 0.
- **Ids:** (section corner, segment). **Columns:** `class` from the section, `corner` empty, `number` the segment, and `side` as in `sweep`.
- **Refuses** fewer than 3 or more than 256 segments, and a radius so small that two neighbouring points are closer than 8 steps (1 mm).

## `shape.mirror`

- **Inputs:** `shape`; parameter `plane`: `yz`, `zx` or `xy` → `shape`, with both halves.
- **Points on the plane are shared.** All others must lie on one side of it.
- **A face in the plane goes,** and the spaces on both sides of it become one. The spaces of both halves that met there become one space, with the original's id. Every other space gets a mirrored copy.
- **Columns:** `corner`, `number` and `side` are the same in both halves. A new column `half` is empty for the original faces and has the name of the plane for the mirrored ones, or for example `yz zx` after a second mirror.
- **Ids:** the original half keeps its ids. A mirrored element's id comes from the original's.
- **It refuses** a shape with points on both sides, one that doesn't touch the plane, one with all faces in the plane, and a bent face whose fold lies in the plane.

## `body.set_columns`

- **Inputs:** `body`; `faces`: a coll whose rows are faces of the body; parameter `columns`: a list of names → `body`.
- It writes columns with numbers or flags to the faces, under the name `user.NAME`. Faces without a row get 0 in a new column, and keep their value in one that the body has already. So a fence gets its `porosity`.
- The ids of a shape's faces are those of its body, so the table can come from `shape.faces`.
- **The body's list of columns** is part of its hash and its saved form, and is kept when the body is renamed. A body without extra columns has the same bytes as before.
- **It refuses** other types of cells, a row that isn't a face, a name that isn't in the table, a column of another type than numbers and flags, and one that the body has with another type.

## `wire.span`

- **Inputs:** `pairs`: a coll with `frame` and `to_frame`; `sag`; `radius`; `of_span` = 0; `material` = "" → `items`, instances.
- **The curve** is a catenary. `sag` is the height between the middle of the straight line and the wire. If `of_span` isn't 0, it is the length of span for which `sag` holds, and other spans get a sag that grows with the square of their length. Such a sag is kept between 1 mm and the span.
- **The frame** of an instance has its origin at `frame`, z up, and x level towards the other end. The prototype has its ends at (0, 0, 0) and (d, 0, h), both rounded to steps, and the sag is rounded to steps too. Wires with equal numbers share a prototype. The far end is off by at most 0.09 mm.
- **The body** has one edge with the curve and the columns `wire.radius`, `mat.name` and `proc.draw`, and two vertices.
- **Ids:** an instance's id comes from its row in `pairs`. An instance's draw key comes from its row's draw key.
- **Columns:** those of `pairs` are carried along, except `frame`, `prototype`, `mirrored`, `connector`, `connector_of`, `connector_kind`, `attached_to`, `attached_connector`, `mate_connector`, `mate_offset` and all that start with `to_`. They describe the connector, and a host would report
  the wire as being in the wrong place.
- **Refs:** a ref to another row of `pairs` becomes a ref to that row's wire. In `next`, a ref to a row that isn't in `pairs` becomes null. In other columns it stays, because it can name a row of another table.
- **It refuses** ends less than 1 cm apart in plan, spans above 8,000 m, a sag below 1 mm or above the span, and a radius that isn't above 0. It also refuses an `of_span` that is neither 0 nor from 1 cm to 8,000 m, a `sag` above `of_span`, a wire that would hang more than 8,192 m below its first end, and an almost vertical one whose points can't be calculated to 1 mm.

## `assembly.add` and `body.realize`

| Op | Inputs → outputs |
|---|---|
| `assembly.add` | `before` (optional), `name`, `items`: coll of instances → `assembly` |
| `body.realize` | `parts`: assembly → `body`, `bent` |

- **`assembly`** is an ordered list of tables with names. `assembly.add` refuses an empty or repeated name, a table without prototypes, and an instance id that is in the assembly already. `switch.assembly` chooses between two.
- **`body.realize`, step by step:**
  1. Every prototype must be a `body` without wires.
  2. Faces without a material get that of the instance's column `material`, if there is one. G2 sets materials there.
  3. Each instance is rounded: for quarter turns and mirrors the shift alone, with [floor(s + ½)](../2026-12-24-placement-record/frames.md#frames-and-a-bodys-grid), and for other turns each point.
  4. Instances form a group if the box of a face of one touches that of a face of the other, or if one lies in a space of the other, which can be an empty room. The second is tested with one point for each connected piece of a part, where the boxes of whole parts overlap. A group of one is copied.
  5. Each larger group is joined with one union, in the order of the assembly. Operands with sheets or single walls are `thin`, and all get `occupancy_rules`. Classes and materials get common numbers first. The union checks its result, and repairs one that rounding has made invalid.
  6. Each copied part is checked at its place, but a body whose copies are only shifted, mirrored or turned by quarters only once. The whole result isn't checked again.
  7. All results go into one body. Names of classes and materials that no face has any more are left out.
- **Ids:** (instance id, inner id). In a joined group they are made with `make_id()` from the names that the Boolean gives, since an op may not give an id that it didn't make. If two regions have one name there, the second gets an id from its smallest face and the side of it. If a part that stood alone gets a neighbour, all of its ids change.
- **Draw keys:** (table's name, instance's draw key, face's draw key).
- **Regions:** at least one for each space of each part, with its occupancy, and one for each piece if another part cuts it. Where parts overlap, solid wins over empty, and otherwise the first one in the assembly wins. A later part that lies wholly inside an earlier solid one is gone. A sheet gives way to solids in both orders.
- **A closed gap between parts,** such as the inside of a box made of six boards, becomes a space of its own that is empty. The outside of a part that stands free in it is that space.
- **Extra columns** (`user.NAME`) are kept. Faces of parts without such a column get 0. Two parts that have it with different types are refused.
- **It refuses** a prototype that isn't a body, a body with wires, points beyond ±8,192 m, a column `material` that isn't of the type string, a part that is no valid body after rounding, and a union that fails. The error names the parts.
- **`bent`** is the number of faces that aren't exactly flat.
