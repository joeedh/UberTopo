# Buildings from a procedural graph

Status: **built** by [plan 5](../plans/2026-12-24-simple-building-outcome.md), merged on 2026-12-24 ([UberTopo#15](https://github.com/joeedh/UberTopo/pull/15)). For people who build graphs, or write a host for them.

- [How to make a building](#how-to-make-a-building) has the order of the nodes, and [what can go wrong](#what-can-go-wrong) what to look out for when users can change the inputs. [Pitched roofs](#pitched-roofs) is about `roof.pitched`, [moving an outline](#moving-an-outline) about `profile.inset`, [buildings in a table](#buildings-in-a-table) about outlines for the rows of a table, [twisting a shape](#twisting-a-shape) about `shape.twist`, and [bending a shape](#bending-a-shape) about `shape.bend`.
- [ops.md](../plans/2026-12-24-simple-building/ops.md) has every op with its inputs, outputs and errors. [shape.md](../plans/2026-12-24-simple-building/shape.md) has the columns of the faces, the ids and the draw keys.
- **Two whole examples** are in `source/ubertopo/tests/data/proc/`: `building.graph.txt`, an L-shaped building with a door and two kinds of windows, and `house.graph.txt`, a house with a pitched roof.
  `tests/dcc/proc_building_proof.h` makes both node by node, which is easier to read than the texts.

## Two types

- A `shape` holds a building that is still being made. A `shape` has points, faces, and a table with a row for each face. Making and changing a `shape` is cheap.
- **`body`** is the finished building, a cell complex with its rooms. `body.finish` makes it from a shape, once, at the end. A prototype takes only a `body`, so the step can't be forgotten.

## How to make a building

| Step | Nodes | What they do |
|---|---|---|
| 1. Outline | `profile.make`, then `frame.fit` | Checks the corners. Then moves the outline into a frame of its own, with the longest side along x. Its second output is the frame that puts the building back in its place |
| 2. Storeys | `series`, then `attr.set` for the column `height` | A row for each storey, numbered from the first one. Compare `number` with 0 to give the ground floor another height |
| 3. Block | `extrude` | Walls, floors, a flat roof, and a parapet if its height isn't 0 |
| 4. Roof, if it is pitched | `roof.pitched` | Replaces the flat roof. The parapet has to be 0. See [pitched roofs](#pitched-roofs) |
| 5. Walls | `shape.faces`, `column.is`, `filter` | The table of faces with their length, height and area. Keep the rows whose `class` is `wall` |
| 6. Openings as a table | `layout.grid`, `random.pick`, `attr.set` | A row for each window, with its wall, place and size. Change the rows as you like: a `class` such as `window`, another height, or `open` for a window without a pane |
| 7. Cut them | `face.openings` | Cuts the holes and adds panes and reveals. Use it again for openings with another depth |
| 8. Level of detail | `switch.shape` | Chooses between the shapes of steps 3, 4 and 7 |
| 9. Materials | `shape.faces`, `column.is`, `select`, `attr.set`, `shape.set_faces` | Chooses a material and a thickness for each `class`, and writes both columns back |
| 10. Finish and place | `body.finish`, `proto.make.body`, `place.set` | Makes the body, then a part that can be placed, and places it with the frame of step 1 |

**Why in this order:**
- **`frame.fit` comes before `extrude`,** because `extrude` rounds all points to a grid of about 0.12 mm. Along the axes walls stay exactly flat. Far from the origin of the world the grid wouldn't reach.
- The graph adds the roof before the openings, so that the shape between the two steps is the level of detail "block with a roof". The other order works too.
- The graph assigns materials after the switch, so that the plain block gets materials as well.
- The group returns a prototype, not a body. The ids inside a prototype stay as they are in every group. A body gets new ones whenever it leaves a group, and has to be built again for that.

**A door:**
1. Split the walls with `filter`: `corner` is the key of the corner where the door's wall starts, and `number` is 0. Walls start at a corner and go counter-clockwise around the outline. The other output has the walls for the windows.
2. Use `layout.grid` on the door's wall and keep the row with the `number` 0, since `layout.grid` can't be asked for exactly one opening. Then set `x`, the middle of the door, from the wall's `length`.
3. Give it a sill of 2 cm. Every opening has to stay that far from the edges of its wall.

**Columns of the wall on its openings:** `attr.join` with `by` = `wall` copies them, for example the storey, so that a graph can leave out the panes of one storey.

**Ids stay the same if:**
- the corners keep their keys. A renamed corner is another corner, and its walls get other ids and other random choices;
- storeys are numbered by `series`. A list whose keys can be 0 gives ids by the place in the list, so a storey that is added in front changes them.

## Pitched roofs

`roof.pitched` puts a roof with an attic on the highest storey. `pitch` is the rise over the run: 1 is a slope of 45 degrees.

| `kind` | Outline | What it makes |
|---|---|---|
| `gable` | Any | A slope for each side, but the ends of wings become upright walls |
| `hip` | Any | A slope for each side |
| `shed` | A rectangle along the axes | One slope over the whole width |

**Which walls become gables.** The op chooses them:

- An end of a wing becomes a gable if the walls on both sides of it run back nearly parallel, within 20 degrees, and are at least half as long as the end. An L-shaped house gets two gables, a T-shaped one three.
- If a corner of the end is cut off, or if its wall has an extra corner in the middle, it stays a slope.
- Two neighbouring walls never both become gables.
- **A square that isn't along the axes gets no gables,** as its four slopes meet in one point. Put `frame.fit` before `extrude`, and it gets them.

**Good to know:**

- Because all slopes have the same pitch, a wider wing has a higher ridge.
- **On a rectangle along the axes every slope is exactly flat.** On other outlines the points are rounded to the grid, and a slope can be off by up to 2 mm, or by up to 5 mm on round outlines. `body.finish` counts such faces in `bent`. Nobody sees it in a picture: each slope is drawn with one normal.
- **Ids:** a slope keeps its id as long as the corner stays where its side starts. A point of a ridge keeps its id as long as the same sides meet there. If a wing gets so much wider that other sides meet, only the points there are new.

**Errors:**

| Message | What to do |
|---|---|
| "isn't a rectangle along the axes, as a shed roof needs it" | Another kind, or `frame.fit` before `extrude` |
| "only 256 are allowed" | Fewer corners |
| "no roof without faults was found" | Give round parts fewer sides, or change the pitch. It came up only on round outlines |
| "less than 0.01 m above the eaves" | A steeper pitch |
| "more than 8192 m above 0" | A flatter pitch. The tip of a gable counts too, and can be higher than the ridge |

## Moving an outline

`profile.inset` moves all sides of an outline by the same distance. Use it for a terrace that is set back from the facade, a kerb around a lawn, or a strip along a fence that stays free.

- **`distance`** is in metres. Above 0 moves the sides inwards, below 0 outwards. 0 gives the outline as it is.
- **Courtyards** get larger inwards and smaller outwards.
- **Corners stay sharp.** A corner with an angle of 10 degrees moves by 11.5 times the distance.

**What can change on the way:**

- A side vanishes when its neighbours meet. A narrow wing at the edge vanishes once the distance reaches half its width. A wing or a gap that would be narrower than 1 cm counts as gone.
- A courtyard can meet the outside, and becomes part of the outer edge. Outwards, a courtyard can vanish, and a yard with a narrow mouth can become a courtyard.
- A side that gets shorter than 1 cm is left out if its two neighbours can meet instead, no more than 5 cm away.

**Names and ids:** a side keeps its key and its id. If a side is cut in pieces, the first piece keeps them, and the others get `:2`, `:3` and so on after the key, skipping keys that are taken. So a door that is found by its corner stays on its wall while the distance changes.

**Errors:**

| Message | What to do |
|---|---|
| "at 0.5 m the outline falls apart, and a profile holds only one" | Stay below the distance that is named. Two rooms with a corridor 1 m wide between them fall apart at 0.5 m |
| "at 4 m nothing is left of the outline" | Stay below the distance that is named |
| "which is less than 1 cm", or "cross or touch" | Two parts of the result are too close to each other, nearly always because the outline is about to fall apart or to vanish. Use a smaller distance |
| "only 256 are allowed" | Use fewer corners |
| "no result without faults was found" | Change the distance a little, or use fewer corners. It came up in none of about 40,000 random outlines |

**When users choose the distance,** put a `switch` around the op or limit the distance, since these errors stop the run.

## Buildings in a table

A group can make a building for each row of a table (a `row` input). To give the rows outlines of their own:

1. **`row.text`** reads a text from a column of the row. With the name `key` it gives the name of the row.
2. **`profile.pick`** takes the outline with this name out of a list. Link the text to `name`, and write the corners of all outlines into its parameter `corners`.
3. **`profile.rect`,** if some rows are plain rectangles: link it to `otherwise`. A row whose name isn't in the list gets the rectangle.
4. **Go on as with one building.** Everything that needs an outline takes the output of `profile.pick`.

**An entry of `corners`** (the list type `outline_corner`):

| Field | What it is |
|---|---|
| `key` | A name for the entry. It has to be different in the whole list, or empty |
| `outline` | The outline that the corner belongs to |
| `corner` | The name of the corner. It has to be different within its outline, and the building's ids follow from it |
| `x`, `y` | In metres |
| `ring` | 0 for the outer edge, and another positive number for each courtyard |

- The rows of one outline have to list the corners in order around the outline. Other outlines may be in between.
- **Only the outline that is asked for is checked.** A mistake in one outline doesn't stop the others, and one that no row asks for isn't reported.
- **Corners from nodes:** `outline_corner.add` adds one, and `before` takes the list.
- **A changed corner** makes only the buildings again that use its outline.

**Flat and pitched roofs in one table:** read the pitch with `row.number` and choose with `switch.shape`. The flat side has a parapet, and the pitched one needs an `extrude` with the parapet 0.

**Errors:**

| Message | What to do |
|---|---|
| "there is no outline "shed"; the list has "office", "store"" | Correct the name, or link `otherwise` |
| "the name of the outline is empty" | The same |
| "entry 3, the corner "b", names no outline" | Fill in `outline`. Entries are counted from 0 |
| "the outline "office": two corners have the key "a"" | Give one another name in `corner`. After the name of the outline come the same messages as from `profile.make` |
| "the column "width" has values of the type float, not string" from `row.text` | Use `row.number` for numbers |

**With `otherwise`, a misspelled name isn't an error.** The row silently gets the other outline.

**Examples** in `source/ubertopo/tests/data/proc/`: `small_site.graph.txt`, whose tables are explained in the [guide to sites](procedural-sites.md#give-a-building-its-own-outline-and-roof), and `kept/outline-house-1.graph.txt`, one small house.

## Twisting a shape

`shape.twist` turns a shape about an axis, more and more along its length: a tower, a baluster, a corkscrew. It takes any `shape`, not only buildings, and gives a `shape`. ([Outcome](../plans/2026-12-29-graph-bending/stage-2-twist.md))

| Input | Default | What it is |
|---|---|---|
| `shape` | | The shape to twist |
| `axis` | the origin, z up | A frame. The shape turns about the z direction of the frame, starting at the frame's position |
| `angle` | | The angle of the whole turn, in degrees. Seen from the end back to the beginning, a positive angle turns to the left |
| `extent` | 0 | The length of the twisted part, in metres. 0 means that the twist reaches the end of the shape. Geometry beyond the twisted part turns as one piece, and geometry before the axis doesn't move |
| `bands` | 0 | The number of equal bands that the op cuts the shape into, 1 to 1,000. With 0, the op uses one band for each 10 degrees. A band can turn by 45 degrees at most |

The outputs are the new `shape`, and `end`: the frame at the end of the axis, turned like the shape there. Use it for a mast on the roof, or as the `axis` of the next twist. For an empty shape with `extent` 0 it is `axis` itself.

**Example, a twisted tower with 12 storeys of 3 m:**

| Step | Node | Values |
|---|---|---|
| 1. Outline | `profile.make` | A rectangle of 20 by 16 m **with its middle at the origin**, corners from (−10, −8) to (10, 8) |
| 2. Storeys, block, windows | `series`, `extrude`, `shape.faces`, `layout.grid`, `face.openings` | As [above](#how-to-make-a-building) |
| 3. Twist | `shape.twist` | `angle` 60, `bands` 12 |
| 4. Materials | `shape.faces`, `select`, `shape.set_faces` | After the twist, so that they can also use the new column `band` |
| 5. Finish | `body.finish`, `proto.make.body` | Place the prototype as often as you like |

**What to know before:**

- **Cut windows and doors before the twist.** Twisted walls become triangles, and `face.openings` needs flat walls.
- If you give no `axis`, the shape turns about the origin, not about the middle of the shape. An outline that begins at the origin turns about its corner. `frame.fit` puts the origin at a corner too. Then give an `axis`, for example from `frame.make` with `at` in the middle of the building.
- **For a building, use a band for each storey.** The cuts then lie at the floors: no window is cut, no wall gets more cuts than it needs, and all floors stay flat, level and whole.
- **Storeys of different heights** need more than one twist, because the bands of one twist are equal. For a ground floor of 4.5 m below five storeys of 3 m:
  1. `angle` 15, `extent` 4.5, `bands` 1. All storeys above turn along.
  2. `angle` 50, `bands` 5, and an `axis` at a height of 4.5 m. A steady twist needs the ratio of the angles to equal the ratio of the heights, so 15 to 50 matches 4.5 to 15.
- **Give the number of bands if the angle will change.** All faces then keep their keys at every angle. With 0, another angle can mean other cuts, and a material that was chosen for one piece of a wall is lost.

**Wide thin plates need more bands:**

- **Why:** a twisted face becomes triangles, which lie a little beside the true surface. If both sides of a plate have the same corners, both sides deviate by the same amount, so the plate stays correct. If only one side has windows or bumps, the plate gets thicker or thinner in places.
- **Rule:** at least `angle` in degrees × width / thickness / 34 bands. The volume is then right to a few percent. For half the error take twice as many.
  - A wall 10 m wide and 30 cm thick, with windows on one side only, needs 59 bands for 60 degrees. The outer walls of a hollow building are such plates too.
  - Solid buildings, bars and balusters don't need this. With 0 their volume is right to about 1 %, and thin parts beside the axis can be off by up to 11 %.
- The op refuses only clear errors. The op stops if the new volume of a room or part is less than half or more than one and a half times the old volume. "The space of storey 0 would change its volume from ... to ..." means: use more bands. It can't find one bad wall in a large room.

**Walls that cross:**

- With too few bands, a part can cross another one. Mostly this happens to **buildings with windows about a slanted axis**: a wall or floor then crosses the recess of a window. About one in twenty was affected at 10 degrees in a band.
- Only `body.finish` with `check` = `full` finds such a fault. The default value, `quick`, lets the fault pass. So use `full` at least once after you have chosen the angle and the bands, and always for a slanted axis. More bands help.

**The faces afterwards:**

- Every piece keeps the columns of its wall and its draw key, so random choices stay the same over a whole wall. The new column `band` is the number of its band from 0, −1 before the beginning, and the number of bands beyond the end. A second twist writes it again.
- **`corner` and `number` name several faces now,** all pieces of a wall. `attr.join_equal` by these columns can find more than one partner.
- **Refs to faces that were cut find nothing.** Use a table of openings or walls from before the twist only before it.
- **Placed parts don't follow by themselves.** Give their table to `place.twist` with the same values: see [Parts that follow a twist or a bend](#parts-that-follow-a-twist-or-a-bend).

**Errors of `shape.twist`:**

| Message | What to do |
|---|---|
| "1 band for 90 degrees is too few" | At least a band for each 45 degrees, or 0 |
| "angle is 10001 degrees, which is too much for 1000 bands of 10 degrees" | Give the number of bands |
| "the bands would be 0.001 m wide" | Fewer bands or a greater extent. They have to be more than 2 mm wide |
| "nothing of the shape lies beyond the beginning of the axis" | The axis points away from the shape, or begins at its end |
| "two corners fell together", "has no area left" | The part is too thin there |
| "would change its volume" | More bands |

## Bending a shape

`shape.bend` bends a shape along an arc: a curved terrace, a leaning tower, the arm of a lamp. It has the inputs, outputs and defaults of [`shape.twist`](#twisting-a-shape). ([Outcome](../plans/2026-12-29-graph-bending/stage-3-bend.md))

The following rules give the direction of the bend and the required position of the axis:

- Place `axis` along the shape as the shape is before the bend. The length along the z direction of `axis` becomes an arc, and the bend begins at the position of `axis`. Without `axis`, the op uses the origin with z up, which suits towers and lamps.
- **A positive `angle` bends from z towards x of the axis,** a negative one the other way.
- **Lengths stay the same on the plane through the axis,** square to its x direction. The side towards the centre gets shorter and the other one longer. So the axis decides which wall keeps its length: put it in the middle of the building, or on the street side.
- **The radius is `extent` / `angle`,** with the angle in radians: 57.3 × `extent` / `angle` in degrees.

**Example, a curved terrace of 6 houses,** each 6 m wide and 9 m deep:

| Step | Node | Values |
|---|---|---|
| 1. A straight terrace | `profile.make`, `extrude` | A rectangle from (0, 0) to (36, 9). The street is along y = 0 |
| 2. Windows and doors | `shape.faces`, `layout.grid`, `face.openings` | As [above](#how-to-make-a-building) |
| 3. The axis | `frame.make` | `at` (0, 0, 0), `z` (1, 0, 0) along the terrace, `x` (0, 1, 0) towards the garden |
| 4. Bend | `shape.bend` | `angle` 60, `extent` 36, `bands` 6 |
| 5. Finish | `body.finish`, `proto.make.body` | |

The street side keeps its 36 m, and the garden side gets shorter: 26.6 m on the arc. With `angle` −60 the centre is on the side of the street. The graph `source/ubertopo/tests/data/proc/curved_street.graph.txt` has such a terrace, a tower that twists and leans, and lamps with bent arms.

**What to know before:**

- **The shape can't reach the centre of the arc.** From the axis towards the centre there is room for less than the radius: 34.4 m in the example. The message "the bend reaches its centre" says how far the shape reaches and which `extent` is needed. Only what lies in the bands counts. A wide foot before the bend may reach farther.
- **Cut windows before the bend, with bands that fit.** Every cut goes through the whole shape. In a terrace, use a band for each house or for each window, so that no cut meets a window. In a tower, use a band for each storey.
- **Most walls stay flat between two cuts.** They get no triangles, so `face.openings` also works on them after the bend. In a terrace that is every upright wall. In a tower it is every wall that runs along the x or y direction of the axis. Slanted roofs, and diagonal walls of a tower, become triangles.
- **The arc has corners.** With 10 degrees in a band the wall is at most 0.4 % of the radius away from the true arc.
- **Give the number of bands if the angle will change,** as for a twist. All keys then stay the same.
- **`extent` 0 reaches to the end of the shape.** With a smaller one, the rest goes on straight: `angle` 90 and `extent` 2 make a gooseneck. With one that is longer than the shape, the shape gets only its share of the angle, and `end` lies beyond it.

**Full circles:**

- At 360 degrees, the two ends of a straight shape meet in the same place, but the ends don't join. The op refuses that: "two corners fell together ... it meets itself there".
- **For a ring with a gap,** use at most 359 degrees. A closed ring needs an outline with a courtyard.
- Beyond 360 degrees, the shape runs into itself, and the op doesn't always notice the overlap. A slanted bar can go on, because its turns lie beside each other: that is a coil.

**The op doesn't check volumes.** A bend changes them on purpose, and with 10 degrees in a band none of 7,778 shapes was off by more than a fifth.

- **What can be off:** thin plates with bumps or windows on one side only, if they slant like such a roof, by up to 20 %. Buildings about a slanted axis were off by up to 8 %. More bands help.
- **Upright buildings, swept bars and hollow buildings** are right to 0.1 %.

**Only `body.finish` with `check` = `full` finds walls that cross:** a shape bent over more than a full circle, a wide head that is bent down into the rest, or a building with windows about a slanted axis (about one in ten). `quick` is the default and lets them pass.

**Afterwards** the same holds [as for a twist](#twisting-a-shape): the column `band`, several faces with the same `corner` and `number`, refs to faces that were cut, and placed parts that don't follow by themselves. `place.bend` lets them follow, see [below](#parts-that-follow-a-twist-or-a-bend). A garden wall can follow if the same axis, `angle`, `extent` and `bands` bend it.

`shape.bend` reports all the errors of `shape.twist` except the volume error, and also reports these errors:

| Message | What to do |
|---|---|
| "the bend reaches its centre" | A greater `extent`, a smaller angle, or an axis nearer to the inner side |
| "it meets itself there" | Less than 360 degrees |

## Parts that follow a twist or a bend

`place.twist` and `place.bend` move the parts of a table as `shape.twist` and `shape.bend` move the points of a shape: balconies and lamps on a twisted tower, lamps and downpipes on a curved terrace, posts on a curved garden wall. ([Outcome](../plans/2026-12-29-graph-bending/stage-5-places.md))

1. Place the parts on the straight shape, for example with `place.at`.
2. Give the table to `place.twist` or `place.bend`, **with the same `axis`, `angle`, `extent` and `bands` as the shape.** Link them to the same nodes. The op can't notice other values, and the parts then stand beside the walls.

| Input | Default | What it is |
|---|---|---|
| `items` | | The parts, or any table with a column `frame` |
| `axis`, `angle`, `bands` | As for the shape | The same as for [the shape](#twisting-a-shape). 0 bands give the same number as there |
| `extent` | None, it has to be given | More than 0. A table doesn't know where the shape ends. If the shape got 0, give how far it reaches along the axis, for example the height of the tower, and better give the shape that number too |

The outputs are `items`, with the same rows in the same order, and `end`, the same frame as that of the shape.

**Where parts stand:**

| Place | Twist | Bend |
|---|---|---|
| On a cut, for example at a floor | On the wall | On the wall |
| Between two cuts | Up to about width × angle of a band / 4 beside the wall. The angle is in radians: 0.8 m for a wall of 20 m and 9 degrees | A cut lies on a wall that runs along the axis. At a wall square to the axis, parts of a cut were at most 4 cm from the wall in the tests. At a slanted wall, a cut can be up to about (reach of the wall along x) × (angle of a band) / 4 from the wall |
| Before the beginning | Not moved | Not moved |
| Beyond the extent | Exactly where the shape goes | Exactly where the shape goes |

- A point counts as "on a cut" if the point is at most 1 mm from the cut.
- **On a twisted building** four rules keep parts at the wall: see [Parts on twisted walls](#parts-on-twisted-walls).

**How parts turn:**

- **On a cut** they turn by the angle of the cut, as the floor there does. On a bent wall, which has a corner at each cut, that is the middle between both sides.
- **Between two cuts of a bend** all parts turn by the same angle, that of the middle of the band. The wall there is one flat piece, and a lamp lies flat on it.
- **Between two cuts of a twist** they turn by the angle at their height.
- **So a bend turns parts in steps:** from a cut to the place just beside it the angle jumps by half a band, 5 degrees with bands of 10. In a leaning tower, give every storey a band, so that what stands on the floors turns with them.
- **Parts keep their own form.** A balcony 6 m wide stays straight, also on a curved wall. For a part that has to bend, bend its shape.

**What stays:** ids, draw keys, sizes, `mirrored`, the rows' order and all other columns. `place.connectors` afterwards gives the connectors at their new places.

**Attached parts are refused.** Move the parents first, and use `place.mate` afterwards.

### Parts on twisted walls

A twisted piece of wall becomes two flat triangles with a fold between them. A part follows the curved surface through the corners of the piece instead, so it hovers in front of the wall or sinks into it. ([Measurements](https://github.com/joeedh/UberTopo/pull/102))

1. **Cut windows and doors before the twist,** with `face.openings`. They share the corners of the wall, so there is no gap.
2. **Put balconies at the floors.** Give each storey a row of its own in the `storeys` of `extrude`, and a band of its own. Parts at a floor are then exactly on the wall.
   - If one row of `extrude` goes over all storeys, `bands` has to put a cut at every floor. For 24 m and 60 degrees, 0 makes 6 bands of 4 m, and parts at the floors of a 12 m wall were up to 0.52 m off. With 8 bands, one for each 3 m, they were on it.
3. **Divide large blank walls into flush panels,** about every 3 m.
4. **Make a tall part a shape of its own,** such as a door in front of the wall, and twist it as the building.

**Small parts, such as lamps:** the greatest gap in metres, with storeys of 3 m and a band for each.

| Wall | 1.5° a storey | 3° | 5° | 7.5° | 10° |
|---|---|---|---|---|---|
| 4 m, blank | 0.03 | 0.05 | 0.09 | 0.13 | 0.17 |
| 8 m, blank | 0.05 | 0.10 | 0.17 | 0.26 | 0.35 |
| 12 m, blank | 0.08 | 0.16 | 0.26 | 0.39 | 0.52 |
| 20 m, blank | 0.13 | 0.26 | 0.44 | 0.65 | 0.87 |
| 12 m, windows every 2.5 m | 0.01 | 0.03 | 0.04 | 0.06 | 0.09 |
| 20 m, windows every 2.5 m | 0.02 | 0.04 | 0.07 | 0.10 | 0.14 |
| 8 m, flush panels | 0.02 | 0.03 | 0.05 | 0.08 | 0.11 |
| 12 m, flush panels | 0.01 | 0.02 | 0.03 | 0.05 | 0.06 |
| 20 m, flush panels | 0.01 | 0.02 | 0.04 | 0.06 | 0.08 |

Windows help only where they are: the wall between two distant ones is a blank wall.

**Flush panels** are openings without depth, filled with wall. Add them before the twist:

| Step | Nodes | Values |
|---|---|---|
| 1. The faces | `shape.faces` | |
| 2. The blank walls | `attr.get`, `column.is`, `filter`, twice | `name` `class` with `text` `wall`. Then, from `match`, `name` `corner` with the key of the corner where the wall starts |
| 3. The panels | `layout.grid` | `spacing` 3, `margin` 0, `width` 1.5, `height` 2.9, `sill` 0.05 |
| 4. Their class | `column.text`, `attr.set` | `text` `wall`, `name` `class` |
| 5. Cut them | `face.openings` | The shape of step 1, the table of step 4, `depth` 0 |

- **`height` is that of the storey less 0.1 m.** A lower wall gets no panels, without an error. A higher one keeps an undivided strip.
- **Cut the windows of the other walls first,** or choose walls by `corner` there too. Panels have the class `wall` as well, so a filter by class alone finds them.
- **Set materials afterwards,** by class as usual. A panel starts without one.
- **Gables can't be divided,** because `face.openings` needs rectangles. Parts on them stay off.
- **Don't divide a wall with extra corners in the outline.** They apply to all storeys, and every piece becomes a wall of its own: `layout.grid` finds no room for windows on pieces of 3 m and leaves them out without an error, and `roof.pitched` makes no gable over an end with an extra corner.

**A tall placed part doesn't lean with the wall.** It stays upright, so its top or its foot leaves the wall or sinks into it. More bands or panels don't help against that.

- **How far:** height above or below the part's frame × angle per metre in radians × distance along the wall from the point nearest the axis to the far edge of the part.
- **Example:** a door 2.2 m high at the end of a 12 m wall, 5.9 m from its middle, at 7.5 degrees for each 3 m: 2.2 × 0.0436 × 5.9 = 0.57 m. 0.53 m was measured.
- **Let the part reach that far into the wall,** and add the gap of the table.
- Put the frame in the middle of the part, not at the foot of the part. A frame in the middle halves the distance.

**A tall part as a shape of its own** (rule 4) follows the lean:

1. Make its outline at its place in front of the straight wall, in the coordinates of the building. `extrude` it with `base` at its foot.
2. Give it to a `shape.twist` with the `axis`, `angle`, `extent` and `bands` of the building. `extent` has to be a number: 0 would end at the top of the part.
3. Finish it as a body of its own, and place it with the frame of the building.

- The remaining error comes from the fold of the wall, as for a small part. A door of 1.0 × 2.2 m at 7.5 degrees was 0.39 m off in the middle of a blank 12 m wall and 0.10 m at its end, but at most 0.04 m on one with panels or windows.
- **More bands for the part alone don't help.** 4 bands a storey in the building too brought 0.39 m down to 0.10 m, but they cut through its windows. Use panels instead.

The graph `source/ubertopo/tests/data/proc/curved_parts.graph.txt` has a twisted tower with balconies and lamps, a curved terrace with lamps, downpipes and bollards, and a curved garden wall with 60 posts.

The errors about `angle`, `bands` and `axis` are the same as for the shape. The other errors are these:

| Message | What to do |
|---|---|
| "extent is 0 m, but has to be above 0" | Give the extent that the shape got, or how far the shape reaches along the axis |
| "row 3 ...: the bend reaches its centre" | As for the shape. Only parts between two cuts are checked, by the place of their frame and not by their size |
| "it would be more than 8192 m from the origin" | Place the model nearer to the origin |

## What can go wrong

An error stops the run, and there is no building. The message names the node, and for an opening also its row, wall, corner and storey. A host whose users change the inputs should limit them, or show these messages.

**Errors:**

| Input | What happens | What to do |
|---|---|---|
| A sill or height that reaches the top of the wall | `face.openings`: "reaches over the top edge: 0.1 m beyond it, but it has to stay 0.02 m inside" | Limit sill + height to the storey's height less 2 cm |
| A window size that the graph sets after `layout.grid`, such as for tall windows | The same error. `layout.grid` saw only the ordinary size | Check the larger size, or use a `layout.grid` for each kind |
| A door too close to a corner | `face.openings`: "reaches over the left edge" | Keep the middle at least half a door and 2 cm away from both ends |
| Windows wider than their spacing | `layout.grid`: "the openings are wider than the spacing" | The spacing has to be at least the width and 2 cm |
| A spacing only a little larger than the width | `face.openings`: "is only 0.01 m from the one in row 3" | The same |
| Deep reveals in a sharp or narrow corner of the outline | `face.openings`: the reveals or panes meet another face | A larger margin or a smaller depth |
| A depth, storey height or parapet below 1 cm | An error. 0 is allowed for the depth and the parapet | – |
| No storeys | `extrude` refuses an empty table | At least 1 |
| Corners closer than 1 cm to another side, crossings | `profile.make` names the corners | – |
| `roof.pitched` with the kind `shed` on an outline that isn't a rectangle along the axes | An error | `gable` or `hip`. For a turned rectangle, `frame.fit` before `extrude` |
| `roof.pitched` on a circle with 96 sides or more, or on more than 256 corners | Often an error, and always over 256 | 32 to 48 sides for a round tower |

**No error, but not what was meant:**
- If the door names a corner that doesn't exist, the building gets no door. The wall then gets windows.
- A wall that is too short or too low for a window gets no window.
- **An opening without a pane** joins its storey to the outside. The storey then isn't a room any more, which matters for sound and for volumes.
- If two buildings have the same seed, corners and storeys with the same names get the same windows. Give each building a seed of its own.
- **A thickness of 0 or an empty material** means "not stated". The reveals of the examples have the thickness 0.
- **Two buildings that touch** can't be one body. As two placed bodies they are fine.

**While a building is changed often,** choose the block as its level of detail. The switch then doesn't run the openings at all, and their errors don't appear either.
